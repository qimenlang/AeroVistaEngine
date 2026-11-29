#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "function/plants/PlantGroup.h"

#include <vsg/core/Array.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/nodes/VertexDraw.h>
#include <vsg/state/BufferInfo.h>

#include <cmath>

namespace
{

    vsg::ref_ptr<vsg::VertexDraw> meshFromVertices(vsg::ref_ptr<vsg::vec3Array> vertices)
    {
        auto draw = vsg::VertexDraw::create();
        draw->assignArrays({vertices});
        draw->vertexCount = static_cast<std::uint32_t>(vertices->size());
        draw->instanceCount = 1;
        return draw;
    }

    vsg::ref_ptr<vsg::VertexDraw> meshBox()
    {
        auto vertices = vsg::vec3Array::create(2);
        vertices->set(0, {0.0f, 0.0f, 0.0f});
        vertices->set(1, {2.0f, 3.0f, 6.0f});
        return meshFromVertices(vertices);
    }

    vsg::ref_ptr<vsg::VertexDraw> meshPoint()
    {
        auto vertices = vsg::vec3Array::create(1);
        vertices->set(0, {0.0f, 0.0f, 0.0f});
        return meshFromVertices(vertices);
    }

    double cellHalf()
    {
        return aerovista::cellSizeMeters * 0.5;
    }

    vsg::ref_ptr<vsg::InstanceNode> instanceNode(vsg::ref_ptr<vsg::Node> mesh, const aerovista::PlantTransform& pose)
    {
        auto instance = vsg::InstanceNode::create();
        auto translations = vsg::vec3Array::create(1);
        auto rotations = vsg::quatArray::create(1);
        auto scales = vsg::vec3Array::create(1);
        translations->set(0, pose.position);
        rotations->set(0, pose.rotation);
        scales->set(0, pose.scale);
        instance->translations = vsg::BufferInfo::create(translations);
        instance->rotations = vsg::BufferInfo::create(rotations);
        instance->scales = vsg::BufferInfo::create(scales);
        instance->firstInstance = 0;
        instance->instanceCount = 1;
        instance->child = mesh;
        return instance;
    }

    vsg::ref_ptr<vsg::InstanceNode> instanceNode(vsg::ref_ptr<vsg::Node> mesh, const std::vector<aerovista::PlantTransform>& poses)
    {
        const auto count = static_cast<std::uint32_t>(poses.size());
        auto translations = vsg::vec3Array::create(count);
        auto rotations = vsg::quatArray::create(count);
        auto scales = vsg::vec3Array::create(count);
        for (std::uint32_t index = 0; index < count; ++index)
        {
            translations->set(index, poses[index].position);
            rotations->set(index, poses[index].rotation);
            scales->set(index, poses[index].scale);
        }

        auto instance = vsg::InstanceNode::create();
        instance->translations = vsg::BufferInfo::create(translations);
        instance->rotations = vsg::BufferInfo::create(rotations);
        instance->scales = vsg::BufferInfo::create(scales);
        instance->firstInstance = 0;
        instance->instanceCount = count;
        instance->child = mesh;
        return instance;
    }

    void requireBox(const vsg::dbox& box, const vsg::dvec3& min, const vsg::dvec3& max)
    {
        REQUIRE(box.min.x == Catch::Approx(min.x));
        REQUIRE(box.min.y == Catch::Approx(min.y));
        REQUIRE(box.min.z == Catch::Approx(min.z));
        REQUIRE(box.max.x == Catch::Approx(max.x));
        REQUIRE(box.max.y == Catch::Approx(max.y));
        REQUIRE(box.max.z == Catch::Approx(max.z));
    }

    aerovista::PlantTile centeredTile()
    {
        aerovista::PlantTile tile;
        const double half = cellHalf();
        tile.key.center = {half, half, 0.0};
        tile.key.sideLength = aerovista::cellSizeMeters;
        return tile;
    }

} // namespace

