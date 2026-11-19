#include <catch2/catch_test_macros.hpp>

#include "function/plants/PlantConfig.h"

namespace
{

    const char* twoSpecies = R"({
        "plants": [
            {
                "type": 0,
                "speciesDirectory": "models/plants/Oak",
                "lodConfig": [
                    { "screenFraction": 0.5, "file": "Oak_LOD1.gltf" },
                    { "screenFraction": 0.0, "file": "Oak_LOD2.gltf" }
                ]
            },
            {
                "type": 1,
                "speciesDirectory": "models/plants/Birch",
                "lodConfig": [
                    { "screenFraction": 0.0, "file": "Birch_LOD1.gltf" }
                ]
            }
        ]
    })";

} // namespace

// =============================================================================
// plantsConfig.json 按数组顺序读出每个物种的目录、档和占比
// （lod分层实例.md §2、§8，码 PLANT-lod-config）。
// 文本写在用例里，不读 resources 里的 plantsConfig.json，也不读 glTF。
// file 保持相对 speciesDirectory 的原文，不在这里拼成绝对路径。
// =============================================================================
TEST_CASE("plant species keep their lod files and screen fractions", "[unit][plants][PLANT-lod-config]")
{
    auto species = aerovista::loadPlantSpecies(twoSpecies);

    REQUIRE(species.size() == 2);
    REQUIRE(species[0].type == 0);
    REQUIRE(species[0].speciesDirectory == "models/plants/Oak");
    REQUIRE(species[0].lodConfig.size() == 2);
    REQUIRE(species[0].lodConfig[0].file == "Oak_LOD1.gltf");
    REQUIRE(species[0].lodConfig[0].screenFraction == 0.5);
    REQUIRE(species[0].lodConfig[1].file == "Oak_LOD2.gltf");
    REQUIRE(species[0].lodConfig[1].screenFraction == 0.0);
    REQUIRE(species[1].type == 1);
    REQUIRE(species[1].speciesDirectory == "models/plants/Birch");
    REQUIRE(species[1].lodConfig.size() == 1);
    REQUIRE(species[1].lodConfig[0].file == "Birch_LOD1.gltf");
    REQUIRE(species[1].lodConfig[0].screenFraction == 0.0);
}

// =============================================================================
// 占比不是严格递减时，该物种不出现，其它物种仍留下
// （lod分层实例.md §2、§5、§8，码 PLANT-lod-config）。
// 最后一项不是 0 同样不合法。这里用后一项大于前一项覆盖这条规则。
// =============================================================================
TEST_CASE("a species with illegal screen fractions is left out", "[unit][plants][PLANT-lod-config]")
{
    const char* json = R"({
        "plants": [
            {
                "type": 0,
                "speciesDirectory": "models/plants/Oak",
                "lodConfig": [
                    { "screenFraction": 0.5, "file": "Oak_LOD1.gltf" },
                    { "screenFraction": 0.0, "file": "Oak_LOD2.gltf" }
                ]
            },
            {
                "type": 1,
                "speciesDirectory": "models/plants/Birch",
                "lodConfig": [
                    { "screenFraction": 0.2, "file": "Birch_LOD1.gltf" },
                    { "screenFraction": 0.4, "file": "Birch_LOD2.gltf" }
                ]
            }
        ]
    })";

    auto species = aerovista::loadPlantSpecies(json);

    REQUIRE(species.size() == 1);
    REQUIRE(species[0].type == 0);
}

// =============================================================================
// 文本无法解析时，没有任何物种
// （lod分层实例.md §2、§8，码 PLANT-lod-config）。
// =============================================================================
TEST_CASE("unreadable plant config yields no species", "[unit][plants][PLANT-lod-config]")
{
    auto species = aerovista::loadPlantSpecies("{");

    REQUIRE(species.empty());
}
