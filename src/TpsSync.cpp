#include "TpsSync.hpp"
#include "ModDetection.hpp"

#include <Geode/Geode.hpp>
#include <Geode/loader/Loader.hpp>
#include <Geode/utils/file.hpp>
#include <asp/fs/fs.hpp>
#include <cmath>
#include <cstdlib>
#include <optional>

using namespace geode::prelude;

namespace hitboxtrail::tpssync
{
    namespace
    {
        const std::string kMegaHackToggle = "DISPLAY/PHYSICS_BYPASS/HACK_PHYSICS_BYPASS";
        const std::string kMegaHackSpinner = "DISPLAY/PHYSICS_BYPASS/SPINNER";
        constexpr auto kEclipseToggle = "global.tpsbypass.toggle";
        constexpr auto kEclipseRate = "global.tpsbypass";

        std::optional<int> validRate(double value)
        {
            if (!std::isfinite(value) || value < 1.0 || value > 1000000.0)
                return std::nullopt;
            return static_cast<int>(std::lround(value));
        }

        std::optional<int> megaHackRate()
        {
            auto mod = Loader::get()->getLoadedMod("absolllute.megahack");
            if (!mod)
                return std::nullopt;

            auto runtimeEnabled = megaHackRuntime::isEnabled(kMegaHackToggle);
            if (runtimeEnabled.has_value() && !*runtimeEnabled)
                return std::nullopt;

            auto runtimeValue = megaHackRuntime::getDecimal(kMegaHackSpinner);
            auto runtimeRate = runtimeValue ? validRate(*runtimeValue) : std::nullopt;
            if (runtimeEnabled && runtimeRate)
                return runtimeRate;

            struct Cache
            {
                int ticks = 30;
                std::optional<asp::SystemTime> modified;
                std::optional<bool> enabled;
                std::optional<int> rate;
            };
            static Cache cache;
            if (++cache.ticks >= 30)
            {
                cache.ticks = 0;
                auto path = mod->getSaveDir() / "v9" / "hackpro.json";
                auto metadata = asp::fs::metadata(path);
                if (!metadata)
                {
                    cache.modified.reset();
                    cache.enabled.reset();
                    cache.rate.reset();
                }
                else if (cache.modified != metadata.unwrap().modifiedAt)
                {
                    cache.modified = metadata.unwrap().modifiedAt;
                    cache.enabled.reset();
                    cache.rate.reset();
                    auto json = utils::file::readJson(path);
                    if (json && json.unwrap().isObject())
                    {
                        auto root = json.unwrap();
                        if (root.contains("V_DECIMAL") && root["V_DECIMAL"].isObject() &&
                            root["V_DECIMAL"].contains(kMegaHackSpinner))
                        {
                            auto value = root["V_DECIMAL"][kMegaHackSpinner].asDouble();
                            if (value)
                                cache.rate = validRate(value.unwrap());
                        }
                        if (root.contains("PROFILE") && root.contains("PROFILES"))
                        {
                            auto profile = root["PROFILE"].asString();
                            if (profile && root["PROFILES"].isObject() &&
                                root["PROFILES"].contains(profile.unwrap()))
                            {
                                auto hacks = root["PROFILES"][profile.unwrap()].asArray();
                                if (hacks)
                                {
                                    cache.enabled = false;
                                    for (auto const &hack : hacks.unwrap())
                                    {
                                        auto name = hack.asString();
                                        if (name && name.unwrap() == kMegaHackToggle)
                                        {
                                            cache.enabled = true;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            if (!runtimeEnabled.value_or(cache.enabled.value_or(false)))
                return std::nullopt;
            return runtimeRate ? runtimeRate : cache.rate;
        }

        std::optional<int> qolRate(bool isEditor)
        {
            if (isEditor)
                return std::nullopt;
            auto mod = Loader::get()->getLoadedMod("thesillydoggo.qolmod");
            if (!mod || !qolRuntime::isEnabled(*mod, "tps-bypass"))
                return std::nullopt;
            auto text = mod->getSavedValue<std::string>("tps-bypass/value_value", "240");
            char *end = nullptr;
            auto value = std::strtod(text.c_str(), &end);
            return end != text.c_str() && *end == '\0' ? validRate(value) : std::nullopt;
        }

        std::optional<int> eclipseRate()
        {
            auto mod = Loader::get()->getLoadedMod("eclipse.eclipse-menu");
            if (!mod)
                return std::nullopt;

            auto runtimeEnabled = eclipseRuntime::getBool(kEclipseToggle);
            if (runtimeEnabled.has_value())
            {
                if (!*runtimeEnabled)
                    return std::nullopt;
                if (auto rate = eclipseRuntime::getDouble(kEclipseRate, 240.0))
                    return validRate(*rate);
            }

            struct Cache
            {
                int ticks = 30;
                std::optional<asp::SystemTime> modified;
                bool enabled = false;
                std::optional<int> rate;
            };
            static Cache cache;
            if (++cache.ticks >= 30)
            {
                cache.ticks = 0;
                auto path = mod->getSaveDir() / "config.json";
                auto metadata = asp::fs::metadata(path);
                if (!metadata)
                {
                    cache.modified.reset();
                    cache.enabled = false;
                    cache.rate.reset();
                }
                else if (cache.modified != metadata.unwrap().modifiedAt)
                {
                    cache.modified = metadata.unwrap().modifiedAt;
                    cache.enabled = false;
                    cache.rate.reset();
                    auto json = utils::file::readJson(path);
                    if (json && json.unwrap().isObject())
                    {
                        auto root = json.unwrap();
                        cache.enabled = root.contains(kEclipseToggle) &&
                            root[kEclipseToggle].asBool().unwrapOr(false);
                        if (root.contains(kEclipseRate))
                        {
                            auto value = root[kEclipseRate].asDouble();
                            if (value)
                                cache.rate = validRate(value.unwrap());
                        }
                        else
                            cache.rate = 240;
                    }
                }
            }
            return runtimeEnabled.value_or(cache.enabled) ? cache.rate : std::nullopt;
        }
    }

    int current(bool isEditor)
    {
        if (auto rate = megaHackRate())
            return *rate;
        if (auto rate = qolRate(isEditor))
            return *rate;
        if (auto rate = eclipseRate())
            return *rate;
        return 240;
    }
}
