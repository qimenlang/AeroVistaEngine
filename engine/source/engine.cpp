#include "engine.h"

#include "InitialCameraConfig.h"
#include "function/driver/CameraDriver.h"
#include "function/handler/CameraDebugHandler.h"
#include "function/handler/FrameStatsHandler.h"
#include "function/handler/PacketProbeHandler.h"
#include "function/plants/ImpostorAttach.h"
#include "function/plants/PlantSystemAttach.h"
#include "function/scene/GroundGrid.h"
#include "function/ui/CameraDebugUi.h"

#include <aerovista/sync/IgSync.h>
#include <vsg/io/Logger.h>
#include <vsgImGui/RenderImGui.h>
#include <vsgImGui/SendEventsToImGui.h>
#include <vsgXchange/all.h>

#include "CigiEntityCtrlV4.h"
#include "CigiEntityPositionCtrlV4.h"

#include "function/scene/InstanceAttach.h"
#include "function/scene/LodAttach.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using aerovista::sync::IgSync;

namespace
{
    struct FrameStatsHud
    {
        vsg::ref_ptr<vsg::Text> text;
        vsg::ref_ptr<vsg::stringValue> label;
        vsg::ref_ptr<vsg::Switch> visibility;
        vsg::ref_ptr<vsg::Camera> camera;
    };

    FrameStatsHud createFrameStatsHud(const VkExtent2D& extent, vsg::ref_ptr<vsg::Options> options)
    {
        FrameStatsHud hud;

        auto font = vsg::read_cast<vsg::Font>("fonts/times.vsgb", options);
        if (!font)
        {
            std::cerr << "Failed to load fonts/times.vsgb; on-screen frame stats disabled." << std::endl;
            return hud;
        }

        // 关闭深度测试，让 HUD 文本始终绘制在最上层。
        auto shaderSet = options->shaderSets["text"] = vsg::createTextShaderSet(options);
        auto depthStencilState = vsg::DepthStencilState::create();
        depthStencilState->depthTestEnable = VK_FALSE;
        depthStencilState->depthWriteEnable = VK_FALSE;
        shaderSet->defaultGraphicsPipelineStates.push_back(depthStencilState);

        hud.label = vsg::stringValue::create("IGCtrl: ---\nFPS: ---\nframe: --- ms");
        hud.label->properties.dataVariance = vsg::DYNAMIC_DATA;

        auto layout = vsg::StandardLayout::create();
        layout->horizontalAlignment = vsg::StandardLayout::LEFT_ALIGNMENT;
        layout->verticalAlignment = vsg::StandardLayout::TOP_ALIGNMENT;
        layout->position = vsg::vec3(-0.95f, 0.90f, 0.0f);
        layout->horizontal = vsg::vec3(0.035f, 0.0f, 0.0f);
        layout->vertical = vsg::vec3(0.0f, 0.055f, 0.0f);
        layout->color = vsg::vec4(1.0f, 1.0f, 0.2f, 1.0f);
        layout->outlineWidth = 0.1f;

        hud.text = vsg::Text::create();
        hud.text->technique = vsg::GpuLayoutTechnique::create();
        hud.text->font = font;
        hud.text->layout = layout;
        hud.text->text = hud.label;
        hud.text->setup(128, options);

        hud.visibility = vsg::Switch::create();
        hud.visibility->addChild(false, hud.text);

        auto projection = vsg::Orthographic::create(-1.0, 1.0, -1.0, 1.0, -1.0, 1.0);
        auto lookAt = vsg::LookAt::create(vsg::dvec3(0.0, 0.0, 1.0), vsg::dvec3(0.0, 0.0, 0.0), vsg::dvec3(0.0, 1.0, 0.0));
        hud.camera = vsg::Camera::create(projection, lookAt, vsg::ViewportState::create(extent));

        return hud;
    }

    vsg::ref_ptr<vsg::Node> createTextureQuad(vsg::ref_ptr<vsg::Data> sourceData, vsg::ref_ptr<vsg::Options> options)
    {
        auto builder = vsg::Builder::create();
        builder->options = options;

        vsg::StateInfo state;
        state.image = sourceData;
        state.lighting = false;

        vsg::GeometryInfo geom;
        geom.dx.set(static_cast<float>(sourceData->width()), 0.0f, 0.0f);
        geom.dy.set(0.0f, 0.0f, static_cast<float>(sourceData->height()));
        geom.dz.set(0.0f, -1.0f, 0.0f);

        return builder->createQuad(geom, state);
    }

    vsg::ref_ptr<vsg::RenderPass> createOffscreenRenderPass(vsg::Device* device, VkFormat imageFormat, VkFormat depthFormat)
    {
        auto colorAttachment = vsg::defaultColorAttachment(imageFormat);
        auto depthAttachment = vsg::defaultDepthAttachment(depthFormat);

        colorAttachment.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

        vsg::RenderPass::Attachments attachments{colorAttachment, depthAttachment};

        vsg::AttachmentReference colorAttachmentRef = {};
        colorAttachmentRef.attachment = 0;
        colorAttachmentRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

        vsg::AttachmentReference depthAttachmentRef = {};
        depthAttachmentRef.attachment = 1;
        depthAttachmentRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        vsg::SubpassDescription subpass = {};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachments.emplace_back(colorAttachmentRef);
        subpass.depthStencilAttachments.emplace_back(depthAttachmentRef);

        vsg::RenderPass::Subpasses subpasses{subpass};

        vsg::SubpassDependency colorDependency = {};
        colorDependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        colorDependency.dstSubpass = 0;
        colorDependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        colorDependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        colorDependency.srcAccessMask = 0;
        colorDependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        colorDependency.dependencyFlags = 0;

        vsg::SubpassDependency depthDependency = {};
        depthDependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        depthDependency.dstSubpass = 0;
        depthDependency.srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        depthDependency.dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        depthDependency.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        depthDependency.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        depthDependency.dependencyFlags = 0;

        vsg::RenderPass::Dependencies dependencies{colorDependency, depthDependency};

        return vsg::RenderPass::create(device, attachments, subpasses, dependencies);
    }

    vsg::ref_ptr<vsg::ImageView> createColorImageView(vsg::ref_ptr<vsg::Device> device, const VkExtent2D& renderExtent, VkFormat format)
    {
        auto colorImage = vsg::Image::create();
        colorImage->imageType = VK_IMAGE_TYPE_2D;
        colorImage->format = format;
        colorImage->extent = VkExtent3D{renderExtent.width, renderExtent.height, 1};
        colorImage->mipLevels = 1;
        colorImage->arrayLayers = 1;
        colorImage->samples = VK_SAMPLE_COUNT_1_BIT;
        colorImage->tiling = VK_IMAGE_TILING_OPTIMAL;
        colorImage->usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        colorImage->initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        colorImage->flags = 0;
        colorImage->sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        return vsg::createImageView(device, colorImage, VK_IMAGE_ASPECT_COLOR_BIT);
    }

