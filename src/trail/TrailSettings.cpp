#include "TrailSettings.hpp"

#include <algorithm>
#include <limits>
#include <string_view>

using namespace geode::prelude;

namespace hitboxtrail::trailsettings
{
    namespace
    {
        struct SharedOpts
        {
            bool onlyClickRelease;
            bool forceSingle;
        };

        SharedOpts loadShared()
        {
            auto onlyClickRelease = loadBool("only-click-enabled");
            auto onlyPlayer = loadBool("only-player-enabled");
            return {onlyClickRelease, onlyPlayer};
        }

        cocos2d::ccColor4F toColor4F(cocos2d::ccColor3B color)
        {
            return {color.r / 255.f, color.g / 255.f, color.b / 255.f, 1.f};
        }

        enum class ThickKind
        {
            Main,
            Circle,
            Rotation,
            Blue
        };

        ThicknessEntry const &thickEntry(ThickKind kind, ThickProfile profile, bool isMini)
        {
            static constexpr size_t kKindSlot[] = {0, 2, 3, 1};
            auto slot = (profile == ThickProfile::Wave ? 8 : 0) + (isMini ? 4 : 0) + kKindSlot[static_cast<size_t>(kind)];
            return kThicknessEntries[slot];
        }

        float loadThick(ThickKind kind, ThickProfile profile, bool isMini)
        {
            auto const &entry = thickEntry(kind, profile, isMini);
            auto value = Mod::get()->getSavedValue<double>(entry.key, entry.fallback);
            return std::clamp(static_cast<float>(value), 0.01f, 10.f);
        }

        CaptureSettings makeCapture()
        {
            auto shared = loadShared();
            CaptureSettings s{};
            s.trailEnabled = loadBool("hitbox-trail-enabled");
            s.onlyClickRelease = shared.onlyClickRelease;
            s.forceSingle = shared.forceSingle;
            s.alwaysShow = loadBool("always-show-hitbox-trail");
            s.modDetection = loadBool("mod-detection");
            s.showOnDeath = loadBool("hitbox-trail-on-death");
            s.noLimit = loadBool("trail-no-limit");
            s.length = s.noLimit
                           ? std::numeric_limits<size_t>::max()
                           : static_cast<size_t>(loadInt("trail-length"));
            return s;
        }

        RenderSettings makeRender()
        {
            auto shared = loadShared();
            RenderSettings s{
                .squareOn = loadBool("square-hitbox-enabled"),
                .blueOn = loadBool("blue-hitbox-enabled"),
                .circleOn = loadBool("circle-hitbox-enabled"),
                .rotOn = loadBool("rotation-hitbox-enabled"),
                .forceSingle = shared.forceSingle,
                .colorClicks = loadBool("color-clicks"),
                .colorHeld = loadBool("color-when-held"),
                .fadeWithAge = loadBool("fade-with-age"),
                .blueClicks = loadBool("blue-hitbox-color-clicks"),
                .complementaryHighlightColor = loadBool(kComplementaryHighlightColorKey),
                .fillOn = loadBool("fill-hitbox"),
                .lineTrail = loadBool("line-trail"),
                .globalLayerOrder = loadBool("global-layer-order"),
                .onlyClickRelease = shared.onlyClickRelease,
                .clickOnTop = loadBool("click-release-on-top"),
                .opacity = std::clamp(static_cast<float>(loadDouble("opacity")), 0.f, 1.f),
                .masterThick = std::clamp(static_cast<float>(loadDouble("thickness")), 0.01f, 2.f),
                .fillAlpha = static_cast<float>(loadDouble("fill-opacity")),
                .mainCol = toColor4F(loadColor("square-hitbox-color")),
                .blueCol = toColor4F(loadColor("blue-hitbox-color")),
                .circleCol = toColor4F(loadColor("circle-hitbox-color")),
                .rotCol = toColor4F(loadColor("rotation-hitbox-color")),
                .fixedHighlightSquareCol = toColor4F(loadColor("fixed-highlight-square-color")),
                .fixedHighlightBlueCol = toColor4F(loadColor("fixed-highlight-blue-color")),
                .fixedHighlightCircleCol = toColor4F(loadColor("fixed-highlight-circle-color")),
                .fixedHighlightRotationCol = toColor4F(loadColor("fixed-highlight-rotation-color")),
                .fixedHighlightContactCol = toColor4F(loadColor("fixed-highlight-contact-color")),
                .pressCol = toColor4F(loadColor("click-color")),
                .releaseCol = toColor4F(loadColor("release-color")),
                .holdCol = toColor4F(loadColor("hold-color")),
                .lineCol = toColor4F(loadColor("line-trail-color")),
            };
            for (auto profile : kThickProfiles)
                for (size_t mini = 0; mini < 2; ++mini)
                {
                    auto index = static_cast<size_t>(profile);
                    auto isMini = mini != 0;
                    s.mainThick[index][mini] = loadThick(ThickKind::Main, profile, isMini);
                    s.blueThick[index][mini] = loadThick(ThickKind::Blue, profile, isMini);
                    s.circleThick[index][mini] = loadThick(ThickKind::Circle, profile, isMini);
                    s.rotThick[index][mini] = loadThick(ThickKind::Rotation, profile, isMini);
                }
            s.layerOrder = loadLayerOrder();
            s.fadeDuration = trailfade::durationSeconds(loadDouble("fade-duration"));
            return s;
        }
    }

