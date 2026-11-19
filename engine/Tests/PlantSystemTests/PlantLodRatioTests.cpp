#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "function/plants/PlantGroup.h"

#include <vsg/core/Array.h>
#include <vsg/nodes/LOD.h>
#include <vsg/nodes/VertexDraw.h>

#include <cmath>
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

    double squareRadius(double sideLength)
    {
        return sideLength * 0.5 * std::sqrt(2.0);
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
// 调用方给出的单株占比按片半径除以单株半径写入各档，最后一档为 0
// （lod分层实例.md §5、§8，码 PLANT-lod-ratio）。
// 三档对角线一半依次是 1、3.5、0，单株半径取 3.5。缩放 (2,3,4) 取 4。
// 占比 0.5、0.2、0。前两档的写入值都大于 1，断言不截断。不验收包围球和位姿。
// =============================================================================
TEST_CASE("tile LOD ratios scale caller fractions by the tile radius over the plant radius", "[unit][plants][PLANT-lod-ratio]")
{
    auto small = vsg::vec3Array::create(2);
    small->set(0, {0.0f, 0.0f, 0.0f});
    small->set(1, {2.0f, 0.0f, 0.0f});

    auto tile = centeredTile();
    tile.poses[0].scale = {2.0f, 3.0f, 4.0f};

    const double plantRadius = 3.5;
    const double tileRadius = squareRadius(aerovista::cellSizeMeters) + plantRadius * 4.0;
    auto lod = aerovista::createPlantLods(tile, {meshFromVertices(small), meshBox(), meshPoint()}, {0.5, 0.2, 0.0});

    REQUIRE(lod);
    REQUIRE(lod->children.size() == 3);
    REQUIRE(lod->children[0].minimumScreenHeightRatio == Catch::Approx(0.5 * tileRadius / plantRadius));
    REQUIRE(lod->children[1].minimumScreenHeightRatio == Catch::Approx(0.2 * tileRadius / plantRadius));
    REQUIRE(lod->children[2].minimumScreenHeightRatio == Catch::Approx(0.0));
    REQUIRE(lod->children[0].minimumScreenHeightRatio > 1.0);
}

// =============================================================================
// 单株半径为 0 时各档占比写入 0，LOD 仍然返回
// （lod分层实例.md §5、§8，码 PLANT-lod-ratio）。
// 三个点网格的对角线都是 0。占比本身合法。不验收包围球。
// =============================================================================
TEST_CASE("a zero plant radius writes zero ratios on every level", "[unit][plants][PLANT-lod-ratio]")
{
    auto tile = centeredTile();
    tile.poses[0].scale = {2.0f, 3.0f, 4.0f};

    auto lod = aerovista::createPlantLods(tile, {meshPoint(), meshPoint(), meshPoint()}, {0.5, 0.2, 0.0});

    REQUIRE(lod);
    REQUIRE(lod->children.size() == 3);
    REQUIRE(lod->children[0].minimumScreenHeightRatio == Catch::Approx(0.0));
    REQUIRE(lod->children[1].minimumScreenHeightRatio == Catch::Approx(0.0));
    REQUIRE(lod->children[2].minimumScreenHeightRatio == Catch::Approx(0.0));
}

// =============================================================================
// 占比个数与网格数不一致时不建 LOD
// （lod分层实例.md §5、§8，码 PLANT-lod-ratio）。
// 网格有包围盒，位姿也不是空的，空的原因只是占比少了一项。
// =============================================================================
TEST_CASE("a screen fraction list of the wrong length produces no LOD", "[unit][plants][PLANT-lod-ratio]")
{
    auto tile = centeredTile();

    auto lod = aerovista::createPlantLods(tile, {meshPoint(), meshBox(), meshPoint()}, {0.5, 0.0});

    REQUIRE_FALSE(lod);
}

// =============================================================================
// 占比不是从细到粗严格递减时不建 LOD
// （lod分层实例.md §5、§8，码 PLANT-lod-ratio）。
// 最后一项仍是 0，长度也与网格数相同。不通过只因为 0.2 后面跟着更大的 0.5。
// =============================================================================
TEST_CASE("screen fractions that do not strictly decrease produce no LOD", "[unit][plants][PLANT-lod-ratio]")
{
    auto tile = centeredTile();

    auto lod = aerovista::createPlantLods(tile, {meshPoint(), meshBox(), meshPoint()}, {0.2, 0.5, 0.0});

    REQUIRE_FALSE(lod);
}