    vsg::ref_ptr<vsg::ImageView> createDepthImageView(vsg::ref_ptr<vsg::Device> device, const VkExtent2D& renderExtent, VkFormat format)
    {
        auto depthImage = vsg::Image::create();
        depthImage->imageType = VK_IMAGE_TYPE_2D;
        depthImage->extent = VkExtent3D{renderExtent.width, renderExtent.height, 1};
        depthImage->mipLevels = 1;
        depthImage->arrayLayers = 1;
        depthImage->samples = VK_SAMPLE_COUNT_1_BIT;
        depthImage->format = format;
        depthImage->tiling = VK_IMAGE_TILING_OPTIMAL;
        depthImage->usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        depthImage->initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        depthImage->flags = 0;
        depthImage->sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        return vsg::createImageView(device, depthImage, vsg::computeAspectFlagsForFormat(format));
    }

    std::pair<vsg::ref_ptr<vsg::Commands>, vsg::ref_ptr<vsg::Image>> createColorCapture(vsg::ref_ptr<vsg::Device> device, const VkExtent2D& renderExtent, vsg::ref_ptr<vsg::Image> sourceImage, VkFormat sourceImageFormat)
    {
        auto width = renderExtent.width;
        auto height = renderExtent.height;

        auto physicalDevice = device->getPhysicalDevice();

        VkFormat targetImageFormat = sourceImageFormat;

        VkFormatProperties srcFormatProperties;
        vkGetPhysicalDeviceFormatProperties(*(physicalDevice), sourceImageFormat, &srcFormatProperties);

        VkFormatProperties destFormatProperties;
        vkGetPhysicalDeviceFormatProperties(*(physicalDevice), VK_FORMAT_R8G8B8A8_UNORM, &destFormatProperties);

        bool supportsBlit = ((srcFormatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) != 0) &&
                            ((destFormatProperties.linearTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) != 0);

        if (supportsBlit)
        {
            targetImageFormat = VK_FORMAT_R8G8B8A8_UNORM;
        }

        auto destinationImage = vsg::Image::create();
        destinationImage->imageType = VK_IMAGE_TYPE_2D;
        destinationImage->format = targetImageFormat;
        destinationImage->extent.width = width;
        destinationImage->extent.height = height;
        destinationImage->extent.depth = 1;
        destinationImage->arrayLayers = 1;
        destinationImage->mipLevels = 1;
        destinationImage->initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        destinationImage->samples = VK_SAMPLE_COUNT_1_BIT;
        destinationImage->tiling = VK_IMAGE_TILING_LINEAR;
        destinationImage->usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;

        destinationImage->compile(device);

        auto deviceMemory = vsg::DeviceMemory::create(device, destinationImage->getMemoryRequirements(device->deviceID), VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        destinationImage->bind(deviceMemory, 0);

        auto commands = vsg::Commands::create();

        auto transitionDestinationImageToDestinationLayoutBarrier = vsg::ImageMemoryBarrier::create(
            0,
            VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_QUEUE_FAMILY_IGNORED,
            VK_QUEUE_FAMILY_IGNORED,
            destinationImage,
            VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1});

        auto transitionSourceImageToTransferSourceLayoutBarrier = vsg::ImageMemoryBarrier::create(
            VK_ACCESS_MEMORY_READ_BIT,
            VK_ACCESS_TRANSFER_READ_BIT,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_QUEUE_FAMILY_IGNORED,
            VK_QUEUE_FAMILY_IGNORED,
            sourceImage,
            VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1});

        auto cmdTransitionForTransferBarrier = vsg::PipelineBarrier::create(
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0,
            transitionDestinationImageToDestinationLayoutBarrier,
            transitionSourceImageToTransferSourceLayoutBarrier);

        commands->addChild(cmdTransitionForTransferBarrier);

        if (supportsBlit)
        {
            VkImageBlit region{};
            region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.srcSubresource.layerCount = 1;
            region.srcOffsets[0] = VkOffset3D{0, 0, 0};
            region.srcOffsets[1] = VkOffset3D{static_cast<int32_t>(width), static_cast<int32_t>(height), 1};
            region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.dstSubresource.layerCount = 1;
            region.dstOffsets[0] = VkOffset3D{0, 0, 0};
            region.dstOffsets[1] = VkOffset3D{static_cast<int32_t>(width), static_cast<int32_t>(height), 1};

            auto blitImage = vsg::BlitImage::create();
            blitImage->srcImage = sourceImage;
            blitImage->srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            blitImage->dstImage = destinationImage;
            blitImage->dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            blitImage->regions.push_back(region);
            blitImage->filter = VK_FILTER_NEAREST;

            commands->addChild(blitImage);
        }
        else
        {
            VkImageCopy region{};
            region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.srcSubresource.layerCount = 1;
            region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.dstSubresource.layerCount = 1;
            region.extent.width = width;
            region.extent.height = height;
            region.extent.depth = 1;

            auto copyImage = vsg::CopyImage::create();
            copyImage->srcImage = sourceImage;
            copyImage->srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            copyImage->dstImage = destinationImage;
            copyImage->dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            copyImage->regions.push_back(region);

            commands->addChild(copyImage);
        }

        auto transitionDestinationImageToMemoryReadBarrier = vsg::ImageMemoryBarrier::create(
            VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_ACCESS_MEMORY_READ_BIT,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_GENERAL,
            VK_QUEUE_FAMILY_IGNORED,
            VK_QUEUE_FAMILY_IGNORED,
            destinationImage,
            VkImageSubresourceRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1});

        auto cmdTransitionFromTransferBarrier = vsg::PipelineBarrier::create(
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0,
            transitionDestinationImageToMemoryReadBarrier);

        commands->addChild(cmdTransitionFromTransferBarrier);

        return {commands, destinationImage};
    }

    bool loadScene(const vsg::Path& modelPath, vsg::ref_ptr<vsg::Options> options, vsg::ref_ptr<vsg::Node>& outScene)
    {
        auto object = vsg::read(modelPath, options);
        if (auto node = object.cast<vsg::Node>())
        {
            outScene = node;
            return true;
        }

        if (auto data = object.cast<vsg::Data>())
        {
            outScene = createTextureQuad(data, options);
            return static_cast<bool>(outScene);
        }

        if (object)
            std::cerr << "Unable to view object of type " << object->className() << std::endl;
        else
            std::cerr << "Unable to load file " << modelPath << std::endl;

        return false;
    }

    vsg::dvec3 toDVec3(const Vec3Config& v)
    {
        return vsg::dvec3{v.x, v.y, v.z};
    }

    bool setupOptions(vsg::ref_ptr<vsg::Options>& options)
    {
        options = vsg::Options::create();
        options->sharedObjects = vsg::SharedObjects::create();
        options->fileCache = vsg::getEnv("VSG_FILE_CACHE");
        options->paths = vsg::getEnvPaths("VSG_FILE_PATH");
        options->add(vsgXchange::all::create());
#ifdef RESOURCE_DIR
        options->paths.push_back(vsg::Path(RESOURCE_DIR));
#endif
        return true;
    }

} // namespace

