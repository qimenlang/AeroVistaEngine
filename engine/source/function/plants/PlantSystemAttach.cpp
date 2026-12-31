#include "function/plants/PlantSystemAttach.h"

#include "function/plants/ImpostorAttach.h"
#include "function/plants/PlantGroup.h"

#include <vsg/maths/transform.h>

#include <vsg/io/Logger.h>
#include <vsg/io/read.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/utils/ComputeBounds.h>
#include <vsg/utils/SharedObjects.h>

#include <algorithm>
#include <optional>
#include <vector>

#ifndef RESOURCE_DIR
#    define RESOURCE_DIR "."
#endif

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

    vsg::ref_ptr<vsg::Options> ordinaryOptions(vsg::ref_ptr<vsg::Options> options)
    {
        // 枢轴要量未改写的网格。实例提示会把轴向变换写进顶点。
        auto copy = vsg::Options::create(*options);
        copy->sharedObjects = vsg::SharedObjects::create();
        copy->instanceNodeHint = 0;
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

    vsg::Path speciesPath(const aerovista::PlantSpeciesConfig& species, const std::string& file)
    {
        return vsg::Path(RESOURCE_DIR) / species.speciesDirectory / file;
    }

    vsg::dbox localMeshBounds(const vsg::ref_ptr<vsg::Node>& mesh)
    {
        vsg::ComputeBounds bounds;
        bounds.useNodeBounds = false;
        mesh->accept(bounds);
        return bounds.bounds;
    }

    std::optional<vsg::dvec3> firstMeshPivot(const aerovista::PlantSpeciesConfig& species, vsg::ref_ptr<vsg::Options> options)
    {
        for (const auto& level : species.lodConfig)
        {
            if (level.lodType != aerovista::PlantLodKind::MESH)
                continue;
            auto mesh = vsg::read(speciesPath(species, level.file), options).cast<vsg::Node>();
            if (!mesh)
                continue;
            const vsg::dbox bounds = localMeshBounds(mesh);
            if (!bounds.valid())
                continue;
            return (bounds.min + bounds.max) * 0.5;
        }
        return std::nullopt;
    }

    bool fractionsRemainValid(const std::vector<aerovista::PlantLodMesh>& loaded)
    {
        if (loaded.empty() || loaded.back().screenFraction != 0.0)
            return false;
        for (std::size_t index = 0; index + 1 < loaded.size(); ++index)
        {
            if (loaded[index].screenFraction <= loaded[index + 1].screenFraction)
                return false;
        }
        return true;
    }

    std::optional<aerovista::PlantLodMesh> loadMeshLevel(const aerovista::PlantSpeciesConfig& species,
                                                         const aerovista::PlantLodLevel& level,
                                                         vsg::ref_ptr<vsg::Options> options)
    {
        const vsg::Path path = speciesPath(species, level.file);
        auto mesh = vsg::read(path, options).cast<vsg::Node>();
        if (!mesh)
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "attachPlants: skip unreadable lod ", path);
            return std::nullopt;
        }
        return aerovista::PlantLodMesh{level.screenFraction, mesh, {}};
    }

    std::optional<aerovista::PlantLodMesh> loadImpostorLevel(const aerovista::PlantSpeciesConfig& species,
                                                             const aerovista::PlantLodLevel& level,
                                                             const vsg::dvec3& pivot,
                                                             vsg::ref_ptr<vsg::Options> options)
    {
        auto card = createPlantImpostor(species.speciesDirectory, level.impostor, pivot, options);
        if (!card)
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "attachPlants: skip unreadable impostor lod");
            return std::nullopt;
        }
        return aerovista::PlantLodMesh{level.screenFraction, {}, card};
    }

    std::vector<aerovista::PlantLodMesh> loadLevels(const aerovista::PlantSpeciesConfig& species,
                                                    vsg::ref_ptr<vsg::Options> meshOptions,
                                                    vsg::ref_ptr<vsg::Options> cardOptions)
    {
        const auto pivot = firstMeshPivot(species, ordinaryOptions(cardOptions));
        std::vector<aerovista::PlantLodMesh> loaded;
        bool hasMesh = false;
        for (const auto& level : species.lodConfig)
        {
            if (level.lodType == aerovista::PlantLodKind::MESH)
            {
                auto mesh = loadMeshLevel(species, level, meshOptions);
                if (!mesh)
                    continue;
                loaded.push_back(std::move(*mesh));
                hasMesh = true;
                continue;
            }
            if (!pivot)
            {
                vsg::log(vsg::Logger::LOGGER_WARN, "attachPlants: skip impostor lod without a mesh pivot");
                continue;
            }
            auto card = loadImpostorLevel(species, level, *pivot, cardOptions);
            if (!card)
                continue;
            loaded.push_back(std::move(*card));
        }
        if (!hasMesh || !fractionsRemainValid(loaded))
            return {};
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
        const auto meshes = instanceOptions(options);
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
            const auto loaded = loadLevels(one, meshes, options);
            if (loaded.empty())
                continue;
            addLods(anchor, tiles, one.type, loaded);
        }
    }

    const aerovista::PlantSpeciesConfig* firstSpeciesOfType(const std::vector<aerovista::PlantSpeciesConfig>& species,
                                                            int type)
    {
        for (const auto& one : species)
        {
            if (one.type == type)
                return &one;
        }
        return nullptr;
    }

    vsg::quat rotationFromYpr(const aerovista::config::Vec3Config& eulerYprDeg)
    {
        const vsg::dquat qRoll(vsg::radians(eulerYprDeg.z), vsg::dvec3(0.0, 1.0, 0.0));
        const vsg::dquat qPitch(vsg::radians(eulerYprDeg.y), vsg::dvec3(1.0, 0.0, 0.0));
        const vsg::dquat qYaw(vsg::radians(eulerYprDeg.x), vsg::dvec3(0.0, 0.0, 1.0));
        const vsg::dquat rotation = qYaw * qPitch * qRoll;
        return {static_cast<float>(rotation.x), static_cast<float>(rotation.y), static_cast<float>(rotation.z),
                static_cast<float>(rotation.w)};
    }

    aerovista::PlantInstance lodInstanceOf(const aerovista::PlantInstanceConfig& instance)
    {
        aerovista::PlantInstance plant;
        plant.type = instance.type;
        plant.transform.position = {static_cast<float>(instance.position.x), static_cast<float>(instance.position.y),
                                    static_cast<float>(instance.position.z)};
        plant.transform.rotation = rotationFromYpr(instance.eulerYprDeg);
        plant.transform.scale = {static_cast<float>(instance.scale.x), static_cast<float>(instance.scale.y),
                                 static_cast<float>(instance.scale.z)};
        return plant;
    }

    const aerovista::PlantLodLevel* lastImpostorLevel(const aerovista::PlantSpeciesConfig& species)
    {
        for (auto it = species.lodConfig.rbegin(); it != species.lodConfig.rend(); ++it)
        {
            if (it->lodType == aerovista::PlantLodKind::IMPOSTOR)
                return &*it;
        }
        return nullptr;
    }

    void hangImpostorInstances(vsg::Group& anchor, const std::vector<aerovista::PlantSpeciesConfig>& species,
                               const std::vector<aerovista::PlantInstanceConfig>& instances,
                               vsg::ref_ptr<vsg::Options> options)
    {
        for (const auto& instance : instances)
        {
            if (instance.draw != aerovista::PlantDrawKind::IMPOSTOR)
                continue;
            const auto* one = firstSpeciesOfType(species, instance.type);
            if (!one)
                continue;
            const auto* level = lastImpostorLevel(*one);
            if (!level)
            {
                vsg::log(vsg::Logger::LOGGER_WARN, "attachPlantsSystem: no impostor lod for type ", instance.type);
                continue;
            }
            const auto pivot = firstMeshPivot(*one, ordinaryOptions(options));
            if (!pivot)
            {
                vsg::log(vsg::Logger::LOGGER_WARN, "attachPlantsSystem: no mesh pivot for impostor type ", instance.type);
                continue;
            }
            auto card = createPlantImpostor(one->speciesDirectory, level->impostor, *pivot, options);
            if (!card)
            {
                vsg::log(vsg::Logger::LOGGER_WARN, "attachPlantsSystem: skip unreadable impostor card");
                continue;
            }
            auto placed = vsg::MatrixTransform::create();
            placed->matrix = vsg::translate(instance.position.x, instance.position.y, instance.position.z) *
                             vsg::rotate(vsg::dquat(rotationFromYpr(instance.eulerYprDeg))) *
                             vsg::scale(instance.scale.x, instance.scale.y, instance.scale.z);
            placed->addChild(wrapPlantImpostor(card));
            anchor.addChild(placed);
        }
    }

    std::vector<aerovista::PlantInstance> lodInstancesOf(const std::vector<aerovista::PlantInstanceConfig>& instances)
    {
        std::vector<aerovista::PlantInstance> plants;
        for (const auto& instance : instances)
        {
            if (instance.draw == aerovista::PlantDrawKind::LOD)
                plants.push_back(lodInstanceOf(instance));
        }
        return plants;
    }

} // namespace

