#include "function/plants/PlantGroup.h"

#include <vsg/core/Array.h>
#include <vsg/io/Logger.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/state/BufferInfo.h>
#include <vsg/utils/ComputeBounds.h>

#include <algorithm>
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

    double largestScale(const std::vector<aerovista::PlantTransform>& poses)
    {
        double largest = 0.0;
        for (const auto& pose : poses)
        {
            const double component = std::max(std::abs(static_cast<double>(pose.scale.x)),
                                              std::max(std::abs(static_cast<double>(pose.scale.y)), std::abs(static_cast<double>(pose.scale.z))));
            largest = std::max(largest, component);
        }
        return largest;
    }

    // 没有顶点的档按 0。全部都没有包围盒时单株半径是 0，仍写片包围球。
    double largestPlantRadius(const std::vector<vsg::ref_ptr<vsg::Node>>& meshes)
    {
        double largest = 0.0;
        for (const auto& mesh : meshes)
        {
            vsg::ComputeBounds bounds;
            mesh->accept(bounds);
            if (!bounds.bounds.valid())
                continue;

            const double radius = 0.5 * vsg::length(bounds.bounds.max - bounds.bounds.min);
            largest = std::max(largest, radius);
        }
        return largest;
    }

    vsg::dsphere tileSphere(const aerovista::PlantTile& tile, double plantRadius)
    {
        const double squareRadius = tile.key.sideLength * 0.5 * std::sqrt(2.0);
        return {tile.key.center, squareRadius + plantRadius * largestScale(tile.poses)};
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
    bool screenFractionsAreValid(const std::vector<double>& fractions, std::size_t meshCount)
    {
        if (fractions.size() != meshCount)
        {
            vsg::log(vsg::Logger::LOGGER_WARN,
                     "createPlantLods: screen fraction count ",
                     fractions.size(),
                     " does not match mesh count ",
                     meshCount);
            return false;
        }
        if (fractions.back() != 0.0)
            return rejectScreenFractions("the last screen fraction is not 0");

        for (std::size_t index = 0; index + 1 < fractions.size(); ++index)
        {
            const double value = fractions[index];
            if (!std::isfinite(value))
                return rejectScreenFractions("a screen fraction is not finite");
            if (value <= 0.0)
                return rejectScreenFractions("a screen fraction is not greater than 0");
            if (value <= fractions[index + 1])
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

    std::vector<PlantInstance> fakeTreePose()
    {
        std::vector<PlantInstance> plants;
        plants.reserve(100);
        for (int index = 0; index < 100; ++index)
        {
            const float east = (static_cast<float>(index % 10) - 4.5f) * 10.0f;
            const float north = (static_cast<float>(index / 10) - 4.5f) * 10.0f;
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

    vsg::ref_ptr<vsg::LOD> createPlantLods(const PlantTile& tile,
                                           const std::vector<vsg::ref_ptr<vsg::Node>>& meshes,
                                           const std::vector<double>& screenFractions)
    {
        if (tile.poses.empty())
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "createPlantLods: no poses");
            return {};
        }
        if (meshes.empty())
        {
            vsg::log(vsg::Logger::LOGGER_WARN, "createPlantLods: no meshes");
            return {};
        }
        if (!screenFractionsAreValid(screenFractions, meshes.size()))
            return {};

        const double plantRadius = largestPlantRadius(meshes);
        const auto bound = tileSphere(tile, plantRadius);
        const auto pose = createSharedPose(tile.poses);
        auto lod = vsg::LOD::create();
        lod->bound = bound;
        const auto last = meshes.size() - 1;
        for (std::size_t index = 0; index < meshes.size(); ++index)
        {
            const double ratio = index == last ? 0.0 : scaledRatio(screenFractions[index], plantRadius, bound.radius);
            lod->addChild({ratio, createInstance(pose, meshes[index])});
        }
        return lod;
    }

} // namespace aerovista