#ifndef RESOURCE_DIR
#    define RESOURCE_DIR "."
#endif

namespace
{
    std::string defaultConfigPath()
    {
        return std::string(RESOURCE_DIR) + "/config/default.json";
    }

    /// 相对路径按 RESOURCE_DIR 解析（与 model 路径约定一致）；绝对路径原样使用（测试临时文件）。
    std::string resolveResourcePath(const std::string& path)
    {
        if (path.empty())
            return path;
        const std::filesystem::path p(path);
        if (p.is_absolute())
            return path;
        return (std::filesystem::path(RESOURCE_DIR) / p).string();
    }

    using EntityModelCache = std::unordered_map<std::string, vsg::ref_ptr<vsg::Node>>;

    vsg::ref_ptr<vsg::Node> loadSharedEntityGeometry(const std::string& model, vsg::ref_ptr<vsg::Options> options,
                                                     EntityModelCache& cache)
    {
        const auto it = cache.find(model);
        if (it != cache.end())
            return it->second;

        vsg::ref_ptr<vsg::Node> loaded;
        if (!loadScene(vsg::Path(RESOURCE_DIR) / model, options, loaded))
            return {};
        cache.emplace(model, loaded);
        return loaded;
    }

    void sceneBoundsCentreRadius(const vsg::dbox& bounds, vsg::dvec3& centre, double& radius)
    {
        if (!bounds.valid())
        {
            centre = {};
            radius = 0.0;
            return;
        }
        centre = (bounds.min + bounds.max) * 0.5;
        radius = vsg::length(bounds.max - bounds.min) * 0.6;
    }

    std::string formatSimTimeUsParts(std::uint64_t totalUs)
    {
        const std::uint64_t sec = totalUs / 1000000;
        const std::uint64_t msec = (totalUs / 1000) % 1000;
        const std::uint64_t usec = totalUs % 1000;

        std::ostringstream oss;
        oss << sec << "," << std::setfill('0') << std::setw(3) << msec << "," << std::setw(3) << usec
            << std::setfill(' ');
        return oss.str();
    }

    // initialize 失败，或 connect 失败且 requireConnectedIg，返回空。
    // 连失败但允许未就绪时留下对象，调用方还可再 connect。
    std::unique_ptr<IgSync> openIg(const IgConfig& igConfig, const ViewDefinition& viewDefinition)
    {
        auto ig = std::make_unique<IgSync>();
        if (!ig->initialize(igConfig.udpRecvPort, viewDefinition.viewID))
        {
            std::cerr << "Engine: IgSync initialize failed\n";
            return nullptr;
        }
        if (!ig->connect(igConfig) && viewDefinition.requireConnectedIg)
        {
            std::cerr << "Engine: IgSync connect failed\n";
            return nullptr;
        }
        return ig;
    }
} // namespace

Engine::Engine() = default;

Engine::~Engine()
{
    _ig.reset();
    // 释放 Vulkan 对象，使含多个 Engine 的 Catch 套件保持在设备数限制内。
    _viewer = {};
    _window = {};
    _mainCamera = {};
    _copiedColorBuffer = {};
    _device = {};
    _mainScene = {};
    _options = {};
}

std::string Engine::resolveConfigPath(int argc, char** argv)
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (argv[i] && std::string(argv[i]) == "-c" && argv[i + 1])
            return std::string(argv[i + 1]);
    }
    return defaultConfigPath();
}

bool Engine::loadConfig(const std::string& path)
{
    EngineChannelConfig loaded;
    std::string error;
    if (!loadEngineChannelConfig(path, loaded, &error))
    {
        std::cerr << "Engine::loadConfig failed: " << error << std::endl;
        return false;
    }
    config = std::move(loaded);
    return true;
}

IgSync& Engine::igSync()
{
    return *_ig;
}

bool Engine::igLinked() const
{
    return _ig && _ig->linked();
}

vsg::ref_ptr<vsg::Window> Engine::mainWindow() const
{
    return _window;
}

vsg::ref_ptr<vsg::Camera> Engine::mainCamera() const
{
    return _mainCamera;
}

vsg::ref_ptr<vsg::EllipsoidModel> Engine::ellipsoidModel() const
{
    if (!_mainScene)
        return {};
    return _mainScene->getRefObject<vsg::EllipsoidModel>("EllipsoidModel");
}

std::size_t Engine::entitySize() const
{
    return _entityMap.size();
}

const Entity* Engine::findEntity(int id) const
{
    const auto it = _entityMap.find(id);
    if (it == _entityMap.end())
        return nullptr;
    return &it->second;
}

Entity* Engine::findEntity(int id)
{
    const auto it = _entityMap.find(id);
    if (it == _entityMap.end())
        return nullptr;
    return &it->second;
}

void Engine::applyCameraPoseFromConfig()
{
    if (!config.camera || !config.camera->hasPose)
        return;
    const CameraConfig& cam = *config.camera;
    if (ellipsoidModel() && cam.hasPoseEllipsoid)
    {
        setCameraPoseLla(toDVec3(cam.ellipsoidPose.lla), toDVec3(cam.ellipsoidPose.eulerYprDeg));
        return;
    }
    if (!ellipsoidModel() && cam.hasPoseLocal)
    {
        setCameraPose(toDVec3(cam.localPose.position), toDVec3(cam.localPose.eulerYprDeg));

        // 位姿配置设计.md §4.1 D3: 重算 near/far 以避免裁切
        if (_mainCamera)
        {
            auto perspective = _mainCamera->projectionMatrix.cast<vsg::Perspective>();
            if (perspective)
            {
                const double eyeDistance = vsg::length(_mainCamera->viewMatrix.cast<vsg::LookAt>()->eye - _aabbCentre);
                const double minFar = eyeDistance + _aabbRadius;
                const double defaultFar = initial_camera::kLocalFarMultiplier * _aabbRadius;
                const double newFar = std::max(defaultFar, minFar);
                const double newNear = config.viewDefinition.nearFarRatio() * newFar;
                perspective->nearDistance = newNear;
                perspective->farDistance = newFar;
            }
        }
        return;
    }
}

