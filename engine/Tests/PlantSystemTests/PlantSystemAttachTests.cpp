#include <catch2/catch_test_macros.hpp>

#include "function/plants/PlantConfig.h"
#include "function/plants/PlantGroup.h"
#include "function/plants/PlantInstanceConfig.h"
#include "function/plants/PlantSystemAttach.h"

#include <vsg/app/EllipsoidModel.h>
#include <vsg/io/Options.h>
#include <vsg/io/read.h>
#include <vsg/nodes/InstanceNode.h>
#include <vsg/nodes/LOD.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/utils/ComputeBounds.h>
#include <vsgXchange/all.h>

#include <cmath>
#include <vector>

#ifndef RESOURCE_DIR
#    define RESOURCE_DIR "."
#endif

namespace
{

    const vsg::dvec3 standInLla{39.9087, 116.3975, 0.0};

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

    void requireTiles(const vsg::MatrixTransform& anchor, std::size_t levelCount)
    {
        REQUIRE(anchor.children.size() == 4);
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
        }
    }

    // 用例自己列出真实 glTF。不读 plantsConfig.json，也不按文件名扫描目录。
    aerovista::PlantSpeciesConfig seedlingSpecies(int type)
    {
        aerovista::PlantSpeciesConfig species;
        species.type = type;
        species.speciesDirectory = "models/plants/SM_BlackAlder_Seedling_01_PP";
        species.lodConfig.push_back({"lod1/SM_BlackAlder_Seedling_01_PP.gltf", 0.4});
        species.lodConfig.push_back({"lod2/SM_BlackAlder_Seedling_01_PP.gltf", 0.2});
        species.lodConfig.push_back({"lod3/SM_BlackAlder_Seedling_01_PP.gltf", 0.0});
        return species;
    }

    aerovista::PlantSpeciesConfig fieldSpecies(int type)
    {
        aerovista::PlantSpeciesConfig species;
        species.type = type;
        species.speciesDirectory = "models/plants/SM_BlackAlder_Field_01_PP";
        species.lodConfig.push_back({"lod1/SM_BlackAlder_Field_01_PP.gltf", 0.5});
        species.lodConfig.push_back({"lod2/SM_BlackAlder_Field_01_PP.gltf", 0.4});
        species.lodConfig.push_back({"lod3/SM_BlackAlder_Field_01_PP.gltf", 0.3});
        species.lodConfig.push_back({"lod4/SM_BlackAlder_Field_01_PP.gltf", 0.2});
        species.lodConfig.push_back({"lod5/SM_BlackAlder_Field_01_PP.gltf", 0.1});
        species.lodConfig.push_back({"lod6/SM_BlackAlder_Field_01_PP.gltf", 0.0});
        return species;
    }

    std::vector<aerovista::PlantInstanceConfig> standInInstances()
    {
        std::vector<aerovista::PlantInstanceConfig> instances;
        for (const auto& plant : aerovista::fakeTreePose(10, 10.0f))
        {
            aerovista::PlantInstanceConfig instance;
            instance.type = plant.type;
            instance.position = {plant.transform.position.x, plant.transform.position.y, plant.transform.position.z};
            instances.push_back(instance);
        }
        return instances;
    }

} // namespace

// =============================================================================
// fakeTreePose 的 100 棵在无椭球时挂成四个片级 LOD，锚点是单位矩阵
// （lod分层实例.md §3、§8，码 PLANT-system-attach）。
// 物种列表写在用例里，type 0 指向 resources 里的幼苗三档。子节点数等于这份列表的档数。
// 先读第一档，确认模型本身能读入。不验收占比公式，不验收包围球，也不验收四个 LOD 的顺序。锚点不进 ComputeBounds。
// =============================================================================
TEST_CASE("one hundred trees hang as four tile lods on an identity anchor", "[integration][plants][PLANT-system-attach]")
{
    auto options = resourceOptions();
    const auto species = seedlingSpecies(0);
    REQUIRE(vsg::read(vsg::Path(RESOURCE_DIR) / species.speciesDirectory / species.lodConfig.front().file, options));

    auto scene = vsg::Group::create();

    attachPlantsSystem(*scene, {}, {species}, standInInstances(), options);

    auto anchor = matrixTransformChild(*scene);
    REQUIRE(anchor);
    requireMatrix(anchor->matrix, {});
    requireTiles(*anchor, species.lodConfig.size());

    vsg::ComputeBounds bounds;
    anchor->accept(bounds);
    REQUIRE_FALSE(bounds.bounds.valid());
}

// =============================================================================
// 有椭球时，植被锚点矩阵等于植被系统设计 §4 的 LLA 变换
// （lod分层实例.md §3、§8，码 PLANT-system-attach）。
// 物种列表同样是 type 0 的幼苗三档。片的个数由无椭球那则验收。这里只核对锚点矩阵。
// =============================================================================
TEST_CASE("an ellipsoid puts the stand-in anchor at the vegetation latitude",
          "[integration][plants][PLANT-system-attach]")
{
    auto options = resourceOptions();
    auto ellipsoid = vsg::EllipsoidModel::create();

    auto scene = vsg::Group::create();

    attachPlantsSystem(*scene, ellipsoid, {seedlingSpecies(0)}, standInInstances(), options);

    auto anchor = matrixTransformChild(*scene);
    REQUIRE(anchor);
    requireMatrix(anchor->matrix, ellipsoid->computeLocalToWorldTransform(standInLla));
}

// =============================================================================
// 配置里有、位姿里没有的 type 不挂进场景
// （lod分层实例.md §3、§8，码 PLANT-system-attach）。
// fakeTreePose 全是 type 0。这里只传入 type 1 的幼苗，场景保持为空。
// =============================================================================
TEST_CASE("a configured species with no poses is not hung", "[integration][plants][PLANT-system-attach]")
{
    auto scene = vsg::Group::create();

    attachPlantsSystem(*scene, {}, {seedlingSpecies(1)}, standInInstances(), resourceOptions());

    REQUIRE(scene->children.empty());
}

// =============================================================================
// 同一个 type 出现两次时，只挂先出现的那条
// （lod分层实例.md §3、§8，码 PLANT-system-attach）。
// 先是幼苗三档，后是成树六档，都是 type 0。四个 LOD 的子节点数等于幼苗档数，不成树的六档。
// =============================================================================
TEST_CASE("a repeated species type hangs the first entry", "[integration][plants][PLANT-system-attach]")
{
    const auto first = seedlingSpecies(0);
    auto scene = vsg::Group::create();

    attachPlantsSystem(*scene, {}, {first, fieldSpecies(0)}, standInInstances(), resourceOptions());

    auto anchor = matrixTransformChild(*scene);
    REQUIRE(anchor);
    requireTiles(*anchor, first.lodConfig.size());
}
