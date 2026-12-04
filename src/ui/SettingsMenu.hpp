#pragma once

#include <Geode/Geode.hpp>
#ifndef GEODE_IS_MOBILE
#include <functional>
#endif

namespace hitboxtrail
{
#ifndef GEODE_IS_MOBILE
    void registerSettingsMenu();
#endif
    void applySettings();
    void showTrailSettings();
#ifndef GEODE_IS_MOBILE
    void beginOpenKeyCapture(std::function<void(cocos2d::enumKeyCodes)> done);
    void cancelOpenKeyCapture();
#endif
}