bool Engine::ensureEllipsoidModel()
{
    auto ellipsoidModel = _mainScene ? _mainScene->getRefObject<vsg::EllipsoidModel>("EllipsoidModel") : vsg::ref_ptr<vsg::EllipsoidModel>{};
    const char* ellipsoidSource = "model";
    if (!ellipsoidModel)
    {
        // 椭球注入只看配置，不看 sync 是否已 initialize：
        // 有 igConfig 的同步场景必须有椭球（自动注入）；无 igConfig 的单机场景才看 injectEllipsoidIfMissing。
        // 场景装配可早于 initSync，故用 config.igConfig 而非运行时 hasIg()。
        const bool needEllipsoidForSync = config.igConfig.has_value();
        if (config.injectEllipsoidIfMissing || needEllipsoidForSync)
        {
            ellipsoidModel = vsg::EllipsoidModel::create();
            _mainScene->setObject("EllipsoidModel", ellipsoidModel);
            ellipsoidSource = needEllipsoidForSync ? "inject-ig-sync" : "inject-WGS84";
        }
    }

    if (ellipsoidModel)
    {
        std::cerr << "[INFO] EllipsoidModel radii equator=" << ellipsoidModel->radiusEquator()
                  << " polar=" << ellipsoidModel->radiusPolar() << " source=" << ellipsoidSource << "\n";
    }
    return true;
}

bool Engine::initSceneFromEntities(const std::vector<EntityConfig>& entities)
{
    _entityMap.clear();
    if (!setupOptions(_options))
        return false;

    auto root = vsg::Group::create();
    _mainScene = root;
    if (!ensureEllipsoidModel())
        return false;
    const auto ellipsoid = ellipsoidModel();

    EntityModelCache modelCache;
    for (const EntityConfig& cfg : entities)
    {
        auto geometry = loadSharedEntityGeometry(cfg.model, _options, modelCache);
        if (!geometry)
        {
            std::cerr << "[WARN] skip entity id=" << cfg.id << " model load failed: " << cfg.model << std::endl;
            continue;
        }
        auto entity = Entity::assemble(cfg, geometry, ellipsoid, *root);
        _entityMap.emplace(entity.id(), std::move(entity));
    }
    return true;
}

bool Engine::initSceneFromConfig(const std::vector<EntityConfig>& entities)
{
    if (!entities.empty())
        return initSceneFromEntities(entities);
    if (config.model.empty())
        return false;
    return initSceneMode(vsg::Path(RESOURCE_DIR) / config.model);
}

void Engine::ensureConfiguredScene()
{
    // 没有实体且没有 model 时不加载模型。目录读失败且写了 model 时，仍走通道 model。
    std::vector<EntityConfig> entities;
    if (!config.entitiesFilePath.empty())
    {
        std::string entitiesError;
        if (!loadEntitiesFile(resolveResourcePath(config.entitiesFilePath), entities, &entitiesError))
        {
            std::cerr << "[config] load entities file failed: " << entitiesError << std::endl;
            entities.clear();
        }
    }

    if (!entities.empty() || !config.model.empty())
    {
        if (initSceneFromConfig(entities))
            return;
        std::cerr << "[scene] init scene failed; continuing with an empty scene" << std::endl;
    }

    if (!_options)
        setupOptions(_options);
    _mainScene = vsg::Group::create();
    ensureEllipsoidModel();
}

bool Engine::attachConfiguredGroundGrid()
{
    if (!config.groundGrid)
        return true;
    if (!_mainScene)
        return false;

    auto ellipsoid = ellipsoidModel();
    if (!ellipsoid)
    {
        std::cerr << "[config] groundGrid requires EllipsoidModel (inject or igConfig)\n";
        return false;
    }

    auto grid = createPinnedGroundGrid(*ellipsoid, *config.groundGrid);
    _mainScene->addChild(grid);
    return true;
}

bool Engine::setCameraPose(const vsg::dvec3& position, const vsg::dvec3& eulerYprDeg)
{
    if (!_mainCamera)
        return false;

    auto lookAt = _mainCamera->viewMatrix.cast<vsg::LookAt>();
    if (!lookAt)
        return false;

    // R = Rz(yaw)*Rx(pitch)*Ry(roll)。按 roll→pitch→yaw 顺序逐个作用轴四元数
    // （VSG quat*quat 是 reverse-Hamilton；不要直接连乘 Rz*Rx*Ry）。
    constexpr double kLookDistance = 1.0;
    const auto rotateYpr = [&](const vsg::dvec3& v) {
        const vsg::dvec3 afterRoll =
            vsg::dquat(vsg::radians(eulerYprDeg.z), vsg::dvec3(0.0, 1.0, 0.0)) * v;
        const vsg::dvec3 afterPitch =
            vsg::dquat(vsg::radians(eulerYprDeg.y), vsg::dvec3(1.0, 0.0, 0.0)) * afterRoll;
        return vsg::dquat(vsg::radians(eulerYprDeg.x), vsg::dvec3(0.0, 0.0, 1.0)) * afterPitch;
    };
    const vsg::dvec3 forward = rotateYpr(vsg::dvec3(0.0, 1.0, 0.0));
    const vsg::dvec3 up = rotateYpr(vsg::dvec3(0.0, 0.0, 1.0));

    lookAt->eye = position;
    lookAt->center = position + forward * kLookDistance;
    lookAt->up = up;
    return true;
}

bool Engine::setCameraPoseLla(const vsg::dvec3& lla, const vsg::dvec3& eulerYprDeg)
{
    if (!_mainCamera || !_mainScene)
        return false;

    auto ellipsoidModel = _mainScene->getRefObject<vsg::EllipsoidModel>("EllipsoidModel");
    if (!ellipsoidModel)
    {
        // 回退到投影的椭球（装配成功时是同一对象）。
        if (auto ep = _mainCamera->projectionMatrix.cast<vsg::EllipsoidPerspective>())
            ellipsoidModel = ep->ellipsoidModel;
    }
    if (!ellipsoidModel)
        return false;

    auto lookAt = _mainCamera->viewMatrix.cast<vsg::LookAt>();
    if (!lookAt)
        return false;

    // lla设计 §3.3：R_local = Rz*Rx*Ry（ENU 内）；LocalToWorld 3×3 只用于方向。
    constexpr double kLookDistance = 1.0;
    const auto rotateYpr = [&](const vsg::dvec3& v) {
        const vsg::dvec3 afterRoll =
            vsg::dquat(vsg::radians(eulerYprDeg.z), vsg::dvec3(0.0, 1.0, 0.0)) * v;
        const vsg::dvec3 afterPitch =
            vsg::dquat(vsg::radians(eulerYprDeg.y), vsg::dvec3(1.0, 0.0, 0.0)) * afterRoll;
        return vsg::dquat(vsg::radians(eulerYprDeg.x), vsg::dvec3(0.0, 0.0, 1.0)) * afterPitch;
    };
    const vsg::dvec3 forwardEnu = rotateYpr(vsg::dvec3(0.0, 1.0, 0.0));
    const vsg::dvec3 upEnu = rotateYpr(vsg::dvec3(0.0, 0.0, 1.0));
    const vsg::dmat4 localToWorld = ellipsoidModel->computeLocalToWorldTransform(lla);
    // 正交 ENU 基（LocalToWorld 列可能被缩放；归一化使写↔采样互逆）。
    const vsg::dvec3 east = vsg::normalize(vsg::dvec3(localToWorld(0, 0), localToWorld(0, 1), localToWorld(0, 2)));
    const vsg::dvec3 north = vsg::normalize(vsg::dvec3(localToWorld(1, 0), localToWorld(1, 1), localToWorld(1, 2)));
    const vsg::dvec3 upAxis = vsg::normalize(vsg::dvec3(localToWorld(2, 0), localToWorld(2, 1), localToWorld(2, 2)));
    const auto rotateEnuToEcef = [&](const vsg::dvec3& enuDir) {
        return enuDir.x * east + enuDir.y * north + enuDir.z * upAxis;
    };

    const vsg::dvec3 eye = ellipsoidModel->convertLatLongAltitudeToECEF(lla);
    const vsg::dvec3 forward = vsg::normalize(rotateEnuToEcef(forwardEnu));
    const vsg::dvec3 up = vsg::normalize(rotateEnuToEcef(upEnu));

    lookAt->eye = eye;
    lookAt->center = eye + forward * kLookDistance;
    lookAt->up = up;
    return true;
}

