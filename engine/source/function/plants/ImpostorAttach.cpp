#include "function/plants/ImpostorAttach.h"

#include <vsg/core/Array.h>
#include <vsg/io/read.h>
#include <vsg/maths/quat.h>
#include <vsg/nodes/InstanceDrawIndexed.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/nodes/StateGroup.h>
#include <vsg/state/RasterizationState.h>
#include <vsg/state/Sampler.h>
#include <vsg/utils/ComputeBounds.h>
#include <vsg/utils/GraphicsPipelineConfigurator.h>
#include <vsg/utils/ShaderCompiler.h>
#include <vsg/utils/ShaderSet.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

#ifndef RESOURCE_DIR
#    define RESOURCE_DIR "."
#endif

namespace
{
    constexpr float alphaCutoff = 0.5f;
    constexpr float metallic = 0.0f;
    constexpr float roughness = 0.6f;
    constexpr float specular = 0.098f;
    // 视觉对照：卡片边长先按 Default Mesh Size 18.8 m，不再用包围盒对角线。
    constexpr float sideBySideCardSize = 18.8f;
    constexpr int sideBySideFramesXY = 12;

    const vsg::Path speciesDir = vsg::Path("models/plants/SM_BlackAlder_Field_01_PP");

    class ImpostorAnchor : public vsg::Inherit<vsg::MatrixTransform, ImpostorAnchor>
    {
    public:
        ImpostorAnchor() = default;

        void accept(vsg::Visitor& visitor) override
        {
            visitor.apply(static_cast<vsg::MatrixTransform&>(*this));
        }

        // 启动包围盒不纳入这棵调试树，避免改掉无 camera.pose 时的默认相机。
        void accept(vsg::ConstVisitor& visitor) const override
        {
            if (dynamic_cast<const vsg::ComputeBounds*>(&visitor))
                return;
            visitor.apply(static_cast<const vsg::MatrixTransform&>(*this));
        }

        void accept(vsg::RecordTraversal& visitor) const override
        {
            visitor.apply(static_cast<const vsg::MatrixTransform&>(*this));
        }
    };

    std::optional<std::string> readTextFile(const vsg::Path& path)
    {
        std::ifstream in(std::filesystem::path(path.string()));
        if (!in)
            return std::nullopt;
        std::ostringstream oss;
        oss << in.rdbuf();
        std::string text = oss.str();
        if (text.size() >= 3 &&
            static_cast<unsigned char>(text[0]) == 0xEF &&
            static_cast<unsigned char>(text[1]) == 0xBB &&
            static_cast<unsigned char>(text[2]) == 0xBF)
        {
            text.erase(0, 3);
        }
        return text;
    }

    vsg::ref_ptr<vsg::ShaderStage> loadCompiledStage(VkShaderStageFlagBits stage, const vsg::Path& path,
                                                     vsg::ref_ptr<vsg::Options> options)
    {
        const auto source = readTextFile(path);
        if (!source)
        {
            std::cerr << "[impostor] failed to read " << path << std::endl;
            return {};
        }

        auto compiler = vsg::ShaderCompiler::create();
        if (!compiler->supported())
        {
            std::cerr << "[impostor] VSG_SUPPORTS_ShaderCompiler is 0; glslang wrap missing" << std::endl;
            return {};
        }

        auto shader = vsg::ShaderStage::create(stage, "main", *source);
        if (!compiler->compile(shader, {}, options))
        {
            std::cerr << "[impostor] GLSL compile failed: " << path << std::endl;
            return {};
        }
        return shader;
    }

    vsg::dbox localMeshBounds(const vsg::ref_ptr<vsg::Node>& mesh)
    {
        // CullNode 上的球会把盒子撑大。卡片要的是网格顶点变换后的紧包围盒。
        vsg::ComputeBounds bounds;
        bounds.useNodeBounds = false;
        mesh->accept(bounds);
        return bounds.bounds;
    }

    vsg::ref_ptr<vsg::Data> loadAtlas(const vsg::Path& path, vsg::ref_ptr<vsg::Options> options, VkFormat format)
    {
        auto data = vsg::read_cast<vsg::Data>(path, options);
        if (!data)
        {
            std::cerr << "[impostor] failed to read atlas " << path << std::endl;
            return {};
        }
        data->properties.format = format;
        return data;
    }

    vsg::ref_ptr<vsg::Sampler> atlasSampler()
    {
        auto sampler = vsg::Sampler::create();
        sampler->addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler->addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler->magFilter = VK_FILTER_LINEAR;
        sampler->minFilter = VK_FILTER_LINEAR;
        return sampler;
    }

