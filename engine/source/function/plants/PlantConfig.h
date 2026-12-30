#pragma once

// 物种库类型和解析在 AeroVistaConfig。这里只把引擎用到的名字引进 aerovista。
#include <aerovista/config/PlantSpeciesConfig.h>

namespace aerovista
{
    using aerovista::config::loadPlantSpecies;
    using aerovista::config::loadPlantSpeciesFile;
    using aerovista::config::PlantImpostorConfig;
    using aerovista::config::PlantLodKind;
    using aerovista::config::PlantLodLevel;
    using aerovista::config::PlantSpeciesConfig;
} // namespace aerovista