namespace
{

    std::vector<aerovista::PlantSpeciesConfig> loadConfiguredPlantSpecies()
    {
        const auto path = std::filesystem::path(RESOURCE_DIR) / "config" / "plantsConfig.json";
        std::ifstream input(path);
        if (!input)
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "Engine::init: unreadable plant config ", path.string());
            return {};
        }
        std::stringstream text;
        text << input.rdbuf();
        return aerovista::loadPlantSpecies(text.str());
    }

} // namespace

bool Engine::init()
{
    // 顺序（实体管理设计.md §8）：applyConfig → reset → 场景构建 → 植被实例 → 接缝网格 → initSync → Graphics。
    // 场景先于 sync，保证收 EntityCtrl 时 _entityMap 已建；Graphics 依赖 _scene，放最后。
    // 无参路径：目录 / 场景 / 网格 / sync 失败只打日志；图形阶段失败才让 init 失败。
    resetGraphicsResources();
    _mainScene = {};

    ensureConfiguredScene();

    // attachInstanceModel(*_mainScene, ellipsoidModel(), _options);
    //attachLodModel(*_mainScene, ellipsoidModel(), _options);
    // 本阶段先看 Field_01 八面体卡片，网格植被以后再挂回去。
    // attachPlantsSystem(*_mainScene, ellipsoidModel(), loadConfiguredPlantSpecies(), _options);
    if (!attachImpostorField01(*_mainScene, _options))
        std::cerr << "[impostor] attach Field_01 failed; scene continues without the card" << std::endl;

    if (!attachConfiguredGroundGrid())
        std::cerr << "[config] groundGrid attach failed; scene continues without the grid" << std::endl;

    if (!initSync(config.igConfig, config.viewDefinition))
        std::cerr << "[sync] initSync failed; engine continues without IG" << std::endl;

    try
    {
        return finishGraphicsAfterScene(ellipsoidModel());
    }
    catch (const vsg::Exception& ve)
    {
        std::cerr << "[Exception] - " << ve.message << " result = " << ve.result << std::endl;
        return false;
    }
}

bool Engine::init(const vsg::Path& modelPath)
{
    return init(modelPath, std::nullopt);
}

bool Engine::initSync(const std::optional<IgConfig>& igConfig, bool requireConnectedIg)
{
    // 程序化路径（测试）：仅指定 requireConnectedIg，其余装配配置用默认值。
    ViewDefinition viewDefinition;
    viewDefinition.requireConnectedIg = requireConnectedIg;
    return initSync(igConfig, viewDefinition);
}

bool Engine::initSync(const std::optional<IgConfig>& igConfig, const ViewDefinition& viewDefinition)
{
    // 写入 config.igConfig，供场景装配（ensureEllipsoidModel）按「有无 igConfig」注入椭球。
    config.igConfig = igConfig;
    // offset 由 CameraDriver 持有；写相机在 update / stepSync。
    // requireConnectedIg 决定 connect 失败是否拒绝；viewID 写入 IgSync HELLO 的 channelId。
    _cameraDriver.resetEyeCaches();
    _cameraDriver.setOffsetDeg(viewDefinition.offsetDeg);

    // igConfig 为空时只拆掉旧 IG。
    _ig.reset();
    if (igConfig.has_value())
    {
        _ig = openIg(*igConfig, viewDefinition);
        if (!_ig)
            return false;
    }

    // 业务回调注册（眼点/命令实体）独立成方法；报文自检订阅在 PacketProbeHandler::bindRecvProbes。
    registerIgCallbacks();

    return true;
}

void Engine::registerIgCallbacks()
{
    if (!_ig)
        return;
    auto& ig = *_ig;

    // 命令实体位姿 + ownship 眼点：同一 PacketID（EntityPositionCtrlV4）跨链路多播
    // （状态同步设计初版.md §4.1）。两个回调按 EntityID 分流（眼点==0 / 命令实体≠0）。
    ig.addCallback<CigiEntityPositionCtrlV4>(
        [this](const CigiEntityPositionCtrlV4& pose) { _cameraDriver.onOwnshipEyePose(pose); });
    ig.addCallback<CigiEntityPositionCtrlV4>(
        [this](const CigiEntityPositionCtrlV4& pose) { onEntityPose(pose); });
    ig.addCallback<CigiEntityCtrlV4>([this](const CigiEntityCtrlV4& ctrl) { onEntityCtrl(ctrl); });

    PacketProbeHandler::bindRecvProbes(ig, _lastReceivedPacketName);
}

bool Engine::init(const vsg::Path& modelPath, const std::optional<IgConfig>& igConfig)
{
    if (!initSync(igConfig))
        return false;
    return initGraphics(modelPath);
}

bool Engine::initSceneMode(const vsg::Path& modelPath)
{
    try
    {
        if (!setupOptions(_options))
            return false;
        vsg::ref_ptr<vsg::Node> sceneNode;
        if (!loadScene(modelPath, _options, sceneNode))
            return false;

        _mainScene = vsg::Group::create();
        if (auto ellipsoid = sceneNode->getRefObject<vsg::EllipsoidModel>("EllipsoidModel"))
            _mainScene->setObject("EllipsoidModel", ellipsoid);
        else
            ensureEllipsoidModel();
        _mainScene->addChild(sceneNode);
        return true;
    }
    catch (const vsg::Exception& ve)
    {
        std::cerr << "[Exception] - " << ve.message << " result = " << ve.result << std::endl;
        return false;
    }
}

