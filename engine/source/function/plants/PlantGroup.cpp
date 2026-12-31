#include "function/plants/PlantGroup.h"

#include <vsg/core/Array.h>
#include <vsg/io/Logger.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/state/BufferInfo.h>
#include <vsg/utils/ComputeBounds.h>

#include <cmath>
#include <cstdint>

namespace
{

    // 负向要用 floor。整数除法会向 0 截断，-0.1 米会进错片。
    int cellIndex(float meters)
    {
        return static_cast<int>(std::floor(static_cast<double>(meters) / aerovista::cellSizeMeters));
    }

    aerovista::CellKey keyOf(const aerovista::PlantInstance& plant)
    {
        const auto& position = plant.transform.position;
        aerovista::CellKey key;
        key.type = plant.type;
        key.east = cellIndex(position.x);
        key.north = cellIndex(position.y);
        key.sideLength = aerovista::cellSizeMeters;
        key.center = {(key.east + 0.5) * aerovista::cellSizeMeters, (key.north + 0.5) * aerovista::cellSizeMeters, 0.0};
        return key;
    }

    // 获取实例mesh的包围盒
    // 因为读入带了实例提示，网格里是 InstanceDrawIndexed。普通 accept 得到无效盒，所以套一个单实例节点，把未摆放的顶点走一遍。
    // 不带提示的另一次读入才会用 Cull/LOD 上的球扩成立方体。缩放默认是 0，必须写成 1，否则顶点被乘成原点。
    vsg::dbox localMeshBounds(const vsg::ref_ptr<vsg::Node>& mesh)
    {
        auto probe = vsg::InstanceNode::create();
        probe->child = mesh;
        probe->translations = vsg::BufferInfo::create(vsg::vec3Array::create(1));
        probe->rotations = vsg::BufferInfo::create(vsg::quatArray::create(1));
        probe->scales = vsg::BufferInfo::create(vsg::vec3Array::create(1, vsg::vec3{1.0f, 1.0f, 1.0f}));
        probe->firstInstance = 0;
        probe->instanceCount = 1;

        vsg::ComputeBounds bounds;
        probe->accept(bounds);
        return bounds.bounds;
    }

    double plantRadiusOf(const vsg::dbox& local)
    {
        if (!local.valid())
            return 0.0;
        return 0.5 * vsg::length(local.max - local.min);
    }

    vsg::dsphere sphereOf(const vsg::dbox& box)
    {
        return {(box.min + box.max) * 0.5, 0.5 * vsg::length(box.max - box.min)};
    }

    vsg::vec3 scaleCorner(const vsg::dvec3& corner, const vsg::vec3& scale)
    {
        return {static_cast<float>(corner.x) * scale.x, static_cast<float>(corner.y) * scale.y, static_cast<float>(corner.z) * scale.z};
    }

    void addPlacedCorner(vsg::dbox& world, const vsg::vec3& translation, const vsg::quat& rotation, const vsg::vec3& scale, const vsg::dvec3& corner)
    {
        const vsg::vec3 placed = translation + rotation * scaleCorner(corner, scale);
        world.add(static_cast<double>(placed.x), static_cast<double>(placed.y), static_cast<double>(placed.z));
    }

    void addPlacedBox(vsg::dbox& world, const vsg::dbox& local, const vsg::vec3& translation, const vsg::quat& rotation, const vsg::vec3& scale)
    {
        const double x[2] = {local.min.x, local.max.x};
        const double y[2] = {local.min.y, local.max.y};
        const double z[2] = {local.min.z, local.max.z};
        for (const double cornerX : x)
        {
            for (const double cornerY : y)
            {
                for (const double cornerZ : z)
                    addPlacedCorner(world, translation, rotation, scale, {cornerX, cornerY, cornerZ});
            }
        }
    }

    vsg::dbox boundsOfPositions(const vsg::InstanceNode& instance)
    {
        vsg::dbox world;
        const auto translations = instance.getTranslations();
        const std::uint32_t end = instance.firstInstance + instance.instanceCount;
        for (std::uint32_t index = instance.firstInstance; index < end; ++index)
            world.add(translations->at(index));
        return world;
    }

    struct SharedPose
    {
        vsg::ref_ptr<vsg::BufferInfo> translations;
        vsg::ref_ptr<vsg::BufferInfo> rotations;
        vsg::ref_ptr<vsg::BufferInfo> scales;
        std::uint32_t count = 0;
    };

    // setTranslations 每次都会新建 BufferInfo。各档要共用同一份，只能直接挂这三份对象。
    SharedPose createSharedPose(const std::vector<aerovista::PlantTransform>& poses)
    {
        const auto count = static_cast<std::uint32_t>(poses.size());
        auto translations = vsg::vec3Array::create(count);
        auto rotations = vsg::quatArray::create(count);
        auto scales = vsg::vec3Array::create(count);
        for (std::uint32_t index = 0; index < count; ++index)
        {
            translations->at(index) = poses[index].position;
            rotations->at(index) = poses[index].rotation;
            scales->at(index) = poses[index].scale;
        }

        return {vsg::BufferInfo::create(translations), vsg::BufferInfo::create(rotations), vsg::BufferInfo::create(scales), count};
    }

    vsg::ref_ptr<vsg::InstanceNode> createInstance(const SharedPose& pose, vsg::ref_ptr<vsg::Node> mesh)
    {
        auto instance = vsg::InstanceNode::create();
        instance->translations = pose.translations;
        instance->rotations = pose.rotations;
        instance->scales = pose.scales;
        instance->firstInstance = 0;
        instance->instanceCount = pose.count;
        instance->child = mesh;
        return instance;
    }

