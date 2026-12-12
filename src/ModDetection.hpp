#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace geode
{
    class Mod;
}

namespace hitboxtrail::qolRuntime
{
    bool isEnabled(geode::Mod &mod, std::string const &id);
}

namespace hitboxtrail::megaHackRuntime
{
    std::optional<bool> isEnabled(std::string const &key);
    std::optional<double> getDecimal(std::string const &key);
}

namespace hitboxtrail::eclipseRuntime
{
    std::optional<bool> getBool(std::string_view key);
    std::optional<double> getDouble(std::string_view key, double defaultValue);
}

namespace hitboxtrail::ModDetection
{
    bool enabled();
    void refresh();
    bool changed();
}
