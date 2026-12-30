#pragma once

// 实例清单类型和解析在 AeroVistaConfig。这里只把引擎用到的名字引进 aerovista。
#include <aerovista/config/PlantInstanceConfig.h>

namespace aerovista
{
    using aerovista::config::loadPlantInstances;
    using aerovista::config::loadPlantInstancesFile;
    using aerovista::config::PlantDrawKind;
    using aerovista::config::PlantInstanceConfig;
} // namespace aerovista
