#include "function/scene/PlantSystemAttach.h"

#include "function/plants/PlantGroup.h"
#include "function/plants/PlantLodScan.h"

#include <vsg/io/Logger.h>
#include <vsg/io/read.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/utils/ComputeBounds.h>

#include <vector>

namespace
{

    const vsg::dvec3 standInLla{39.9087, 116.3975, 0.0};

    class PlantAnchor : public vsg::Inherit<vsg::MatrixTransform, PlantAnchor>
    {
    public:
        explicit PlantAnchor(const vsg::dmat4& inMatrix) :
            Inherit(inMatrix)
        {
        }

        void accept(vsg::Visitor& visitor) override
        {
            visitor.apply(static_cast<vsg::MatrixTransform&>(*this));
        }

        // 启动时的场景包围盒不纳入植被，避免整片树林改掉初始相机。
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

    vsg::dmat4 anchorMatrix(const vsg::EllipsoidModel* ellipsoid)
    {
        if (!ellipsoid)
            return {};
        return ellipsoid->computeLocalToWorldTransform(standInLla);
    }

    // 档数决定的临时假占比。最后一项为 0，前面严格递减。以后改从 JSON 读。
    std::vector<double> fakeScreenFractions(std::size_t count)
    {
        std::vector<double> fractions(count, 0.0);
        for (std::size_t index = 0; index + 1 < count; ++index)
            fractions[index] = static_cast<double>(count - 1 - index);
        return fractions;
    }

    std::vector<vsg::ref_ptr<vsg::Node>> loadLodMeshes(const vsg::Path& speciesDirectory, vsg::ref_ptr<vsg::Options> options)
    {
        // 不改调用方的 Options，避免实体加载也被打开实例提示。
        // InstanceNode 只绘制 InstanceDraw，读 glTF 时必须带上这份提示。
        auto instanceOptions = vsg::Options::create(*options);
        instanceOptions->instanceNodeHint = vsg::Options::INSTANCE_TRANSLATIONS | vsg::Options::INSTANCE_ROTATIONS |
                                            vsg::Options::INSTANCE_SCALES;

        std::vector<vsg::ref_ptr<vsg::Node>> meshes;
        for (const auto& file : aerovista::collectPlantLodFiles(speciesDirectory))
        {
            auto mesh = vsg::read(file.path, instanceOptions).cast<vsg::Node>();
            if (!mesh)
            {
                vsg::log(vsg::Logger::LOGGER_WARN, "attachPlantsSystem: skip unreadable lod ", file.path);
                continue;
            }
            meshes.push_back(mesh);
        }
        return meshes;
    }

    vsg::ref_ptr<PlantAnchor> plantAnchor(const vsg::EllipsoidModel* ellipsoid,
                                          const std::vector<vsg::ref_ptr<vsg::Node>>& meshes)
    {
        const auto fractions = fakeScreenFractions(meshes.size());
        auto anchor = PlantAnchor::create(anchorMatrix(ellipsoid));
        for (const auto& entry : aerovista::splitPlantTiles(aerovista::fakeTreePose()))
            anchor->addChild(aerovista::createPlantLods(entry.second, meshes, fractions));
        return anchor;
    }

} // namespace

void attachPlantsSystem(vsg::Group& scene, vsg::ref_ptr<vsg::EllipsoidModel> ellipsoid, const vsg::Path& speciesDirectory,
                        vsg::ref_ptr<vsg::Options> options)
{
    const auto meshes = loadLodMeshes(speciesDirectory, options);
    if (meshes.empty())
        return;

    auto anchor = plantAnchor(ellipsoid.get(), meshes);
    if (!anchor)
        return;
    scene.addChild(anchor);
}