    vsg::ref_ptr<vsg::ShaderSet> createImpostorShaderSet(vsg::ref_ptr<vsg::ShaderStage> vertex,
                                                         vsg::ref_ptr<vsg::ShaderStage> fragment)
    {
        auto shaderSet = vsg::ShaderSet::create(vsg::ShaderStages{vertex, fragment});
        shaderSet->addAttributeBinding("inPosition", "", 0, VK_FORMAT_R32G32B32_SFLOAT, {});
        shaderSet->addAttributeBinding("inTranslation", "", 1, VK_FORMAT_R32G32B32_SFLOAT, {});
        shaderSet->addAttributeBinding("inRotation", "", 2, VK_FORMAT_R32G32B32A32_SFLOAT, {});
        shaderSet->addAttributeBinding("inScale", "", 3, VK_FORMAT_R32G32B32_SFLOAT, {});
        shaderSet->addDescriptorBinding("lightData", "", 0, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                                        VK_SHADER_STAGE_FRAGMENT_BIT, {});
        shaderSet->addDescriptorBinding("baseColorMap", "", 1, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                        VK_SHADER_STAGE_FRAGMENT_BIT, {});
        shaderSet->addDescriptorBinding("normalMap", "", 1, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                        VK_SHADER_STAGE_FRAGMENT_BIT, {});
        shaderSet->addDescriptorBinding("impostorParams", "", 1, 2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, {});
        shaderSet->addPushConstantRange("pc", "", VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128);
        shaderSet->customDescriptorSetBindings.push_back(vsg::ViewDependentStateBinding::create(0));
        return shaderSet;
    }

    vsg::ref_ptr<vsg::Node> createCard(float cardSize)
    {
        const float half = 0.5f * cardSize;
        auto vertices = vsg::vec3Array::create({
            {-half, -half, 0.0f},
            {half, -half, 0.0f},
            {half, half, 0.0f},
            {-half, half, 0.0f},
        });
        auto indices = vsg::ushortArray::create({0, 1, 2, 0, 2, 3});

        auto draw = vsg::InstanceDrawIndexed::create();
        draw->assignArrays({vertices});
        draw->assignIndices(indices);
        draw->indexCount = 6;
        return draw;
    }

    vsg::ref_ptr<vsg::StateGroup> createImpostorState(vsg::ref_ptr<vsg::ShaderSet> shaderSet,
                                                      vsg::ref_ptr<vsg::Data> baseColor,
                                                      vsg::ref_ptr<vsg::Data> normal,
                                                      const vsg::vec4& pivotAndSize,
                                                      float framesXY,
                                                      float framePixels,
                                                      vsg::ref_ptr<vsg::Options> options)
    {
        auto configurator = vsg::GraphicsPipelineConfigurator::create(shaderSet);
        auto sampler = atlasSampler();
        if (!configurator->assignTexture("baseColorMap", baseColor, sampler) ||
            !configurator->assignTexture("normalMap", normal, sampler))
        {
            std::cerr << "[impostor] failed to assign atlas textures" << std::endl;
            return {};
        }

        auto params = vsg::vec4Array::create(3);
        params->set(0, pivotAndSize);
        params->set(1, vsg::vec4{framesXY, alphaCutoff, metallic, roughness});
        params->set(2, vsg::vec4{specular, framePixels, 0.0f, 0.0f});
        if (!configurator->assignDescriptor("impostorParams", params))
        {
            std::cerr << "[impostor] failed to assign impostor params" << std::endl;
            return {};
        }

        vsg::DataList arrays;
        auto vertices = vsg::vec3Array::create(4);
        auto translations = vsg::vec3Array::create(1);
        auto rotations = vsg::quatArray::create(1);
        auto scales = vsg::vec3Array::create(1, vsg::vec3{1.0f, 1.0f, 1.0f});
        if (!configurator->assignArray(arrays, "inPosition", VK_VERTEX_INPUT_RATE_VERTEX, vertices) ||
            !configurator->assignArray(arrays, "inTranslation", VK_VERTEX_INPUT_RATE_INSTANCE, translations) ||
            !configurator->assignArray(arrays, "inRotation", VK_VERTEX_INPUT_RATE_INSTANCE, rotations) ||
            !configurator->assignArray(arrays, "inScale", VK_VERTEX_INPUT_RATE_INSTANCE, scales))
        {
            std::cerr << "[impostor] failed to assign card vertices" << std::endl;
            return {};
        }

        struct DisableCull : public vsg::Visitor
        {
            void apply(vsg::Object& object) override { object.traverse(*this); }
            void apply(vsg::RasterizationState& rs) override { rs.cullMode = VK_CULL_MODE_NONE; }
        } disableCull;
        configurator->accept(disableCull);

        if (options->sharedObjects)
            options->sharedObjects->share(configurator, [](auto gpc) { gpc->init(); });
        else
            configurator->init();

        auto stateGroup = vsg::StateGroup::create();
        configurator->copyTo(stateGroup, options->sharedObjects);
        return stateGroup;
    }
    vsg::Path atlasPath(const vsg::Path& speciesDirectory, const std::string& file)
    {
        return vsg::Path(RESOURCE_DIR) / speciesDirectory / file;
    }

} // namespace

