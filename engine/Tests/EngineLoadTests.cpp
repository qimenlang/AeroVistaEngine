#include <catch2/catch_test_macros.hpp>

#include "Testutil.h"
#include "engine.h"

#include <vsg/maths/box.h>
#include <vsg/utils/ComputeBounds.h>

namespace
{
    vsg::dbox tightBounds(const vsg::Node& node)
    {
        vsg::ComputeBounds bounds;
        bounds.useNodeBounds = false;
        node.accept(bounds);
        return bounds.bounds;
    }

    void requireZUpBox(const vsg::dbox& box)
    {
        REQUIRE(box.valid());
        const double extentX = box.max.x - box.min.x;
        const double extentY = box.max.y - box.min.y;
        const double extentZ = box.max.z - box.min.z;
        REQUIRE(extentZ > extentX);
        REQUIRE(extentZ > extentY);
        REQUIRE(box.max.z > box.min.z);
    }
} // namespace

// =============================================================================
// Engine 以单位姿态加载本地 glTF 实体后，世界紧包围盒的高度落在 Z 轴
// （位姿配置设计.md §7，码 POSE-local-gltf-z-up）。
// 走完整 Engine::init。模型用 Field_01 LOD1，因为它在文件里是 Y-up、高度明显大于冠幅。
// 不验收顶点坐标。ComputeBounds 默认用 CullNode 的球，球盒子三轴等长，所以这里关掉节点球。
// =============================================================================
TEST_CASE("engine loads a local glTF entity as Z-up", "[integration][pose][load][POSE-local-gltf-z-up]")
{
    Engine engine;
    engine.extent = {640, 480};
    engine.showWindow = false;
    EntitiesConfig cfg(
        R"([{ "id": 1, "model": "models/plants/SM_BlackAlder_Field_01_PP/SM_BlackAlder_Field_01_PP_LOD1.gltf", )"
        R"("pose": { "local": { "position": [-5.0, 0.0, 0.0], "eulerYprDeg": [0.0, 0.0, 0.0] } } }])");
    REQUIRE(engine.loadConfig(cfg.cfgFile->path()));
    REQUIRE(engine.init());

    const Entity* entity = engine.findEntity(1);
    REQUIRE(entity);
    REQUIRE(entity->transform());

    requireZUpBox(tightBounds(*entity->transform()));
}