// =============================================================================
// 分片写入方格中心和边长。中心是 (片号 + 0.5) × 边长，高度为 0
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。
// x = -0.1 的东向片号是 -1，所以球心 x 是负的半个边长。
// 不验收 map 的遍历顺序。
// =============================================================================
TEST_CASE("a split tile records the center of its cell square", "[unit][plants][PLANT-lod-bound]")
{
    std::vector<aerovista::PlantInstance> plants(2);
    plants[0].transform.position = {0.0f, 0.0f, 0.0f};
    plants[1].transform.position = {-0.1f, 0.0f, 0.0f};

    auto tiles = aerovista::splitPlantTiles(plants);
    auto origin = tiles.find({0, 0, 0});
    auto west = tiles.find({0, -1, 0});

    REQUIRE(origin != tiles.end());
    REQUIRE(west != tiles.end());
    REQUIRE(origin->second.key.sideLength == Catch::Approx(aerovista::cellSizeMeters));
    REQUIRE(origin->second.key.center.x == Catch::Approx(cellHalf()));
    REQUIRE(origin->second.key.center.y == Catch::Approx(cellHalf()));
    REQUIRE(origin->second.key.center.z == Catch::Approx(0.0));
    REQUIRE(west->second.key.center.x == Catch::Approx(-cellHalf()));
    REQUIRE(west->second.key.center.y == Catch::Approx(cellHalf()));
    REQUIRE(west->second.key.center.z == Catch::Approx(0.0));
}

// =============================================================================
// 一颗实例节点按位姿把子网格的 8 个角摆开，返回包围球和未摆放的单株半径
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。直接调用 computeBoundsForInstance。
// 顶点 (0,0,0) 与 (2,3,6)，未摆放对角线一半是 3.5。缩放 (2,3,4) 后盒子是 (0,0,0) 到 (4,9,24)。
// 绕天向转 90° 把 (x,y) 换成 (-y,x)，再平移到天向 10。
// 世界盒子是 (-9,0,10) 到 (0,4,34)。球心 (-4.5,2,22)，半径是对角线的一半。
// =============================================================================
TEST_CASE("an instance node places its mesh corners into a sphere", "[unit][plants][PLANT-lod-bound]")
{
    aerovista::PlantTransform pose;
    pose.position = {0.0f, 0.0f, 10.0f};
    const float halfTurn = static_cast<float>(std::sin(0.25 * 3.14159265358979323846));
    pose.rotation = {0.0f, 0.0f, halfTurn, halfTurn};
    pose.scale = {2.0f, 3.0f, 4.0f};

    const auto bound = aerovista::computeBoundsForInstance(*instanceNode(meshBox(), pose));

    REQUIRE(bound.plantRadius == Catch::Approx(3.5));
    REQUIRE(bound.sphere.center.x == Catch::Approx(-4.5));
    REQUIRE(bound.sphere.center.y == Catch::Approx(2.0));
    REQUIRE(bound.sphere.center.z == Catch::Approx(22.0));
    REQUIRE(bound.sphere.radius == Catch::Approx(0.5 * std::sqrt(673.0)));
}

// =============================================================================
// 三棵树的树根在同一水平面上时，世界盒子等于各棵摆好后的盒子并集，不另加边距
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。直接调用 boundsOfPlacedInstances。
// 本地盒子 (0,0,0)–(2,3,6)，单位旋转和缩放。位置 (0,0,0)、(8,1,0)、(1,5,0)。
// 去掉任意一棵，并集的某一个面就会收进去。网格高度仍算进盒子。单株半径传正数，不走位置球。
// =============================================================================
TEST_CASE("instances on one plane fill the union of their boxes", "[unit][plants][PLANT-lod-bound]")
{
    const vsg::dbox local({0.0, 0.0, 0.0}, {2.0, 3.0, 6.0});
    const std::vector<aerovista::PlantTransform> poses = {
        {{0.0f, 0.0f, 0.0f}},
        {{8.0f, 1.0f, 0.0f}},
        {{1.0f, 5.0f, 0.0f}},
    };

    const vsg::dbox world = aerovista::boundsOfPlacedInstances(*instanceNode(meshBox(), poses), local, 1.0);

    requireBox(world, {0.0, 0.0, 0.0}, {10.0, 8.0, 6.0});
}

