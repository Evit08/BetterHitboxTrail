#pragma once

#include "TrailTypes.hpp"
#include "TrailFade.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace hitboxtrail::trailsettings
{
    enum class ThickProfile : size_t
    {
        Normal,
        Wave
    };
    inline constexpr std::array kThickProfiles{ThickProfile::Normal, ThickProfile::Wave};
    static_assert(static_cast<size_t>(ThickProfile::Wave) + 1 == kThickProfiles.size());

    constexpr ThickProfile thickProfile(GameMode mode)
    {
        return mode == GameMode::Wave ? ThickProfile::Wave : ThickProfile::Normal;
    }

    constexpr size_t thickIndex(GameMode mode)
    {
        return static_cast<size_t>(thickProfile(mode));
    }

    // Blue hitbox collision detection was exactly at these values.
    constexpr float blueInsetFor(GameMode mode)
    {
        switch (mode)
        {
        case GameMode::Wave:
            return -0.25f;
        case GameMode::Spider:
            return -0.675f;
        default:
            return -0.75f;
        }
    }

    using ThickTable = std::array<std::array<float, 2>, kThickProfiles.size()>; // [profile][isMini]

    struct ThicknessEntry
    {
        char const *label;
        char const *key;
        double fallback;
    };

    inline constexpr std::array<ThicknessEntry, 16> kThicknessEntries{{
        {"Square", "square-hitbox-thickness", 1.0},
        {"Solid", "blue-hitbox-thickness", 1.0},
        {"Circle", "circle-hitbox-thickness", 1.0},
        {"Rotation", "rotation-hitbox-thickness", 1.0},
        {"Mini Square", "mini-square-hitbox-thickness", 0.9},
        {"Mini Solid", "mini-blue-hitbox-thickness", 0.9},
        {"Mini Circle", "mini-circle-hitbox-thickness", 0.9},
        {"Mini Rotation", "rotation-hitbox-mini-thickness", 0.9},
        {"Wave Square", "wave-square-hitbox-thickness", 0.85},
        {"Wave Solid", "wave-blue-hitbox-thickness", 0.85},
        {"Wave Circle", "wave-circle-hitbox-thickness", 0.85},
        {"Wave Rotation", "rotation-hitbox-wave-thickness", 0.85},
        {"Wave Mini Square", "wave-mini-square-hitbox-thickness", 0.8},
        {"Wave Mini Solid", "wave-mini-blue-hitbox-thickness", 0.8},
        {"Wave Mini Circle", "wave-mini-circle-hitbox-thickness", 0.8},
        {"Wave Mini Rotation", "rotation-hitbox-wave-mini-thickness", 0.8},
    }};

    inline constexpr std::array<HitboxLayer, kHitboxLayerCount> kDefaultLayerOrder{
        HitboxLayer::Rotation, HitboxLayer::Circle, HitboxLayer::Main, HitboxLayer::Blue};

    struct CaptureSettings
    {
        bool trailEnabled;
        bool onlyClickRelease;
        bool forceSingle;
        bool alwaysShow;
        bool modDetection;
        bool showOnDeath;
        bool noLimit;
        size_t length;
    };

    struct RenderSettings
    {
        bool squareOn, blueOn, circleOn, rotOn, forceSingle;
        bool colorClicks, colorHeld, fadeWithAge;
        bool blueClicks;
        bool complementaryHighlightColor;
        bool fillOn, lineTrail;
        bool globalLayerOrder, onlyClickRelease;
        bool clickOnTop;
        float opacity, masterThick;
        float fillAlpha;
        cocos2d::ccColor4F mainCol, blueCol, circleCol, rotCol;
        cocos2d::ccColor4F fixedHighlightSquareCol, fixedHighlightBlueCol;
        cocos2d::ccColor4F fixedHighlightCircleCol, fixedHighlightRotationCol;
        cocos2d::ccColor4F fixedHighlightContactCol;
        cocos2d::ccColor4F pressCol, releaseCol, holdCol, lineCol;
        ThickTable mainThick, blueThick, circleThick, rotThick;
        // Bottom to top. Later entries are drawn over earlier ones.
        std::array<HitboxLayer, kHitboxLayerCount> layerOrder = kDefaultLayerOrder;
        double fadeDuration = trailfade::kDefaultDuration;
    };

    class TrailSettings
    {
    public:
        CaptureSettings const &cachedCaptureSettings();
        RenderSettings const &cachedRenderSettings();
        void invalidate();

    private:
        std::optional<CaptureSettings> m_capCache;
        std::optional<RenderSettings> m_renderCache;
    };

    inline constexpr cocos2d::enumKeyCodes kDefaultOpenMenuKey = cocos2d::KEY_H;
#ifndef GEODE_IS_MOBILE
    inline constexpr char kOpenSettingsViaKey[] = "open-settings-via";
    inline constexpr char kDefaultOpenSettingsVia[] = "Both";
#endif

    cocos2d::enumKeyCodes loadOpenMenuKey();
    void saveOpenMenuKey(cocos2d::enumKeyCodes key);

    // Layer draw order, bottom to top. Stored with the other in-game popup options.
    std::array<HitboxLayer, kHitboxLayerCount> loadLayerOrder();
    void saveLayerOrder(std::array<HitboxLayer, kHitboxLayerCount> const &order);
    char const *enabledKeyOf(HitboxLayer layer);
    char const *colorKeyOf(HitboxLayer layer);
    char const *layerLabel(HitboxLayer layer);

    cocos2d::ccColor3B loadColor(char const *key);
    void saveColor(char const *key, cocos2d::ccColor3B color);
    // Resets every setting saved by the in-game menus.
    void resetAll();

    template <typename T>
    struct SettingDefault
    {
        char const *key;
        T value;
    };

    using BoolDefault = SettingDefault<bool>;
    using DoubleDefault = SettingDefault<double>;
    using IntDefault = SettingDefault<int64_t>;
    using StringDefault = SettingDefault<std::string_view>;

    inline constexpr char kComplementaryHighlightColorKey[] = "complementary-highlight-color";

    inline constexpr std::array kBoolDefaults{
        BoolDefault{"hitbox-trail-enabled", true},
        BoolDefault{"hitbox-trail-on-death", true},
        BoolDefault{"always-show-hitbox-trail", false},
        BoolDefault{"mod-detection", true},
        BoolDefault{"only-player-enabled", false},
        BoolDefault{"only-click-enabled", false},
        BoolDefault{"square-hitbox-enabled", true},
        BoolDefault{"blue-hitbox-enabled", true},
        BoolDefault{"circle-hitbox-enabled", true},
        BoolDefault{"rotation-hitbox-enabled", true},
        BoolDefault{"global-layer-order", false},
        BoolDefault{"trail-no-limit", false},
        BoolDefault{"color-clicks", true},
        BoolDefault{"click-release-on-top", true},
        BoolDefault{"color-when-held", true},
        BoolDefault{"fade-with-age", false},
        BoolDefault{"fill-hitbox", false},
        BoolDefault{"line-trail", false},
        BoolDefault{"blue-hitbox-color-clicks", false},
        BoolDefault{kComplementaryHighlightColorKey, false},
        BoolDefault{"highlight-collisions", true},
        BoolDefault{"highlight-contacts", false},
    };

    inline constexpr std::array kDoubleDefaults{
        DoubleDefault{"opacity", 1.0},
        DoubleDefault{"thickness", 1.0},
        DoubleDefault{"fill-opacity", 0.25},
        DoubleDefault{"fade-duration", trailfade::kDefaultDuration},
    };

    inline constexpr std::array kIntDefaults{
        IntDefault{"trail-length", 240},
    };

    inline constexpr std::array kStringDefaults{
        StringDefault{"menu-font", "Ubuntu Mono"},
    };

    bool loadBool(char const *key);
    double loadDouble(char const *key);
    int64_t loadInt(char const *key);
    std::string loadString(char const *key);
}