void Engine::resetGraphicsResources()
{
    // lla位姿传输设计.md §4.3：图形重建时清空 CameraDriver `_lastApplied`（不拆除同步）。
    _cameraDriver.resetEyeCaches();

    _entityMap.clear();
    _currentExtent = extent;
    _hasRenderedFrame = false;
    // 分配新 Device 前丢弃旧的 Vulkan 图（Catch 多 Engine 套件）。
    _viewer = {};
    _window = {};
    _mainCamera = {};
    _copiedColorBuffer = {};
    _device = {};
    _frameStatsText = {};
    _frameStatsLabel = {};
    _frameStatsSwitch = {};
    _cameraDebugSwitch = {};
}

bool Engine::createVulkanDevice(int& queueFamily)
{
    _viewer = vsg::Viewer::create();
    queueFamily = -1;

    if (showWindow)
    {
        auto windowTraits = vsg::WindowTraits::create(
            config.viewDefinition.window.posX,
            config.viewDefinition.window.posY,
            static_cast<uint32_t>(config.viewDefinition.window.width),
            static_cast<uint32_t>(config.viewDefinition.window.height),
            "AeroVistaEngine");
        windowTraits->hdpi = false;
        windowTraits->decoration = false; // 无边框客户区
        _window = vsg::Window::create(windowTraits);
        if (!_window)
        {
            std::cerr << "Could not create window." << std::endl;
            return false;
        }
        _viewer->addWindow(_window);
        _device = _window->getOrCreateDevice();
        _currentExtent = _window->extent2D();
        return true;
    }

    auto instance = vsg::Instance::create(vsg::Names{}, vsg::Names{}, VK_API_VERSION_1_0);
    auto [physicalDevice, graphicsFamily] = instance->getPhysicalDeviceAndQueueFamily(VK_QUEUE_GRAPHICS_BIT);
    if (!physicalDevice || graphicsFamily < 0)
    {
        std::cerr << "Could not create PhysicalDevice." << std::endl;
        return false;
    }

    queueFamily = graphicsFamily;
    vsg::QueueSettings queueSettings{vsg::QueueSetting{queueFamily, {1.0}}};
    auto deviceFeatures = vsg::DeviceFeatures::create();
    deviceFeatures->get().samplerAnisotropy = VK_TRUE;
    _device = vsg::Device::create(physicalDevice, queueSettings, vsg::Names{}, vsg::Names{}, deviceFeatures);
    return true;
}

vsg::ref_ptr<vsg::LookAt> Engine::createInitialLookAt(vsg::ref_ptr<vsg::EllipsoidModel> ellipsoidModel,
                                                      const vsg::dvec3& centre, double radius) const
{
    // 回退半径阈值（位姿配置设计.md §4）
    if (ellipsoidModel)
    {
        // 椭球：eye = centre_ecef - north·(k_back·radius) + up·(k_up·radius)
        // 位姿配置设计.md §4.2：k_back = 3.5, k_up = 0.3
        constexpr vsg::dvec3 kFallbackLla{39.9, 116.4, 500.0};

        // Fallback 判据：radius < 0.1 或 |centre| < 0.9·radiusPolar（场景中心落入地底）
        const double centreMag = vsg::length(centre);
        const bool useFallback = radius < initial_camera::kRadiusThreshold ||
                                 centreMag < ellipsoidModel->radiusPolar() * 0.9;

        if (useFallback)
        {
            std::cerr << "[WARN] Ellipsoid AABB triggers fallback: radius=" << radius
                      << ", |centre|=" << centreMag << " < " << (ellipsoidModel->radiusPolar() * 0.9)
                      << ", using fallback LLA=(39.9, 116.4, 500)\n";

            const vsg::dmat4 localToWorld = ellipsoidModel->computeLocalToWorldTransform(kFallbackLla);
            const vsg::dvec3 eye = ellipsoidModel->convertLatLongAltitudeToECEF(kFallbackLla);
            const vsg::dvec3 north = vsg::normalize(
                vsg::dvec3(localToWorld(1, 0), localToWorld(1, 1), localToWorld(1, 2)));
            const vsg::dvec3 up = vsg::normalize(
                vsg::dvec3(localToWorld(2, 0), localToWorld(2, 1), localToWorld(2, 2)));
            return vsg::LookAt::create(eye, eye + north, up); // YPR=0 朝北
        }

        // 主路径：按 AABB 计算
        const vsg::dvec3 centreLla = ellipsoidModel->convertECEFToLatLongAltitude(centre);
        const vsg::dmat4 localToWorld = ellipsoidModel->computeLocalToWorldTransform(centreLla);
        const vsg::dvec3 north = vsg::normalize(
            vsg::dvec3(localToWorld(1, 0), localToWorld(1, 1), localToWorld(1, 2)));
        const vsg::dvec3 up = vsg::normalize(
            vsg::dvec3(localToWorld(2, 0), localToWorld(2, 1), localToWorld(2, 2)));
        const vsg::dvec3 eye = centre - north * (initial_camera::kEllipsoidBackMultiplier * radius) +
                               up * (initial_camera::kEllipsoidUpMultiplier * radius);
        return vsg::LookAt::create(eye, centre, up);
    }

    // 本地：eye = centre + (0, -k_back·radius, 0)，k_back = 3.5
    // 位姿配置设计.md §4.1
    // 回退：radius < 0.1 → eye=(0,0,10)，center=(0,0,0)，up=(0,0,1)
    if (radius < initial_camera::kRadiusThreshold)
    {
        std::cerr << "[WARN] Local AABB radius=" << radius << " < " << initial_camera::kRadiusThreshold
                  << ", using fallback eye=(0,0,10)\n";
        return vsg::LookAt::create(vsg::dvec3(0.0, 0.0, 10.0), vsg::dvec3(0.0, 0.0, 0.0),
                                   vsg::dvec3(0.0, 0.0, 1.0));
    }

    return vsg::LookAt::create(centre + vsg::dvec3(0.0, -initial_camera::kLocalBackMultiplier * radius, 0.0), centre,
                               vsg::dvec3(0.0, 0.0, 1.0));
}

vsg::ref_ptr<vsg::ProjectionMatrix> Engine::createInitialProjection(
    vsg::ref_ptr<vsg::LookAt> lookAt, vsg::ref_ptr<vsg::EllipsoidModel> ellipsoidModel, double radius,
    double nearFarRatio) const
{
    const double aspect =
        static_cast<double>(_currentExtent.width) / static_cast<double>(_currentExtent.height);

    // 回退半径阈值（位姿配置设计.md §4）
    if (ellipsoidModel)
    {
        // EllipsoidPerspective 动态计算 near/far，horizonMountainHeight=0
        return vsg::EllipsoidPerspective::create(lookAt, ellipsoidModel, config.viewDefinition.vfov, aspect, nearFarRatio,
                                                 initial_camera::kEllipsoidHorizonMountainHeight);
    }

    // 本地：near = (near/far)·radius，far = kLocalFarMultiplier·radius
    // 半径过小：near/far 用绝对兜底 0.1/100，视场角仍用配置 vfov（位姿配置设计.md §4.1）
    if (radius < initial_camera::kRadiusThreshold)
    {
        return vsg::Perspective::create(config.viewDefinition.vfov, aspect, 0.1, 100.0);
    }

    return vsg::Perspective::create(config.viewDefinition.vfov, aspect, nearFarRatio * radius,
                                    radius * initial_camera::kLocalFarMultiplier);
}

