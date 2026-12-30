#pragma once

#include <string>
#include <vector>

namespace aerovista
{

    enum class PlantLodKind
    {
        MESH,
        IMPOSTOR
    };

    struct PlantImpostorConfig
    {
        std::string baseColor;
        std::string normal;
        int framesXY = 0;
        double cardSize = 0.0;
    };

    struct PlantLodLevel
    {
        std::string file;
        double screenFraction = 0.0;
        PlantLodKind lodType = PlantLodKind::MESH;
        PlantImpostorConfig impostor;
    };

    struct PlantSpeciesConfig
    {
        int type = 0;
        std::string speciesDirectory;
        std::vector<PlantLodLevel> lodConfig;
    };

    /// 从 plantsConfig.json 的文本读出物种。占比不合法、mesh 缺 file、或 lodType 非法的物种不出现。
    /// impostor 对象不完整时跳过该档，再重校占比。文本无法解析时结果为空。
    std::vector<PlantSpeciesConfig> loadPlantSpecies(const std::string& jsonText);

} // namespace aerovista