vsg::ref_ptr<vsg::Node> createPlantImpostor(const vsg::Path& speciesDirectory, const aerovista::PlantImpostorConfig& config,
                                            const vsg::dvec3& pivot, vsg::ref_ptr<vsg::Options> options)
{
    const vsg::Path resourceRoot(RESOURCE_DIR);
    auto vertex = loadCompiledStage(VK_SHADER_STAGE_VERTEX_BIT, resourceRoot / "shaders/impostor.vert", options);
    auto fragment = loadCompiledStage(VK_SHADER_STAGE_FRAGMENT_BIT, resourceRoot / "shaders/impostor.frag", options);
    if (!vertex || !fragment)
        return {};

    auto baseColor = loadAtlas(atlasPath(speciesDirectory, config.baseColor), options, VK_FORMAT_R8G8B8A8_SRGB);
    auto normal = loadAtlas(atlasPath(speciesDirectory, config.normal), options, VK_FORMAT_R8G8B8A8_UNORM);
    if (!baseColor || !normal)
        return {};

    const float framesXY = static_cast<float>(config.framesXY);
    const float cardSize = static_cast<float>(config.cardSize);
    const float framePixels = static_cast<float>(baseColor->width()) / framesXY;
    if (framePixels <= 0.0f)
    {
        std::cerr << "[impostor] atlas width is 0" << std::endl;
        return {};
    }

    const vsg::vec4 pivotAndSize{static_cast<float>(pivot.x), static_cast<float>(pivot.y), static_cast<float>(pivot.z),
                                 cardSize};
    auto stateGroup = createImpostorState(createImpostorShaderSet(vertex, fragment), baseColor, normal, pivotAndSize,
                                          framesXY, framePixels, options);
    if (!stateGroup)
        return {};

    stateGroup->addChild(createCard(cardSize));
    return stateGroup;
}

vsg::ref_ptr<vsg::Node> wrapPlantImpostor(vsg::ref_ptr<vsg::Node> card)
{
    auto instance = vsg::InstanceNode::create();
    instance->setTranslations(vsg::vec3Array::create(1, vsg::vec3{0.0f, 0.0f, 0.0f}));
    instance->setRotations(vsg::quatArray::create(1, vsg::quat{0.0f, 0.0f, 0.0f, 1.0f}));
    instance->setScales(vsg::vec3Array::create(1, vsg::vec3{1.0f, 1.0f, 1.0f}));
    instance->firstInstance = 0;
    instance->instanceCount = 1;
    instance->child = card;
    return instance;
}

bool attachOriginImpostorSideBySide(vsg::Group& scene, vsg::ref_ptr<vsg::Options> options)
{
    const vsg::Path resourceRoot(RESOURCE_DIR);
    const vsg::Path lod1Path = resourceRoot / speciesDir / "lod1" / "SM_BlackAlder_Field_01_PP.gltf";
    // 这里只量 LOD1 包围盒定枢轴，不画这份网格。普通读入即可；实例提示会把轴向变换写进顶点，
    // 引擎 Options 的 SharedObjects 会让这次写入改到已经装进场景的实体网格。
    auto mesh = vsg::read(lod1Path, options).cast<vsg::Node>();
    if (!mesh)
    {
        std::cerr << "[impostor] failed to read LOD1 " << lod1Path << std::endl;
        return false;
    }

    const vsg::dbox bounds = localMeshBounds(mesh);
    if (!bounds.valid())
    {
        std::cerr << "[impostor] LOD1 bounds invalid" << std::endl;
        return false;
    }

    const vsg::dvec3 pivot = (bounds.min + bounds.max) * 0.5;
    aerovista::PlantImpostorConfig config;
    config.baseColor = "T_Impostor_BaseColor_Field_01_Summer.png";
    config.normal = "T_Impostor_Normal_Field_01_Summer.png";
    config.framesXY = sideBySideFramesXY;
    config.cardSize = sideBySideCardSize;
    auto card = createPlantImpostor(speciesDir, config, pivot, options);
    if (!card)
        return false;

    auto anchor = ImpostorAnchor::create();
    // 调试对照：高模实体在 (-3, 0, 0)，卡片放在 (3, 0, 0)。
    anchor->matrix = vsg::translate(5.0, 0.0, 0.0);
    anchor->addChild(wrapPlantImpostor(card));
    scene.addChild(anchor);
    return true;
}