vsg::ref_ptr<vsg::CommandGraph> Engine::buildCommandGraph(
    vsg::ref_ptr<vsg::Camera> camera, vsg::ref_ptr<vsg::EllipsoidModel> ellipsoidModel,
    vsg::ref_ptr<vsg::RenderGraph> offscreenRenderGraph, vsg::ref_ptr<vsg::Commands> colorBufferCapture,
    int queueFamily)
{
    _reportFrameStats = false;
    _frameStatsText = {};
    _frameStatsLabel = {};
    _frameStatsSwitch = {};
    _cameraDebugSwitch = {};
    _lastFrameSeconds = 0.0;

    if (_window)
    {
        // ImGui 先吃事件，面板上拖数字时 Trackball 不再跟着转。
        _viewer->addEventHandler(vsgImGui::SendEventsToImGui::create());
        _viewer->addEventHandler(vsg::CloseHandler::create(_viewer));
        _viewer->addEventHandler(vsg::Trackball::create(camera, ellipsoidModel));

        auto frameStatsHandler = FrameStatsHandler::create();
        frameStatsHandler->enabled = &_reportFrameStats;
        _viewer->addEventHandler(frameStatsHandler);

        // 报文自检发送（IG 侧）：F9 随机 TCP 上行 / F10 发 SOF（UDP 上行），与 viewhost testtcp/testudp 对称。
        auto probeHandler = PacketProbeHandler::create();
        probeHandler->ig = _ig ? _ig.get() : nullptr;
        probeHandler->lastSentName = &_lastSentPacketName;
        _viewer->addEventHandler(probeHandler);

        auto windowView = vsg::View::create(camera);
        windowView->addChild(vsg::createHeadlight());
        windowView->addChild(_mainScene);

        auto windowRenderGraph = vsg::RenderGraph::create(_window, windowView);
        windowRenderGraph->setClearValues({{0.5f, 0.5f, 0.5f, 1.0f}}, VkClearDepthStencilValue{0.0f, 0});

        auto hud = createFrameStatsHud(_currentExtent, _options);
        if (hud.text && hud.visibility && hud.camera)
        {
            _frameStatsText = hud.text;
            _frameStatsLabel = hud.label;
            _frameStatsSwitch = hud.visibility;
            // HUD 文本管线已禁用深度测试/写入，无需中间通道深度清除。
            windowRenderGraph->addChild(vsg::View::create(hud.camera, hud.visibility));
        }

        auto cameraDebugUi = CameraDebugUi::create();
        cameraDebugUi->camera = camera;
        cameraDebugUi->ellipsoidModel = ellipsoidModel;
        cameraDebugUi->lastFrameSeconds = &_lastFrameSeconds;
        _cameraDebugSwitch = vsg::Switch::create();
        _cameraDebugSwitch->addChild(false, cameraDebugUi);
        auto renderImGui = vsgImGui::RenderImGui::create(_window);
        renderImGui->addChild(_cameraDebugSwitch);
        windowRenderGraph->addChild(renderImGui);

        auto cameraDebugHandler = CameraDebugHandler::create();
        cameraDebugHandler->visibility = _cameraDebugSwitch;
        _viewer->addEventHandler(cameraDebugHandler);

        auto commandGraph = vsg::CommandGraph::create(_window);
        commandGraph->addChild(windowRenderGraph);
        commandGraph->addChild(offscreenRenderGraph);
        if (colorBufferCapture)
            commandGraph->addChild(colorBufferCapture);
        return commandGraph;
    }

    auto commandGraph = vsg::CommandGraph::create(_device, queueFamily);
    commandGraph->addChild(offscreenRenderGraph);
    if (colorBufferCapture)
        commandGraph->addChild(colorBufferCapture);
    return commandGraph;
}

bool Engine::finishGraphicsAfterScene(vsg::ref_ptr<vsg::EllipsoidModel> ellipsoidModel)
{
    int queueFamily = -1;
    if (!createVulkanDevice(queueFamily))
        return false;

    vsg::ComputeBounds computeBounds;
    _mainScene->accept(computeBounds);
    vsg::dvec3 centre{};
    double radius = 0.0;
    sceneBoundsCentreRadius(computeBounds.bounds, centre, radius);
    const double nearFarRatio = config.viewDefinition.nearFarRatio();

    // 保存供相机位姿调整使用（位姿配置设计.md §4.1 D3）
    _aabbCentre = centre;
    _aabbRadius = radius;

    auto lookAt = createInitialLookAt(ellipsoidModel, centre, radius);
    auto perspective = createInitialProjection(lookAt, ellipsoidModel, radius, nearFarRatio);
    auto camera = vsg::Camera::create(perspective, lookAt, vsg::ViewportState::create(_currentExtent));
    _mainCamera = camera;

    auto colorImageView = createColorImageView(_device, _currentExtent, imageFormat);
    auto depthImageView = createDepthImageView(_device, _currentExtent, depthFormat);
    auto renderPass = createOffscreenRenderPass(_device, imageFormat, depthFormat);
    auto framebuffer = vsg::Framebuffer::create(renderPass, vsg::ImageViews{colorImageView, depthImageView},
                                                _currentExtent.width, _currentExtent.height, 1);

    vsg::ref_ptr<vsg::Commands> colorBufferCapture;
    std::tie(colorBufferCapture, _copiedColorBuffer) =
        createColorCapture(_device, _currentExtent, colorImageView->image, imageFormat);

    auto offscreenRenderGraph = vsg::RenderGraph::create();
    offscreenRenderGraph->framebuffer = framebuffer;
    offscreenRenderGraph->renderArea.offset = {0, 0};
    offscreenRenderGraph->renderArea.extent = _currentExtent;
    offscreenRenderGraph->setClearValues({{0.0f, 0.0f, 0.0f, 1.0f}}, VkClearDepthStencilValue{0.0f, 0});

    auto offscreenView = vsg::View::create(camera, _mainScene);
    offscreenView->addChild(vsg::createHeadlight());
    offscreenRenderGraph->addChild(offscreenView);

    auto commandGraph =
        buildCommandGraph(camera, ellipsoidModel, offscreenRenderGraph, colorBufferCapture, queueFamily);
    _viewer->assignRecordAndSubmitTaskAndPresentation({commandGraph});
    _viewer->compile();
    _viewer->start_point() = vsg::clock::now();
    applyCameraPoseFromConfig();
    return true;
}

