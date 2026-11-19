#pragma once

#include <string>
#include <vector>

namespace aerovista
{

    struct PlantLodLevel
    {
        std::string file;
        double screenFraction = 0.0;
    };

    struct PlantSpeciesConfig
    {
        int type = 0;
        std::string speciesDirectory;
        std::vector<PlantLodLevel> lodConfig;
    };

    /// 从 plantsConfig.json 的文本读出物种。占比不合法的物种不出现。文本无法解析时结果为空。
    std::vector<PlantSpeciesConfig> loadPlantSpecies(const std::string& jsonText);

} // namespace aerovista
