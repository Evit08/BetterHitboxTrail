#include <Geode/Geode.hpp>

#ifndef GEODE_IS_MOBILE
#include "ui/SettingsMenu.hpp"

using namespace geode::prelude;

$on_mod(Loaded)
{
    hitboxtrail::registerSettingsMenu();
}
#endif