bool Engine::initGraphics(const vsg::Path& modelPath)
{
    try
    {
        resetGraphicsResources();
        if (!initSceneMode(modelPath))
            return false;
        return finishGraphicsAfterScene(ellipsoidModel());
    }
    catch (const vsg::Exception& ve)
    {
        std::cerr << "[Exception] - " << ve.message << " result = " << ve.result << std::endl;
        return false;
    }
}

void Engine::preFrame()
{
    // _mainScene 更新前收包解包（不写相机；合成在订阅回调，写相机在 update）。
    if (!_ig)
        return;
    _ig->drainIncoming(true);
    _ig->update();
}

bool Engine::update()
{
    if (!_viewer->advanceToNextFrame())
        return false;

    _viewer->handleEvents();

    // 写相机必须在 handleEvents 之后：Trackball 可能刚改过 LookAt，Host 眼点覆盖本地位姿。
    applyLastHostEye();

    if (_frameStatsSwitch)
        _frameStatsSwitch->setAllChildren(_reportFrameStats);

    if (_reportFrameStats && _frameStatsText && _frameStatsLabel && _lastFrameSeconds > 0.0)
    {
        const double frameMs = _lastFrameSeconds * 1000.0;
        const double instantFps = 1.0 / _lastFrameSeconds;

        std::ostringstream oss;
        oss << std::fixed << std::setprecision(1);
        if (_ig && _ig->igCtrlReceivedCount() > 0)
            oss << frameStatsIgCtrlLine();
        else
            oss << "IGCtrl: ---\n";
        oss << "FPS: " << instantFps << "\n"
            << "frame: " << frameMs << " ms";
        if (!_lastReceivedPacketName.empty())
            oss << "\nrecv: " << _lastReceivedPacketName;
        if (!_lastSentPacketName.empty())
            oss << "\nsend: " << _lastSentPacketName;

        _frameStatsLabel->value() = oss.str();
        _frameStatsText->setup(0, _options);
    }

    _viewer->update();
    return true;
}

std::string Engine::frameStatsIgCtrlLine() const
{
    // 调用方已确认 _ig 且 igCtrlReceivedCount>0。
    std::ostringstream oss;
    oss << "IGCtrl: " << _ig->lastIgCtrlFrameCntr() << ":"
        << formatSimTimeUsParts(_ig->simTimeUs()) << "\n";
    return oss.str();
}

void Engine::render()
{
    constexpr uint64_t waitTimeout = 1999999999;
    _viewer->recordAndSubmit();
    if (_window)
        _viewer->present();
    _viewer->waitForFences(0, waitTimeout);
}

void Engine::postFrame()
{
}

void Engine::applyLastHostEye()
{
    const auto pose = _cameraDriver.lastAppliedEye();
    if (!pose || !hasGraphics())
        return;
    setCameraPoseLla(pose->lla, pose->eulerYprDeg);
}

void Engine::stepSync()
{
    applyLastHostEye();
}

void Engine::tickSync()
{
    preFrame();
    stepSync();
    postFrame();
}

bool Engine::tickOnFrame()
{
    if (!_viewer)
    {
        std::cerr << "Engine not initialized." << std::endl;
        return false;
    }

    try
    {
        const auto frameStart = vsg::clock::now();

        preFrame();
        if (!update())
            return false;
        render();
        postFrame();

        _lastFrameSeconds = std::chrono::duration<double, std::chrono::seconds::period>(vsg::clock::now() - frameStart).count();
        _hasRenderedFrame = true;
        return true;
    }
    catch (const vsg::Exception& ve)
    {
        std::cerr << "[Exception] - " << ve.message << " result = " << ve.result << std::endl;
        return false;
    }
}

bool Engine::captureToFile(const vsg::Path& outputPngPath)
{
    if (!_viewer || !_device || !_copiedColorBuffer || !_options)
    {
        std::cerr << "Engine not initialized." << std::endl;
        return false;
    }

    if (!_hasRenderedFrame)
    {
        std::cerr << "No frame rendered yet; call tickOnFrame() before captureToFile()." << std::endl;
        return false;
    }

    try
    {
        VkImageSubresource subResource{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0};
        VkSubresourceLayout subResourceLayout;
        vkGetImageSubresourceLayout(*_device, _copiedColorBuffer->vk(_device->deviceID), &subResource, &subResourceLayout);

        auto deviceMemory = _copiedColorBuffer->getDeviceMemory(_device->deviceID);

        size_t destRowWidth = _currentExtent.width * sizeof(vsg::ubvec4);
        vsg::ref_ptr<vsg::Data> imageData;
        if (destRowWidth == subResourceLayout.rowPitch)
        {
            imageData = vsg::MappedData<vsg::ubvec4Array2D>::create(deviceMemory, subResourceLayout.offset, 0, vsg::Data::Properties{imageFormat}, _currentExtent.width, _currentExtent.height);
        }
        else
        {
            auto mappedData = vsg::MappedData<vsg::ubyteArray>::create(deviceMemory, subResourceLayout.offset, 0, vsg::Data::Properties{imageFormat}, subResourceLayout.rowPitch * _currentExtent.height);
            imageData = vsg::ubvec4Array2D::create(_currentExtent.width, _currentExtent.height, vsg::Data::Properties{imageFormat});
            for (uint32_t row = 0; row < _currentExtent.height; ++row)
            {
                std::memcpy(imageData->dataPointer(row * _currentExtent.width), mappedData->dataPointer(row * subResourceLayout.rowPitch), destRowWidth);
            }
        }

        if (!vsg::write(imageData, outputPngPath, _options))
        {
            std::cerr << "Failed to write PNG: " << outputPngPath << std::endl;
            return false;
        }

        return true;
    }
    catch (const vsg::Exception& ve)
    {
        std::cerr << "[Exception] - " << ve.message << " result = " << ve.result << std::endl;
        return false;
    }
}

void Engine::onEntityCtrl(const CigiEntityCtrlV4& ctrl)
{
    Entity* entity = findEntity(ctrl.GetEntityID());
    if (!entity)
    {
        std::cerr << "[WARN] EntityCtrl for unknown entity id=" << ctrl.GetEntityID() << std::endl;
        return;
    }
    entity->applyCtrl(ctrl);
}

void Engine::onEntityPose(const CigiEntityPositionCtrlV4& pose)
{
    if (pose.GetEntityID() == 0)
        return;
    Entity* entity = findEntity(pose.GetEntityID());
    if (!entity)
        return;
    entity->setPoseLla(vsg::dvec3{pose.GetLat(), pose.GetLon(), pose.GetAlt()},
                       vsg::dvec3{pose.GetYaw(), pose.GetPitch(), pose.GetRoll()});
}

void Engine::run()
{
    while (true)
    {
        if (!tickOnFrame())
        {
            break;
        }
    }
}