    namespace
    {
        constexpr char const *kLayerOrderKey = "layer-order";

        char const *layerKey(HitboxLayer layer)
        {
            switch (layer)
            {
            case HitboxLayer::Rotation:
                return "rotation";
            case HitboxLayer::Circle:
                return "circle";
            case HitboxLayer::Main:
                return "main";
            case HitboxLayer::Blue:
                return "blue";
            }
            return "main";
        }

        std::string layerOrderText(std::array<HitboxLayer, kHitboxLayerCount> const &order)
        {
            std::string text;
            for (size_t i = 0; i < order.size(); ++i)
            {
                if (i > 0)
                    text += ',';
                text += layerKey(order[i]);
            }
            return text;
        }
    }

    char const *enabledKeyOf(HitboxLayer layer)
    {
        switch (layer)
        {
        case HitboxLayer::Main: return "square-hitbox-enabled";
        case HitboxLayer::Blue: return "blue-hitbox-enabled";
        case HitboxLayer::Circle: return "circle-hitbox-enabled";
        case HitboxLayer::Rotation: return "rotation-hitbox-enabled";
        }
        return "";
    }

    char const *colorKeyOf(HitboxLayer layer)
    {
        switch (layer)
        {
        case HitboxLayer::Main: return "square-hitbox-color";
        case HitboxLayer::Blue: return "blue-hitbox-color";
        case HitboxLayer::Circle: return "circle-hitbox-color";
        case HitboxLayer::Rotation: return "rotation-hitbox-color";
        }
        return "";
    }

    char const *layerLabel(HitboxLayer layer)
    {
        switch (layer)
        {
        case HitboxLayer::Rotation:
            return "Rotation Hitbox";
        case HitboxLayer::Circle:
            return "Circle Hitbox";
        case HitboxLayer::Main:
            return "Square Hitbox";
        case HitboxLayer::Blue:
            return "Solid Hitbox";
        }
        return "";
    }

    std::array<HitboxLayer, kHitboxLayerCount> loadLayerOrder()
    {
        auto saved = Mod::get()->getSavedValue<std::string>(kLayerOrderKey, layerOrderText(kDefaultLayerOrder));

        std::array<HitboxLayer, kHitboxLayerCount> order{};
        std::array<bool, kHitboxLayerCount> used{};
        size_t count = 0;
        size_t start = 0;
        while (start <= saved.size() && count < kHitboxLayerCount)
        {
            auto end = saved.find(',', start);
            if (end == std::string::npos)
                end = saved.size();
            auto token = saved.substr(start, end - start);
            for (auto layer : kDefaultLayerOrder)
            {
                auto index = static_cast<size_t>(layer);
                if (!used[index] && token == layerKey(layer))
                {
                    used[index] = true;
                    order[count++] = layer;
                    break;
                }
            }
            start = end + 1;
        }
        for (auto layer : kDefaultLayerOrder)
            if (!used[static_cast<size_t>(layer)])
                order[count++] = layer;
        return order;
    }

    void saveLayerOrder(std::array<HitboxLayer, kHitboxLayerCount> const &order)
    {
        Mod::get()->setSavedValue<std::string>(kLayerOrderKey, layerOrderText(order));
    }

    namespace
    {
        constexpr std::array kColorKeys{
            "click-color", "release-color", "hold-color",
            "square-hitbox-color", "blue-hitbox-color",
            "circle-hitbox-color", "rotation-hitbox-color",
            "line-trail-color", "fixed-highlight-square-color",
            "fixed-highlight-blue-color", "fixed-highlight-circle-color",
            "fixed-highlight-rotation-color", "fixed-highlight-contact-color"};

