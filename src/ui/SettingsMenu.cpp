#include "SettingsMenu.hpp"

#include <Geode/Geode.hpp>
#ifndef GEODE_IS_MOBILE
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <imgui-cocos.hpp>
#include <misc/freetype/imgui_freetype.h>
#endif
#include <algorithm>
#include <array>
#include <cmath>

#include "../CollisionOverlay.hpp"
#include "../TrailNode.hpp"
#include "../trail/TrailSettings.hpp"

using namespace geode::prelude;

namespace hitboxtrail
{
    void applySettings()
    {
        if (auto layer = GJBaseGameLayer::get())
        {
            if (auto trail = getTrail(layer))
            {
                trail->invalidateRenderSettings();
                trail->refreshDrawing(layer);
            }
            if (auto overlay = getCollisionOverlay(layer))
                overlay->refreshSettings();
        }
    }

#ifndef GEODE_IS_MOBILE
    namespace
    {
        bool s_settingsOpen = false;
        std::function<void(cocos2d::enumKeyCodes)> s_keyCapture;

        constexpr float kBaseFontSize = 13.f; // font size at scale 1.0
        struct MenuFont
        {
            char const *name; // value of the "menu-font" setting
            char const *file;
            ImFont *font;
        };
        std::array<MenuFont, 4> s_menuFonts{{
            {"DejaVu Sans Mono", "DejaVuSansMono.ttf", nullptr},
            {"Ubuntu Mono", "UbuntuMono-Regular.ttf", nullptr},
            {"Hack", "Hack-Regular.ttf", nullptr},
            {"Liberation Mono", "LiberationMono-Regular.ttf", nullptr},
        }};
        ImFont *s_fallbackFont = nullptr; // used when a font file is missing

        // FreeType rasterizes these fonts at whatever size is pushed, snapped to whole pixels.
        // Must run inside setup(): ImGui is re-initialized when toggling fullscreen.
        void loadMenuFonts()
        {
            ImFontConfig config;
            // No anti-aliasing, so glyph edges are never blurry at any size.
            config.FontLoaderFlags = ImGuiFreeTypeLoaderFlags_MonoHinting | ImGuiFreeTypeLoaderFlags_Monochrome;
            auto &io = ImGui::GetIO();
            s_fallbackFont = io.Fonts->AddFontDefault(&config);
            for (auto &entry : s_menuFonts)
            {
                entry.font = nullptr;
                auto path = Mod::get()->getResourcesDir() / entry.file;
                if (!path.exists())
                {
                    log::warn("Menu font not found: {}", entry.file);
                    continue;
                }
                entry.font = io.Fonts->AddFontFromFileTTF(path.c_str(), kBaseFontSize, &config);
            }
        }

        ImFont *selectedMenuFont()
        {
            auto name = trailsettings::loadString("menu-font");
            for (auto const &entry : s_menuFonts)
                if (entry.font && name == entry.name)
                    return entry.font;
            return s_fallbackFont;
        }
    }
#endif

#ifndef GEODE_IS_MOBILE
    void beginOpenKeyCapture(std::function<void(cocos2d::enumKeyCodes)> done)
    {
        s_keyCapture = std::move(done);
    }