void attachPlantsSystem(vsg::Group& scene, vsg::ref_ptr<vsg::EllipsoidModel> ellipsoid,
                        const std::vector<aerovista::PlantSpeciesConfig>& species,
                        const std::vector<aerovista::PlantInstanceConfig>& instances, vsg::ref_ptr<vsg::Options> options)
{
    auto anchor = PlantAnchor::create(anchorMatrix(ellipsoid.get()));
    const auto tiles = aerovista::splitPlantTiles(lodInstancesOf(instances));
    hangConfiguredSpecies(*anchor, tiles, species, options);
    hangImpostorInstances(*anchor, species, instances, options);
    if (anchor->children.empty())
        return;
    scene.addChild(anchor);
}

void attachOriginPlantLod(vsg::Group& scene, const std::vector<aerovista::PlantSpeciesConfig>& species,
                          vsg::ref_ptr<vsg::Options> options)
{
    const auto* field = firstSpeciesOfType(species, 0);
    if (!field)
    {
        vsg::log(vsg::Logger::LOGGER_WARN, "attachOriginPlantLod: no type 0 species");
        return;
    }

    const auto loaded = loadLevels(*field, instanceOptions(options), options);
    if (loaded.empty())
        return;

    aerovista::PlantTile tile;
    tile.poses.resize(1);
    auto lod = aerovista::createPlantLods(tile, loaded);
    if (!lod)
        return;

    auto anchor = PlantAnchor::create(vsg::dmat4{});
    anchor->addChild(lod);
    scene.addChild(anchor);
}