        cocos2d::ccColor3B defaultColor(std::string_view name)
        {
            if (name == "click-color")
                return {255, 255, 0};
            if (name == "release-color")
                return {0, 255, 255};
            if (name == "hold-color")
                return {0, 208, 0};
            if (name == "square-hitbox-color")
                return {255, 0, 0};
            if (name == "blue-hitbox-color")
                return {0, 0, 255};
            if (name == "circle-hitbox-color" || name == "rotation-hitbox-color")
                return {178, 0, 0};
            if (name == "fixed-highlight-square-color")
                return {255, 128, 0};
            if (name == "fixed-highlight-blue-color")
                return {255, 255, 0};
            if (name == "fixed-highlight-circle-color")
                return {255, 0, 255};
            if (name == "fixed-highlight-rotation-color")
                return {128, 0, 255};
            if (name == "fixed-highlight-contact-color")
                return {0, 255, 128};
            return {255, 255, 255};
        }
    }

    cocos2d::ccColor3B loadColor(char const *key)
    {
        return Mod::get()->getSavedValue<cocos2d::ccColor3B>(key, defaultColor(key));
    }

    void saveColor(char const *key, cocos2d::ccColor3B color)
    {
        Mod::get()->setSavedValue<cocos2d::ccColor3B>(key, color);
    }

    namespace
    {
        template <typename T, size_t N>
        T findDefault(std::array<SettingDefault<T>, N> const &table, char const *key)
        {
            for (auto const &entry : table)
                if (std::string_view(entry.key) == key)
                    return entry.value;
            log::warn("No default registered for setting '{}'", key);
            return T{};
        }
    }

    bool loadBool(char const *key)
    {
        auto mod = Mod::get();
        auto fallback = findDefault(kBoolDefaults, key);
        constexpr auto kPreviousHighlightColorKey = "fixed-highlight-color-enabled";
        if (std::string_view(key) == kComplementaryHighlightColorKey &&
            !mod->hasSavedValue(key) && mod->hasSavedValue(kPreviousHighlightColorKey))
            fallback = !mod->getSavedValue<bool>(kPreviousHighlightColorKey, true);
        return mod->getSavedValue<bool>(key, fallback);
    }

    double loadDouble(char const *key)
    {
        return Mod::get()->getSavedValue<double>(key, findDefault(kDoubleDefaults, key));
    }

    int64_t loadInt(char const *key)
    {
        return Mod::get()->getSavedValue<int64_t>(key, findDefault(kIntDefaults, key));
    }

    std::string loadString(char const *key)
    {
        return Mod::get()->getSavedValue<std::string>(key, std::string(findDefault(kStringDefaults, key)));
    }

    // Puts every value saved by the in-game menus back to its default.
    void resetAll()
    {
        auto mod = Mod::get();

        // Resolve the previous highlight mode before resetting its replacement.
        loadBool(kComplementaryHighlightColorKey);
        for (auto const &entry : kBoolDefaults)
            mod->setSavedValue<bool>(entry.key, entry.value);
        for (auto const &entry : kIntDefaults)
            mod->setSavedValue<int64_t>(entry.key, entry.value);
        for (auto const &entry : kDoubleDefaults)
            mod->setSavedValue<double>(entry.key, entry.value);
        for (auto const &entry : kStringDefaults)
            mod->setSavedValue<std::string>(entry.key, std::string(entry.value));
        for (auto const &entry : kThicknessEntries)
            mod->setSavedValue<double>(entry.key, entry.fallback);
#ifndef GEODE_IS_MOBILE
        mod->setSettingValue<std::string>(kOpenSettingsViaKey, kDefaultOpenSettingsVia);
#endif

        saveOpenMenuKey(kDefaultOpenMenuKey);
        saveLayerOrder(kDefaultLayerOrder);
        for (auto key : kColorKeys)
            saveColor(key, defaultColor(key));
    }

    cocos2d::enumKeyCodes loadOpenMenuKey()
    {
        return static_cast<cocos2d::enumKeyCodes>(
            Mod::get()->getSavedValue<int64_t>("open-menu-key", static_cast<int64_t>(kDefaultOpenMenuKey)));
    }

    void saveOpenMenuKey(cocos2d::enumKeyCodes key)
    {
        Mod::get()->setSavedValue<int64_t>("open-menu-key", static_cast<int64_t>(key));
    }

    CaptureSettings const &TrailSettings::cachedCaptureSettings()
    {
        if (!m_capCache)
            m_capCache = makeCapture();
        return *m_capCache;
    }

    RenderSettings const &TrailSettings::cachedRenderSettings()
    {
        if (!m_renderCache)
            m_renderCache = makeRender();
        return *m_renderCache;
    }

    void TrailSettings::invalidate()
    {
        m_renderCache.reset();
        m_capCache.reset();
    }
}
