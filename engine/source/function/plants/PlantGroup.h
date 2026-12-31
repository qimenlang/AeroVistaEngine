#pragma once

#include <vsg/maths/box.h>
#include <vsg/maths/quat.h>
#include <vsg/maths/sphere.h>
#include <vsg/maths/vec3.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/nodes/LOD.h>
#include <vsg/nodes/Node.h>

#include <map>
#include <vector>

namespace aerovista
{
    // 划片边长的唯一字面量。JSON 配置之前，分片和测试都用这个值。
    constexpr double cellSizeMeters = 256.0;
    struct PlantTransform
    {
        vsg::vec3 position;
        vsg::quat rotation{0.0f, 0.0f, 0.0f, 1.0f};
        vsg::vec3 scale{1.0f, 1.0f, 1.0f};
    };

    struct PlantInstance
    {
        int type = 0;
        PlantTransform transform;
    };

    // east、north 是 floor(米 / cellSizeMeters) 的片号，不是米。天向不参与。
    struct CellKey
    {
        int type = 0;
        int east = 0;
        int north = 0;
        vsg::dvec3 center;
        double sideLength = cellSizeMeters;

        bool operator<(const CellKey& rhs) const
        {
            if (type != rhs.type)
                return type < rhs.type;
            if (east != rhs.east)
                return east < rhs.east;
            return north < rhs.north;
        }

        bool operator==(const CellKey& rhs) const
        {
            return type == rhs.type && east == rhs.east && north == rhs.north;
        }
    };

    struct PlantTile
    {
        CellKey key;
        std::vector<PlantTransform> poses;
    };

    // 一档是一个占比加一个网格或一张 impostor 卡片。数组顺序是从细到粗。
    // mesh 与 impostor 只填其中一个。包围球取从细到粗第一档有网格的档。
    struct PlantLodMesh
    {
        double screenFraction = 0.0;
        vsg::ref_ptr<vsg::Node> mesh;
        vsg::ref_ptr<vsg::Node> impostor;
    };

    // 正方形每边 forestSideNum 棵，间距 spacing 米。网格中心在原点，偶数边长时四象限棵数相同，同一 type。
    // 挂接传入 10 与 10 时即植被系统设计 §4 的 100 棵。奇数边长时中间一行和一列落在轴上。
    std::vector<PlantInstance> fakeTreePose(int forestSideNum, float spacing);

    // 键是物种和片号。值里的 key 与 map 的键相同，位姿副本的组内顺序与输入一致。
    // map 的遍历顺序不验收。center、sideLength 不参与键的比较。
    std::map<CellKey, PlantTile> splitPlantTiles(const std::vector<PlantInstance>& plants);

    // 一颗实例节点的包围球，以及它子网格未摆放时的单株半径。
    // 调用方只传入从细到粗的第一档。更粗的档不进这个函数。
    struct InstanceBound
    {
        vsg::dsphere sphere;
        double plantRadius = 0.0;
    };

    // 摆好后的世界盒子。单株半径为 0 时只包住实例位置。
    // 否则是各棵本地盒子 8 个角的并集，不另加边距。
    vsg::dbox boundsOfPlacedInstances(const vsg::InstanceNode& instance, const vsg::dbox& local, double plantRadius);

    InstanceBound computeBoundsForInstance(const vsg::InstanceNode& instance);

    // 调用方传入一片 PlantTile，以及从细到粗的档。这里不读 glTF，也不再分片，也不从位姿重算方格中心。
    // 占比全部有限，从细到粗严格递减，最后一项为 0。不合法时记警告并返回空。
    // 合法时最后一档写入 0，其余为 占比 × 世界半径 / 单株半径。单株半径为 0 时各档写入 0。
    // 没有位姿或档数组为空时记警告并返回空。包围球按从细到粗第一档网格的 computeBoundsForInstance。
    // 没有任何网格档时记警告并返回空。mesh 档和 impostor 档都套 InstanceNode，共用这一片的位姿。
    vsg::ref_ptr<vsg::LOD> createPlantLods(const PlantTile& tile, const std::vector<PlantLodMesh>& levels);

} // namespace aerovista