// =============================================================================
// 同一组树改到不同高度后，世界盒子仍是各棵摆好后的盒子并集，不另加边距
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。直接调用 boundsOfPlacedInstances。
// 位置改为 (0,0,0)、(8,1,2)、(1,5,7)。高度差把并集顶面抬到 13，底面仍是 0。
// =============================================================================
TEST_CASE("instances at different heights fill the union of their boxes", "[unit][plants][PLANT-lod-bound]")
{
    const vsg::dbox local({-2.0, -3.0, -6.0}, {2.0, 3.0, 6.0});
    const std::vector<aerovista::PlantTransform> poses = {
        {{0.0f, 0.0f, 0.0f}},
        {{8.0f, 1.0f, 2.0f}},
        {{1.0f, 5.0f, 7.0f}},
    };

    const vsg::dbox world = aerovista::boundsOfPlacedInstances(*instanceNode(meshBox(), poses), local, 1.0);

    requireBox(world, {-2.0, -3.0, -6.0}, {10.0, 8.0, 13.0});
}

// =============================================================================
// 子网格退化成一个点时，包围球只包住实例位置，单株半径为 0
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。直接调用 computeBoundsForInstance。
// 缩放不再把点撑开。
// =============================================================================
TEST_CASE("a point-sized mesh bounds the instance position", "[unit][plants][PLANT-lod-bound]")
{
    aerovista::PlantTransform pose;
    pose.position = {4.0f, 5.0f, 6.0f};
    pose.scale = {2.0f, 2.0f, 2.0f};

    const auto bound = aerovista::computeBoundsForInstance(*instanceNode(meshPoint(), pose));

    REQUIRE(bound.plantRadius == Catch::Approx(0.0));
    REQUIRE(bound.sphere.center.x == Catch::Approx(4.0));
    REQUIRE(bound.sphere.center.y == Catch::Approx(5.0));
    REQUIRE(bound.sphere.center.z == Catch::Approx(6.0));
    REQUIRE(bound.sphere.radius == Catch::Approx(0.0));
}

// =============================================================================
// PlantTile 没有位姿时不建 LOD
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。
// 网格是有包围盒的，所以空的是位姿，不是网格。
// =============================================================================
TEST_CASE("a tile with no poses produces no LOD", "[unit][plants][PLANT-lod-bound]")
{
    auto tile = centeredTile();

    auto lod = aerovista::createPlantLods(tile, {{0.0, meshBox()}});

    REQUIRE_FALSE(lod);
}

// =============================================================================
// 后面一档的网格在轴上伸出第一档时，片包围球仍只按第一档
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。
// 第一档顶点 (0,0,0) 与 (2,0,0)，单位位姿下球心 (1,0,0)、半径 1。
// 第二档顶点到 (2,3,6)。若误用第二档，球心天向和北向都不再是 0。
// =============================================================================
TEST_CASE("a larger later mesh leaves the tile sphere on the first mesh", "[unit][plants][PLANT-lod-bound]")
{
    auto small = vsg::vec3Array::create(2);
    small->set(0, {0.0f, 0.0f, 0.0f});
    small->set(1, {2.0f, 0.0f, 0.0f});

    auto tile = centeredTile();
    tile.poses.resize(1);

    auto lod = aerovista::createPlantLods(tile, {{1.0, meshFromVertices(small)}, {0.0, meshBox()}});

    REQUIRE(lod);
    REQUIRE(lod->bound.center.x == Catch::Approx(1.0));
    REQUIRE(lod->bound.center.y == Catch::Approx(0.0));
    REQUIRE(lod->bound.center.z == Catch::Approx(0.0));
    REQUIRE(lod->bound.radius == Catch::Approx(1.0));
}

// =============================================================================
// 第一档量不到包围盒时，片包围球只包住实例位置，不改用后面有盒子的档
// （lod分层实例.md §4、§8，码 PLANT-lod-bound）。
// 第一档是没有顶点的节点。第二档顶点到 (2,3,6)。若误用第二档，半径不再是 0。
// =============================================================================
TEST_CASE("a first mesh without bounds bounds the instance positions", "[unit][plants][PLANT-lod-bound]")
{
    auto tile = centeredTile();
    tile.poses.resize(1);
    tile.poses[0].position = {5.0f, 0.0f, 7.0f};

    auto lod = aerovista::createPlantLods(tile, {{0.5, vsg::Node::create()}, {0.0, meshBox()}});

    REQUIRE(lod);
    REQUIRE(lod->bound.center.x == Catch::Approx(5.0));
    REQUIRE(lod->bound.center.y == Catch::Approx(0.0));
    REQUIRE(lod->bound.center.z == Catch::Approx(7.0));
    REQUIRE(lod->bound.radius == Catch::Approx(0.0));
}