    bool rejectScreenFractions(const char* reason)
    {
        vsg::log(vsg::Logger::LOGGER_WARN, "createPlantLods: ", reason);
        return false;
    }

    // 最粗档固定为 0，不参与除法。前面每一项必须大于后一项，两档阈值不能相同。
    bool screenFractionsAreValid(const std::vector<aerovista::PlantLodMesh>& levels)
    {
        if (levels.back().screenFraction != 0.0)
            return rejectScreenFractions("the last screen fraction is not 0");

        for (std::size_t index = 0; index + 1 < levels.size(); ++index)
        {
            const double value = levels[index].screenFraction;
            if (!std::isfinite(value))
                return rejectScreenFractions("a screen fraction is not finite");
            if (value <= 0.0)
                return rejectScreenFractions("a screen fraction is not greater than 0");
            if (value <= levels[index + 1].screenFraction)
                return rejectScreenFractions("screen fractions are not strictly decreasing");
        }
        return true;
    }

    // 单株半径为 0 时公式无定义。最粗档由调用处单独写成 0。
    double scaledRatio(double fraction, double plantRadius, double tileRadius)
    {
        if (plantRadius == 0.0)
            return 0.0;
        return fraction * tileRadius / plantRadius;
    }

} // namespace

namespace aerovista
{

    // 单株半径为 0 时网格没有体积，世界盒子只包住实例位置。否则把本地盒子的 8 个角按每棵树的位姿放进去。
    vsg::dbox boundsOfPlacedInstances(const vsg::InstanceNode& instance, const vsg::dbox& local, double plantRadius)
    {
        if (plantRadius == 0.0)
            return boundsOfPositions(instance);

        vsg::dbox world;
        const auto translations = instance.getTranslations();
        const auto rotations = instance.getRotations();
        const auto scales = instance.getScales();
        const std::uint32_t end = instance.firstInstance + instance.instanceCount;
        for (std::uint32_t index = instance.firstInstance; index < end; ++index)
            addPlacedBox(world, local, translations->at(index), rotations->at(index), scales->at(index));
        return world;
    }

    InstanceBound computeBoundsForInstance(const vsg::InstanceNode& instance)
    {
        const vsg::dbox localBounds = localMeshBounds(instance.child);
        const double plantRadius = plantRadiusOf(localBounds);
        const vsg::dbox world = boundsOfPlacedInstances(instance, localBounds, plantRadius);

        InstanceBound bound;
        bound.plantRadius = plantRadius;
        bound.sphere = sphereOf(world);
        return bound;
    }

    std::vector<PlantInstance> fakeTreePose(int forestSideNum, float spacing)
    {
        std::vector<PlantInstance> plants;
        const int count = forestSideNum * forestSideNum;
        plants.reserve(static_cast<std::size_t>(count));
        // (边长 - 1) / 2 把网格中心放在原点。偶数边长时没有树压在轴上，四象限棵数相同。
        const float origin = (static_cast<float>(forestSideNum) - 1.0f) * 0.5f;
        for (int index = 0; index < count; ++index)
        {
            const float east = (static_cast<float>(index % forestSideNum) - origin) * spacing;
            const float north = (static_cast<float>(index / forestSideNum) - origin) * spacing;
            PlantInstance plant;
            plant.transform.position = {east, north, 0.0f};
            plants.push_back(plant);
        }
        return plants;
    }

    std::map<CellKey, PlantTile> splitPlantTiles(const std::vector<PlantInstance>& plants)
    {
        std::map<CellKey, PlantTile> tiles;
        for (const auto& plant : plants)
        {
            const auto key = keyOf(plant);
            auto& tile = tiles[key];
            tile.key = key;
            tile.poses.push_back(plant.transform);
        }
        return tiles;
    }

    vsg::ref_ptr<vsg::LOD> createPlantLods(const PlantTile& tile, const std::vector<PlantLodMesh>& levels)
    {
        if (tile.poses.empty())
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "createPlantLods: no poses");
            return {};
        }
        if (levels.empty())
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "createPlantLods: no meshes");
            return {};
        }
        if (!screenFractionsAreValid(levels))
            return {};

        vsg::ref_ptr<vsg::Node> boundMesh;
        for (const auto& level : levels)
        {
            if (level.mesh)
            {
                boundMesh = level.mesh;
                break;
            }
        }
        if (!boundMesh)
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "createPlantLods: no mesh lod");
            return {};
        }

        const auto pose = createSharedPose(tile.poses);
        const auto boundInstance = createInstance(pose, boundMesh);
        const InstanceBound measured = computeBoundsForInstance(*boundInstance);
        auto lod = vsg::LOD::create();
        lod->bound = measured.sphere;
        const auto last = levels.size() - 1;
        for (std::size_t index = 0; index < levels.size(); ++index)
        {
            const double ratio =
                index == last ? 0.0
                              : scaledRatio(levels[index].screenFraction, measured.plantRadius, measured.sphere.radius);
            const auto& level = levels[index];
            vsg::ref_ptr<vsg::Node> child;
            if (level.mesh)
                child = createInstance(pose, level.mesh);
            else if (level.impostor)
                child = createInstance(pose, level.impostor);
            lod->addChild({ratio, child});
        }
        return lod;
    }

} // namespace aerovista
