#include <catch2/catch_test_macros.hpp>

#include "function/plants/PlantGroup.h"
#include "function/plants/PlantLodScan.h"
#include "function/scene/PlantSystemAttach.h"

#include <vsg/app/EllipsoidModel.h>
#include <vsg/io/Options.h>
#include <vsg/io/read.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/nodes/LOD.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/utils/ComputeBounds.h>
#include <vsgXchange/all.h>

#include <cmath>

#ifndef RESOURCE_DIR
#    define RESOURCE_DIR "."
#endif

namespace
{

    const char* speciesRelative = "models/plants/SM_BlackAlder_Seedling_01_PP";
    const vsg::dvec3 standInLla{39.9087, 116.3975, 0.0};

    vsg::Path speciesDirectory()
    {
        return vsg::Path(RESOURCE_DIR) / speciesRelative;
    }

    vsg::ref_ptr<vsg::Options> resourceOptions()
    {
        auto options = vsg::Options::create();
        options->add(vsgXchange::all::create());
        options->paths.push_back(vsg::Path(RESOURCE_DIR));
        return options;
    }

    bool near(double actual, double expected)
    {
        return std::abs(actual - expected) <= 1e-5;
    }

    void requireMatrix(const vsg::dmat4& actual, const vsg::dmat4& expected)
    {
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
                REQUIRE(near(actual(row, column), expected(row, column)));
        }
    }

    vsg::ref_ptr<vsg::MatrixTransform> matrixTransformChild(const vsg::Group& scene)
    {
        vsg::ref_ptr<vsg::MatrixTransform> anchor;
        for (const auto& child : scene.children)
        {
            auto transform = child.cast<vsg::MatrixTransform>();
            if (!transform)
                continue;
            REQUIRE_FALSE(anchor);
            anchor = transform;
        }
        return anchor;
    }

    bool centerMatches(const vsg::dvec3& center, const vsg::dvec3& expected)
    {
        return near(center.x, expected.x) && near(center.y, expected.y) && near(center.z, expected.z);
    }

    void requireTiles(const vsg::MatrixTransform& anchor, std::size_t levelCount)
    {
        REQUIRE(anchor.children.size() == 4);
        const double half = aerovista::cellSizeMeters * 0.5;
        const vsg::dvec3 expectedCenters[4] = {
            {-half, -half, 0.0},
            {-half, half, 0.0},
            {half, -half, 0.0},
            {half, half, 0.0},
        };
        bool seen[4] = {};
        for (const auto& child : anchor.children)
        {
            auto lod = child.cast<vsg::LOD>();
            REQUIRE(lod);
            REQUIRE(lod->children.size() == levelCount);
            for (const auto& level : lod->children)
            {
                auto instance = level.node.cast<vsg::InstanceNode>();
                REQUIRE(instance);
                REQUIRE(instance->instanceCount == 25);
            }
            bool matched = false;
            for (int index = 0; index < 4; ++index)
            {
                if (seen[index] || !centerMatches(lod->bound.center, expectedCenters[index]))
                    continue;
                seen[index] = true;
                matched = true;
                break;
            }
            REQUIRE(matched);
        }
    }

} // namespace

// =============================================================================
// fakeTreePose 的 100 棵在无椭球时挂成四个片级 LOD，锚点是单位矩阵
// （lod分层实例.md §3、§8，码 PLANT-system-attach）。
// 网格直接读 resources 里的 SM_BlackAlder_Seedling_01_PP。子节点数等于该目录按 §2 收集到的档数。
// 先读第一档，确认模型本身能读入。不验收占比公式，也不验收四个 LOD 的顺序。锚点不进 ComputeBounds。
// =============================================================================
TEST_CASE("one hundred trees hang as four tile lods on an identity anchor", "[integration][plants][PLANT-system-attach]")
{
    auto options = resourceOptions();
    auto lods = aerovista::collectPlantLodFiles(speciesDirectory());
    REQUIRE_FALSE(lods.empty());
    REQUIRE(vsg::read(lods.front().path, options));

    auto scene = vsg::Group::create();

    attachPlantsSystem(*scene, {}, speciesDirectory(), options);

    auto anchor = matrixTransformChild(*scene);
    REQUIRE(anchor);
    requireMatrix(anchor->matrix, {});
    requireTiles(*anchor, lods.size());

    vsg::ComputeBounds bounds;
    anchor->accept(bounds);
    REQUIRE_FALSE(bounds.bounds.valid());
}

// =============================================================================
// 有椭球时，植被锚点矩阵等于植被系统设计 §4 的 LLA 变换
// （lod分层实例.md §3、§8，码 PLANT-system-attach）。
// 网格同样读 SM_BlackAlder_Seedling_01_PP。片的个数和球心由无椭球那则验收。这里只核对锚点矩阵。
// =============================================================================
TEST_CASE("an ellipsoid puts the stand-in anchor at the vegetation latitude",
          "[integration][plants][PLANT-system-attach]")
{
    auto options = resourceOptions();
    auto ellipsoid = vsg::EllipsoidModel::create();

    auto scene = vsg::Group::create();

    attachPlantsSystem(*scene, ellipsoid, speciesDirectory(), options);

    auto anchor = matrixTransformChild(*scene);
    REQUIRE(anchor);
    requireMatrix(anchor->matrix, ellipsoid->computeLocalToWorldTransform(standInLla));
}
