#include <catch2/catch_test_macros.hpp>

#include "Testutil.h"
#include "engine.h"

#include <vsg/nodes/InstanceNode.h>
#include <vsg/nodes/Node.h>

#include <algorithm>
#include <string>

namespace
{
    const char* kMinimalWindow =
        R"("viewDefinition": { "vfov": 30.0, "near": 1.0, "far": 1000.0, "window": { "posX": 0, "posY": 0, "width": 640, "height": 480 } })";

    std::string jsonPath(std::string path)
    {
        std::replace(path.begin(), path.end(), '\\', '/');
        return path;
    }

    class InstanceFinder : public vsg::Visitor
    {
    public:
        explicit InstanceFinder(vsg::vec3 inPosition) :
            position(inPosition)
        {
        }

        void apply(vsg::Node& node) override
        {
            node.traverse(*this);
        }

        void apply(vsg::InstanceNode& instance) override
        {
            found = true;
            auto translations = instance.getTranslations();
            if (translations)
            {
                for (const auto& value : *translations)
                {
                    if (value == position)
                        holdsWantedPosition = true;
                }
            }
            instance.traverse(*this);
        }

        vsg::vec3 position;
        bool found = false;
        bool holdsWantedPosition = false;
    };

    InstanceFinder findInstances(const vsg::Node& scene, const vsg::vec3& position)
    {
        InstanceFinder finder(position);
        const_cast<vsg::Node&>(scene).accept(finder);
        return finder;
    }
} // namespace

// =============================================================================
// 场景不写 plants 时，启动后场景里没有植被实例
// （场景配置管理设计.md §4、§9，码 CFG-scene-hang-omit-plants）。
// 空场景即可观察。不拿场景里有没有 LOD 当判据，其它模型以后也可以用 LOD。
// 不读 resources 里的场景文件，也不验收画面。
// =============================================================================
SCENARIO("a scene without plants hangs no plant instances",
         "[acceptance][bdd][config][plants][CFG-scene-hang-omit-plants]")
{
    GIVEN("a channel file that omits plants")
    {
        Engine engine;
        engine.showWindow = false;
        const TempConfigFile file(std::string("{") + kMinimalWindow + "}");
        REQUIRE(engine.loadConfig(file.path()));

        WHEN("the engine initializes from that scene")
        {
            REQUIRE(engine.init());

            THEN("the scene has no plant instances")
            {
                REQUIRE(engine.mainScene());
                REQUIRE_FALSE(findInstances(*engine.mainScene(), vsg::vec3{0.0f, 0.0f, 0.0f}).found);
            }
        }
    }
}

// =============================================================================
// 场景写出 plants 和一条实例后，启动按该实例的位置挂上植被
// （场景配置管理设计.md §4、§9，码 CFG-scene-hang-plants）。
// 物种库和实例清单写在临时文件里。位置故意不放在原点，避免和现在写死的原点树混在一起。
// 网格仍从 resources 的 Field_01 读入。不验收 LOD 档数和画面。
// =============================================================================
SCENARIO("a scene with plants hangs the configured plant instance",
         "[acceptance][bdd][config][plants][CFG-scene-hang-plants]")
{
    GIVEN("a channel file that points at a one-tree species library and instance list")
    {
        Engine engine;
        engine.showWindow = false;
        const TempConfigFile species(R"({
            "plants": [
                {
                    "type": 0,
                    "speciesDirectory": "models/plants/SM_BlackAlder_Field_01_PP",
                    "lodConfig": [
                        { "screenFraction": 0.5, "file": "SM_BlackAlder_Field_01_PP_LOD1.gltf" },
                        { "screenFraction": 0.0, "file": "SM_BlackAlder_Field_01_PP_LOD2.gltf" }
                    ]
                }
            ]
        })");
        const TempConfigFile instances(R"({
            "instances": [
                { "type": 0, "pose": { "local": { "position": [12.0, 3.0, 0.0] } } }
            ]
        })");
        const TempConfigFile scene(std::string("{ \"plants\": { \"speciesFilePath\": \"") + jsonPath(species.path()) +
                                   "\", \"instancesFilePath\": \"" + jsonPath(instances.path()) + "\" }, " +
                                   kMinimalWindow + "}");
        REQUIRE(engine.loadConfig(scene.path()));

        WHEN("the engine initializes from that scene")
        {
            REQUIRE(engine.init());

            THEN("the scene holds a plant instance at the configured position")
            {
                REQUIRE(engine.mainScene());
                REQUIRE(findInstances(*engine.mainScene(), vsg::vec3{12.0f, 3.0f, 0.0f}).holdsWantedPosition);
            }
        }
    }
}
