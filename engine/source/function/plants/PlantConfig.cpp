#include "function/plants/PlantConfig.h"

#include <vsg/core/Objects.h>
#include <vsg/core/Value.h>
#include <vsg/io/Logger.h>
#include <vsg/io/Options.h>
#include <vsg/io/json.h>

#include <cmath>
#include <limits>
#include <optional>

namespace
{

    void warn(const char* reason)
    {
        vsg::log(vsg::Logger::LOGGER_WARN, "loadPlantSpecies: ", reason);
    }

    // 空列表没有最后一项。最粗档必须是 0，前面每一项大于后一项。
    const char* fractionError(const std::vector<aerovista::PlantLodLevel>& levels)
    {
        if (levels.empty())
            return "no lod levels";
        if (levels.back().screenFraction != 0.0)
            return "the last screen fraction is not 0";

        for (std::size_t index = 0; index + 1 < levels.size(); ++index)
        {
            const double value = levels[index].screenFraction;
            if (!std::isfinite(value))
                return "a screen fraction is not finite";
            if (value <= 0.0)
                return "a screen fraction is not greater than 0";
            if (value <= levels[index + 1].screenFraction)
                return "screen fractions are not strictly decreasing";
        }
        return nullptr;
    }

    // vsg::json 把所有数字读成 double。物种号必须是有限的整数。
    bool wholeNumber(const vsg::Object& object, const std::string& key, int& result)
    {
        double value = 0.0;
        if (!object.getValue(key, value) || !std::isfinite(value))
            return false;
        if (value < static_cast<double>(std::numeric_limits<int>::min()) ||
            value > static_cast<double>(std::numeric_limits<int>::max()))
            return false;
        const auto whole = static_cast<int>(std::trunc(value));
        if (static_cast<double>(whole) != value)
            return false;
        result = whole;
        return true;
    }

    std::optional<aerovista::PlantLodLevel> readLodLevel(const vsg::Object& level)
    {
        aerovista::PlantLodLevel lod;
        if (!level.getValue("file", lod.file))
            return std::nullopt;
        if (!level.getValue("screenFraction", lod.screenFraction))
            return std::nullopt;
        return lod;
    }

    std::optional<aerovista::PlantSpeciesConfig> readSpecies(const vsg::Object& item)
    {
        auto levels = item.getRefObject<vsg::Objects>("lodConfig");
        aerovista::PlantSpeciesConfig species;
        if (!wholeNumber(item, "type", species.type) || !item.getValue("speciesDirectory", species.speciesDirectory) ||
            !levels)
        {
            warn("skip plant species");
            return std::nullopt;
        }

        for (const auto& level : levels->children)
        {
            auto lod = readLodLevel(*level);
            if (!lod)
            {
                warn("skip plant species");
                return std::nullopt;
            }
            species.lodConfig.push_back(std::move(*lod));
        }

        if (const char* reason = fractionError(species.lodConfig))
        {
            warn(reason);
            return std::nullopt;
        }
        return species;
    }

    vsg::ref_ptr<vsg::Object> readPlantConfig(const std::string& jsonText)
    {
        auto options = vsg::Options::create();
        options->extensionHint = ".json";
        const auto* bytes = reinterpret_cast<const uint8_t*>(jsonText.data());
        return vsg::json::create()->read(bytes, jsonText.size(), options);
    }

} // namespace

std::vector<aerovista::PlantSpeciesConfig> aerovista::loadPlantSpecies(const std::string& jsonText)
{
    auto document = readPlantConfig(jsonText);
    auto plants = document ? document->getRefObject<vsg::Objects>("plants") : vsg::ref_ptr<vsg::Objects>{};
    if (!plants)
    {
        warn("unreadable plant config");
        return {};
    }

    std::vector<PlantSpeciesConfig> species;
    for (const auto& item : plants->children)
    {
        if (auto one = readSpecies(*item))
            species.push_back(std::move(*one));
    }
    return species;
}
