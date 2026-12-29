#include "function/plants/PlantSystemAttach.h"

#include "function/plants/PlantGroup.h"

#include <vsg/io/Logger.h>
#include <vsg/io/read.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/utils/ComputeBounds.h>
#include <vsg/utils/SharedObjects.h>

#include <algorithm>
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

    vsg::ref_ptr<vsg::Options> instanceOptions(vsg::ref_ptr<vsg::Options> options)
    {
        // 不改调用方的 Options，避免实体加载也被打开实例提示。
        // InstanceNode 只绘制 InstanceDraw，读 glTF 时必须带上这份提示。
        // 实例读入会把变换写进顶点。另建 SharedObjects，避免改到普通实体已经装入的同路径网格。
        auto copy = vsg::Options::create(*options);
        copy->sharedObjects = vsg::SharedObjects::create();
        copy->instanceNodeHint = vsg::Options::INSTANCE_TRANSLATIONS | vsg::Options::INSTANCE_ROTATIONS |
                                 vsg::Options::INSTANCE_SCALES;
        return copy;
    }

    bool typeAlreadyUsed(const std::vector<int>& types, int type)
    {
        return std::find(types.begin(), types.end(), type) != types.end();
    }

    bool tilesContainType(const std::map<aerovista::CellKey, aerovista::PlantTile>& tiles, int type)
    {
        for (const auto& entry : tiles)
        {
            if (entry.first.type == type)
                return true;
        }
        return false;
    }

    std::vector<aerovista::PlantLodMesh> loadLevels(const aerovista::PlantSpeciesConfig& species, vsg::ref_ptr<vsg::Options> options)
    {
        std::vector<aerovista::PlantLodMesh> loaded;
        for (const auto& level : species.lodConfig)
        {
            const vsg::Path path = vsg::Path(species.speciesDirectory) / vsg::Path(level.file);
            auto mesh = vsg::read(path, options).cast<vsg::Node>();
            if (!mesh)
            {
                vsg::log(vsg::Logger::LOGGER_WARN, "attachPlantsSystem: skip unreadable lod ", path);
                continue;
            }
            loaded.push_back({level.screenFraction, mesh});
        }
        return loaded;
    }

    void addLods(vsg::Group& anchor, const std::map<aerovista::CellKey, aerovista::PlantTile>& tiles, int type,
                 const std::vector<aerovista::PlantLodMesh>& loaded)
    {
        for (const auto& entry : tiles)
        {
            if (entry.first.type != type)
                continue;
            auto lod = aerovista::createPlantLods(entry.second, loaded);
            if (!lod)
                continue;
            anchor.addChild(lod);
        }
    }

    void hangConfiguredSpecies(vsg::Group& anchor, const std::map<aerovista::CellKey, aerovista::PlantTile>& tiles,
                               const std::vector<aerovista::PlantSpeciesConfig>& species, vsg::ref_ptr<vsg::Options> options)
    {
        std::vector<int> usedTypes;
        for (const auto& one : species)
        {
            if (typeAlreadyUsed(usedTypes, one.type))
            {
                vsg::log(vsg::Logger::LOGGER_WARN, "attachPlantsSystem: skip repeated species type ", one.type);
                continue;
            }
            usedTypes.push_back(one.type);
            if (!tilesContainType(tiles, one.type))
                continue;
            const auto loaded = loadLevels(one, options);
            if (loaded.empty())
                continue;
            addLods(anchor, tiles, one.type, loaded);
        }
    }

} // namespace

void attachPlantsSystem(vsg::Group& scene, vsg::ref_ptr<vsg::EllipsoidModel> ellipsoid,
                        const std::vector<aerovista::PlantSpeciesConfig>& species, vsg::ref_ptr<vsg::Options> options)
{
    // 植被系统设计 §4：10×10，间距 10 米。
    const auto tiles = aerovista::splitPlantTiles(aerovista::fakeTreePose(10, 10.0f));
    auto anchor = PlantAnchor::create(anchorMatrix(ellipsoid.get()));
    hangConfiguredSpecies(*anchor, tiles, species, instanceOptions(options));
    if (anchor->children.empty())
        return;
    scene.addChild(anchor);
}