    void cancelOpenKeyCapture()
    {
        s_keyCapture = nullptr;
    }
#endif

#ifndef GEODE_IS_MOBILE
    void registerSettingsMenu()
    {
        ImGuiCocos::get().setup([] { loadMenuFonts(); }).draw([]
                                            {
                static bool s_wasOpen = false;
                bool opened = s_settingsOpen && !s_wasOpen;
                if (s_settingsOpen != s_wasOpen) {
                    if (s_settingsOpen) {
                        PlatformToolbox::showCursor();
                    } else {
                        auto scene = cocos2d::CCDirector::sharedDirector()->getRunningScene();
                        auto paused = scene && scene->getChildByType<PauseLayer>(0);
                        if (PlayLayer::get() && !paused) PlatformToolbox::hideCursor();
                    }
                    s_wasOpen = s_settingsOpen;
                }
                if (!s_settingsOpen) return;

                auto mod = Mod::get();
                bool changed = opened;
                // The menu is scaled in proportion to the window width.
                constexpr float kBaseWidth = 320.f; // scale 1.0 at this width
                static float s_width = kBaseWidth;  // window width in the previous frame
                // Reset sets this so the window goes back to its default size on the next frame.
                static bool s_resetSize = false;
                if (s_resetSize)
                    s_width = kBaseWidth;

                float wanted = std::clamp(s_width / kBaseWidth, 0.75f, 2.5f);
                float fontSize = std::round(kBaseFontSize * wanted);
                // Match the layout to the rounded font size.
                float scale = fontSize / kBaseFontSize;

                // Font and style apply to this menu only; both are restored on scope exit.
                struct MenuLook {
                    ImGuiStyle saved = ImGui::GetStyle();
                    MenuLook(float fontSize, float scale) {
                        ImGui::PushFont(selectedMenuFont(), fontSize);
                        ImGui::GetStyle().ScaleAllSizes(scale);
                    }
                    ~MenuLook() {
                        ImGui::GetStyle() = saved;
                        ImGui::PopFont();
                    }
                } menuLook(fontSize, scale);

                ImGui::SetNextWindowSize(ImVec2(kBaseWidth, 0.f), s_resetSize ? ImGuiCond_Always : ImGuiCond_FirstUseEver);
                s_resetSize = false;
                if (!ImGui::Begin("Better Hitbox Trail", &s_settingsOpen, ImGuiWindowFlags_NoScrollbar)) {
                    ImGui::End();
                    return;
                }
                s_width = ImGui::GetWindowWidth();

                // Reset button in the title bar, right next to the title text (the title itself is untouched).
                {
                    auto const& style = ImGui::GetStyle();
                    auto pos = ImGui::GetWindowPos();
                    auto cursor = ImGui::GetCursorScreenPos(); // content start, just below the title bar
                    // The title bar is outside the content clip rect, so widen it for this button.
                    ImGui::PushClipRect(pos, ImVec2(pos.x + ImGui::GetWindowWidth(), cursor.y), false);
                    // The title text starts after the collapse arrow.
                    ImGui::SetCursorScreenPos(ImVec2(pos.x + style.FramePadding.x + ImGui::GetFontSize() + style.ItemInnerSpacing.x +
                                                         ImGui::CalcTextSize("Better Hitbox Trail").x + 12.f * scale,
                                                     pos.y + style.FramePadding.y));
                    if (ImGui::SmallButton("Reset"))
                        ImGui::OpenPopup("Reset Settings");
                    ImGui::PopClipRect();
                    ImGui::SetCursorScreenPos(cursor);
                }

                if (ImGui::BeginPopupModal("Reset Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::TextUnformatted("Reset all settings to their default values?");
                    if (ImGui::Button("Reset")) {
                        trailsettings::resetAll();
                        s_resetSize = true;
                        changed = true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel"))
                        ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }

                ImGui::PushItemWidth(110.f * scale);
                auto checkbox = [&](char const* label, char const* key) {
                    bool value = trailsettings::loadBool(key);
                    if (ImGui::Checkbox(label, &value)) {
                        mod->setSavedValue<bool>(key, value);
                        changed = true;
                    }
                };

                auto colorEdit = [&](char const* label, char const* key) {
                    auto c = trailsettings::loadColor(key);
                    float v[3] = {c.r / 255.f, c.g / 255.f, c.b / 255.f};
                    if (ImGui::ColorEdit3(label, v, ImGuiColorEditFlags_NoInputs)) {
                        trailsettings::saveColor(key, ccColor3B{
                            static_cast<GLubyte>(std::lround(v[0] * 255.f)),
                            static_cast<GLubyte>(std::lround(v[1] * 255.f)),
                            static_cast<GLubyte>(std::lround(v[2] * 255.f))});
                        changed = true;
                    }
                };

                checkbox("Hitbox Trail", "hitbox-trail-enabled");
                checkbox("Show on Death", "hitbox-trail-on-death");
                checkbox("Always Show", "always-show-hitbox-trail");
                ImGui::Separator();

                bool onlyPlayer = trailsettings::loadBool("only-player-enabled");
                if (ImGui::Checkbox("Only Player", &onlyPlayer)) {
                    mod->setSavedValue<bool>("only-player-enabled", onlyPlayer);
                    if (onlyPlayer) mod->setSavedValue<bool>("cube-hitbox-enabled", false);
                    changed = true;
                }
                bool cubeHitbox = trailsettings::loadBool("cube-hitbox-enabled");
                if (ImGui::Checkbox("Only Cube", &cubeHitbox)) {
                    mod->setSavedValue<bool>("cube-hitbox-enabled", cubeHitbox);
                    if (cubeHitbox) mod->setSavedValue<bool>("only-player-enabled", false);
                    changed = true;
                }
                checkbox("Only Click and Release", "only-click-release-enabled");
                ImGui::Separator();

                // The rows are listed in layer order: the top row is drawn on top of the others.
                auto order = trailsettings::loadLayerOrder();
                constexpr int kLast = static_cast<int>(kHitboxLayerCount) - 1;
                auto enabledKeyOf = [](HitboxLayer layer) -> char const* {
                    switch (layer) {
                    case HitboxLayer::Main: return "square-hitbox-enabled";
                    case HitboxLayer::Blue: return "blue-hitbox-enabled";
                    case HitboxLayer::Circle: return "circle-hitbox-enabled";
                    case HitboxLayer::Rotation: return "rotation-hitbox-enabled";
                    }
                    return "";
                };
                auto colorKeyOf = [](HitboxLayer layer) -> char const* {
                    switch (layer) {
                    case HitboxLayer::Main: return "square-hitbox-color";
                    case HitboxLayer::Blue: return "blue-hitbox-color";
                    case HitboxLayer::Circle: return "circle-hitbox-color";
                    case HitboxLayer::Rotation: return "rotation-hitbox-color";
                    }
                    return "";
                };
                for (int pos = kLast; pos >= 0; --pos) {
                    auto label = trailsettings::layerLabel(order[pos]);
                    auto enabledKey = enabledKeyOf(order[pos]);
                    ImGui::PushID(enabledKey);
                    bool value = trailsettings::loadBool(enabledKey);
                    bool pressed = ImGui::Checkbox(label, &value);
                    ImGui::SameLine();
                    colorEdit("##color", colorKeyOf(order[pos]));
                    if (pressed) {
                        mod->setSavedValue<bool>(enabledKey, value);
                        changed = true;
                    }
                    ImGui::PopID();
                }
                checkbox("Batch Layer Overlap", "batch-layer-overlap");
                ImGui::Separator();

                bool noLimit = trailsettings::loadBool("trail-no-limit");
                auto length = static_cast<int>(trailsettings::loadInt("trail-length"));
                ImGui::BeginDisabled(noLimit);
                if (ImGui::InputInt("Length", &length, 1, 10)) {
                    mod->setSavedValue<int64_t>("trail-length", static_cast<int64_t>(std::clamp(length, 1, 1024)));
                    changed = true;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                checkbox("Unlimited", "trail-no-limit");
                auto opacity = static_cast<float>(trailsettings::loadDouble("opacity")) * 100.f;
                if (ImGui::InputFloat("Opacity", &opacity, 1.f, 10.f, "%.0f%%")) {
                    mod->setSavedValue<double>("opacity", static_cast<double>(std::clamp(opacity, 0.f, 100.f)) / 100.0);
                    changed = true;
                }
                auto thickness = static_cast<float>(trailsettings::loadDouble("thickness")) * 100.f;
                if (ImGui::InputFloat("Thickness", &thickness, 1.f, 10.f, "%.0f%%")) {
                    mod->setSavedValue<double>("thickness", static_cast<double>(std::clamp(thickness, 1.f, 200.f)) / 100.0);
                    changed = true;
                }
                ImGui::SameLine();
                ImGui::TextDisabled("min1%%/max200%%");
                ImGui::Separator();

                checkbox("Color Clicks", "color-clicks");
                ImGui::SameLine();
                colorEdit("##click", "click-color");
                ImGui::SameLine();
                colorEdit("##release", "release-color");
                ImGui::SameLine();
                checkbox("Draw on Top", "click-release-on-top");
                checkbox("Color when Held", "color-when-held");
                ImGui::SameLine();
                colorEdit("##hold", "hold-color");
                checkbox("Click Dot", "click-dot");
                ImGui::SameLine();
                colorEdit("##dot", "click-dot-color");
                ImGui::SameLine(0.f, 30.f * scale);
                ImGui::BeginDisabled(!trailsettings::loadBool("click-dot"));
                bool dotCircle = trailsettings::loadBool("click-dot-circle");
                bool dotRect = !dotCircle;
                if (ImGui::Checkbox("Circle", &dotCircle)) {
                    mod->setSavedValue<bool>("click-dot-circle", true);
                    changed = true;
                }
                ImGui::SameLine();
                if (ImGui::Checkbox("Rect", &dotRect)) {
                    mod->setSavedValue<bool>("click-dot-circle", false);
                    changed = true;
                }
                ImGui::EndDisabled();
                ImGui::Separator();

                checkbox("Fill Hitbox", "fill-hitbox");
                ImGui::SameLine();
                auto fillOpacity = static_cast<float>(trailsettings::loadDouble("fill-opacity")) * 100.f;
                if (ImGui::InputFloat("Opacity##fill", &fillOpacity, 1.f, 10.f, "%.0f%%")) {
                    mod->setSavedValue<double>("fill-opacity", static_cast<double>(std::clamp(fillOpacity, 0.f, 100.f)) / 100.0);
                    changed = true;
                }
                checkbox("Fade with Age", "fade-with-age");
                if (changed) applySettings();
                ImGui::PopItemWidth();
                ImGui::End(); });
    }
#endif
}

#ifndef GEODE_IS_MOBILE
class $modify(OpenKeyDispatcher, CCKeyboardDispatcher)
{
    bool dispatchKeyboardMSG(enumKeyCodes key, bool down, bool repeat, double timestamp)
    {
        if (down && !repeat)
        {
            if (hitboxtrail::s_keyCapture)
            {
                auto done = std::move(hitboxtrail::s_keyCapture);
                hitboxtrail::s_keyCapture = nullptr;
                done(key);
                return true;
            }
            if (key == hitboxtrail::trailsettings::loadOpenMenuKey() &&
                !CCIMEDispatcher::sharedDispatcher()->hasDelegate() &&
                !ImGui::GetIO().WantTextInput)
            {
                hitboxtrail::s_settingsOpen = !hitboxtrail::s_settingsOpen;
                return true;
            }
        }
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down, repeat, timestamp);
    }
};
#endif
