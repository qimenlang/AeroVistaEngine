#include "function/plants/PlantConfig.h"

#include <vsg/core/Objects.h>
#include <vsg/core/Value.h>
#include <vsg/io/Logger.h>
#include <vsg/io/Options.h>
#include <vsg/io/json.h>

#include <cmath>
#include <limits>
#include <optional>
#include <string>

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

    enum class LodRead
    {
        KEEP,
        SKIP,
        DROP
    };

    bool readLodKind(const vsg::Object& level, aerovista::PlantLodKind& kind)
    {
        std::string lodType;
        if (!level.getValue("lodType", lodType))
        {
            kind = aerovista::PlantLodKind::MESH;
            return true;
        }
        if (lodType == "mesh")
        {
            kind = aerovista::PlantLodKind::MESH;
            return true;
        }
        if (lodType == "impostor")
        {
            kind = aerovista::PlantLodKind::IMPOSTOR;
            return true;
        }
        return false;
    }

    bool readImpostor(const vsg::Object& level, aerovista::PlantImpostorConfig& impostor)
    {
        auto object = level.getRefObject<vsg::Object>("impostor");
        if (!object)
            return false;
        auto textures = object->getRefObject<vsg::Object>("textures");
        if (!textures)
            return false;
        if (!textures->getValue("baseColor", impostor.baseColor) || impostor.baseColor.empty())
            return false;
        if (!textures->getValue("normal", impostor.normal) || impostor.normal.empty())
            return false;
        if (!wholeNumber(*object, "framesXY", impostor.framesXY) || impostor.framesXY < 2)
            return false;
        if (!object->getValue("cardSize", impostor.cardSize) || !std::isfinite(impostor.cardSize) ||
            impostor.cardSize <= 0.0)
            return false;
        return true;
    }

    LodRead readLodLevel(const vsg::Object& level, aerovista::PlantLodLevel& lod)
    {
        if (!level.getValue("screenFraction", lod.screenFraction))
            return LodRead::DROP;
        if (!readLodKind(level, lod.lodType))
            return LodRead::DROP;
        if (lod.lodType == aerovista::PlantLodKind::MESH)
        {
            if (!level.getValue("file", lod.file) || lod.file.empty())
                return LodRead::DROP;
            return LodRead::KEEP;
        }
        // impostor 档忽略 file。对象不完整时只跳过这一档。
        if (!readImpostor(level, lod.impostor))
            return LodRead::SKIP;
        return LodRead::KEEP;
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
            aerovista::PlantLodLevel lod;
            const LodRead read = readLodLevel(*level, lod);
            if (read == LodRead::DROP)
            {
                warn("skip plant species");
                return std::nullopt;
            }
            if (read == LodRead::SKIP)
            {
                warn("skip impostor lod");
                continue;
            }
            species.lodConfig.push_back(std::move(lod));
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
