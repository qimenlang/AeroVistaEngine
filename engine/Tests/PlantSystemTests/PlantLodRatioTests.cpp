#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "function/plants/PlantGroup.h"

#include <vsg/core/Array.h>
#include <vsg/nodes/LOD.h>
#include <vsg/nodes/VertexDraw.h>

#include <cstdint>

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

    aerovista::PlantTile centeredTile()
    {
        aerovista::PlantTile tile;
        const double half = aerovista::cellSizeMeters * 0.5;
        tile.key.center = {half, half, 0.0};
        tile.key.sideLength = aerovista::cellSizeMeters;
        tile.poses.resize(1);
        return tile;
    }

} // namespace

// =============================================================================
// 调用方给出的单株占比按世界半径除以第一档单株半径写入各档，最后一档为 0
// （lod分层实例.md §5、§8，码 PLANT-lod-ratio）。
// 第一档顶点 (0,0,0) 与 (2,0,0)，单株半径 1。第二档更大，不参与单株半径。
// 两棵分别在东向 0 和 10，世界盒子东向 0 到 12，半径 6。占比 0.5、0.2、0。
// 第一档写入 3，大于 1，断言不截断。不验收位姿数组。
// =============================================================================
TEST_CASE("tile LOD ratios scale caller fractions by the tile radius over the plant radius", "[unit][plants][PLANT-lod-ratio]")
{
    auto small = vsg::vec3Array::create(2);
    small->set(0, {0.0f, 0.0f, 0.0f});
    small->set(1, {2.0f, 0.0f, 0.0f});

    auto tile = centeredTile();
    tile.poses.resize(2);
    tile.poses[1].position = {10.0f, 0.0f, 0.0f};

    const double plantRadius = 1.0;
    const double tileRadius = 6.0;
    auto lod = aerovista::createPlantLods(tile, {{0.5, meshFromVertices(small)}, {0.2, meshBox()}, {0.0, meshPoint()}});

    REQUIRE(lod);
    REQUIRE(lod->children.size() == 3);
    REQUIRE(lod->children[0].minimumScreenHeightRatio == Catch::Approx(0.5 * tileRadius / plantRadius));
    REQUIRE(lod->children[1].minimumScreenHeightRatio == Catch::Approx(0.2 * tileRadius / plantRadius));
    REQUIRE(lod->children[2].minimumScreenHeightRatio == Catch::Approx(0.0));
    REQUIRE(lod->children[0].minimumScreenHeightRatio > 1.0);
}

// =============================================================================
// 第一档退化成点时各档占比写入 0，包围球包住实例位置，LOD 仍然返回
// （lod分层实例.md §5、§8，码 PLANT-lod-ratio）。
// 三个点网格的对角线都是 0。占比本身合法。缩放不把点撑开。
// =============================================================================
TEST_CASE("a zero plant radius writes zero ratios and bounds the positions", "[unit][plants][PLANT-lod-ratio]")
{
    auto tile = centeredTile();
    tile.poses[0].position = {4.0f, 5.0f, 6.0f};
    tile.poses[0].scale = {2.0f, 3.0f, 4.0f};

    auto lod = aerovista::createPlantLods(tile, {{0.5, meshPoint()}, {0.2, meshPoint()}, {0.0, meshPoint()}});

    REQUIRE(lod);
    REQUIRE(lod->children.size() == 3);
    REQUIRE(lod->children[0].minimumScreenHeightRatio == Catch::Approx(0.0));
    REQUIRE(lod->children[1].minimumScreenHeightRatio == Catch::Approx(0.0));
    REQUIRE(lod->children[2].minimumScreenHeightRatio == Catch::Approx(0.0));
    REQUIRE(lod->bound.center.x == Catch::Approx(4.0));
    REQUIRE(lod->bound.center.y == Catch::Approx(5.0));
    REQUIRE(lod->bound.center.z == Catch::Approx(6.0));
    REQUIRE(lod->bound.radius == Catch::Approx(0.0));
}

// =============================================================================
// 占比不是从细到粗严格递减时不建 LOD
// （lod分层实例.md §5、§8，码 PLANT-lod-ratio）。
// 最后一项仍是 0。不通过只因为 0.2 后面跟着更大的 0.5。
// =============================================================================
TEST_CASE("screen fractions that do not strictly decrease produce no LOD", "[unit][plants][PLANT-lod-ratio]")
{
    auto tile = centeredTile();

    auto lod = aerovista::createPlantLods(tile, {{0.2, meshPoint()}, {0.5, meshBox()}, {0.0, meshPoint()}});

    REQUIRE_FALSE(lod);
}
