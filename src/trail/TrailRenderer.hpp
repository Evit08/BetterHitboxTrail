#pragma once

#include "TrailGeometry.hpp"
#include "TrailSettings.hpp"
#include <array>
#include <deque>
#include <limits>
#include <optional>
#include <ranges>
#include <vector>

namespace hitboxtrail::trailrenderer
{
    enum class DrawPass
    {
        All,
        NonClick,
        ClickOnly
    };

    class TrailRenderer
    {
        using StateRange = std::ranges::subrange<std::deque<TrailState>::const_iterator>;

    public:
        static constexpr float kLineMarkerRadius = 2.f;
        static constexpr float kReleaseThickness = 0.5f;

        std::vector<cocos2d::CCPoint> const &lineReleaseCenters(
            std::deque<TrailState> const &player1States, std::deque<TrailState> const &player2States,
            trailsettings::RenderSettings const &settings, std::optional<cocos2d::CCRect> const &visible,
            size_t length);

        template <class Emit>
        void drawTrail(std::deque<TrailState> const &player1States,
                       std::deque<TrailState> const &player2States,
                       trailsettings::RenderSettings const &settings,
                       std::optional<cocos2d::CCRect> const &visible, double now, Emit &&emit,
                       size_t length = std::numeric_limits<size_t>::max())
        {
            auto player1 = recentStates(player1States, length);
            auto player2 = recentStates(player2States, length);
            if (settings.lineTrail)
            {
                drawLineMarkers(player1, settings, visible, emit);
                drawLineMarkers(player2, settings, visible, emit);
                return;
            }
            auto split = settings.clickOnTop && (!settings.onlyClickRelease || settings.forceSingle);
            if (settings.forceSingle || !split)
            {
                drawDirect(player1, player2, settings, split, visible, now, emit);
                return;
            }

            classify(player1, settings, visible, now, m_passItems[0]);
            classify(player2, settings, visible, now, m_passItems[1]);
            // Preserve pass -> player -> layer/state order for alpha blending.
            for (auto const &items : m_passItems)
                drawItems(items.base, settings, emit);
            for (auto const &items : m_passItems)
                drawItems(items.clicks, settings, emit);
        }

        static cocos2d::ccColor4F trailColor(TrailState::Click click, cocos2d::ccColor4F base,
                                             bool colorClicks, trailsettings::RenderSettings const &settings,
                                             bool hitboxColors = true);

        static cocos2d::ccColor4F trailColor(TrailState const &state, cocos2d::ccColor4F base,
                                             bool colorClicks, trailsettings::RenderSettings const &settings,
                                             bool hitboxColors = true)
        {
            return trailColor(state.click, base, colorClicks, settings, hitboxColors);
        }

    private:
        using Layer = HitboxLayer;

        static StateRange recentStates(std::deque<TrailState> const &states, size_t length)
        {
            return {trailWindowStart(states, length), states.end()};
        }

        struct LayerColors
        {
            cocos2d::ccColor4F fill;
            cocos2d::ccColor4F outline;
        };

        struct BatchItem
        {
            TrailState const *state;
            float age;
        };

        struct PassItems
        {
            std::vector<BatchItem> base, clicks;
        };

        static bool offscreen(cocos2d::CCRect const &rect, std::optional<cocos2d::CCRect> const &visible)
        {
            return visible && (rect.getMaxX() < visible->getMinX() || rect.getMinX() > visible->getMaxX() ||
                               rect.getMaxY() < visible->getMinY() || rect.getMinY() > visible->getMaxY());
        }

        static float sampleAge(TrailState const &state, trailsettings::RenderSettings const &settings, double now)
        {
            return settings.fadeWithAge && state.effects.fade
                       ? trailfade::remaining(state.capturedAt, now, settings.fadeDuration)
                       : 1.f;
        }

        static void classify(StateRange states,
                             trailsettings::RenderSettings const &settings,
                             std::optional<cocos2d::CCRect> const &visible, double now,
                             PassItems &items)
        {
            items.base.clear();
            items.clicks.clear();
            for (auto const &state : states)
            {
                if ((state.betweenFrame && !settings.colorClicks) || offscreen(state.rect, visible))
                    continue;
                auto age = sampleAge(state, settings, now);
                if (age <= 0.f)
                    continue;
                auto click = state.click == TrailState::Click::Press || state.click == TrailState::Click::Release;
                (click ? items.clicks : items.base).push_back({&state, age});
            }
        }

        template <class Emit>
        static void drawItems(std::vector<BatchItem> const &items,
                              trailsettings::RenderSettings const &settings, Emit &&emit)
        {
            if (settings.globalLayerOrder)
            {
                for (auto layer : settings.layerOrder)
                    for (auto const &item : items)
                        drawLayer(layer, *item.state, item.age, settings, emit);
            }
            else
            {
                for (auto const &item : items)
                    drawAll(*item.state, item.age, settings, emit);
            }
        }

        template <class Emit>
        void drawDirect(StateRange player1States, StateRange player2States,
                        trailsettings::RenderSettings const &settings, bool split,
                        std::optional<cocos2d::CCRect> const &visible, double now, Emit &&emit)
        {
            auto basePass = split ? DrawPass::NonClick : DrawPass::All;
            drawStates(player1States, settings, basePass, visible, now, emit);
            drawStates(player2States, settings, basePass, visible, now, emit);
            if (split)
            {
                drawStates(player1States, settings, DrawPass::ClickOnly, visible, now, emit);
                drawStates(player2States, settings, DrawPass::ClickOnly, visible, now, emit);
            }
        }

        static LayerColors layerColors(TrailState const &state, cocos2d::ccColor4F base,
                                       bool colorClicks, float age,
                                       trailsettings::RenderSettings const &settings,
                                       bool hitboxColors = true);

        template <class Emit>
        void drawStates(StateRange states,
                        trailsettings::RenderSettings const &settings, DrawPass pass,
                        std::optional<cocos2d::CCRect> const &visible, double now, Emit &&emit)
        {
            auto onlyClickRelease = settings.onlyClickRelease;
            auto showBetweenFrames = settings.colorClicks || onlyClickRelease;
            auto isClick = [](TrailState const &state)
            {
                return state.click == TrailState::Click::Press || state.click == TrailState::Click::Release;
            };
            auto inPass = [&](TrailState const &state)
            {
                switch (pass)
                {
                case DrawPass::NonClick:
                    return !isClick(state);
                case DrawPass::ClickOnly:
                    return isClick(state);
                case DrawPass::All:
                    break;
                }
                return true;
            };
            if (settings.forceSingle && !onlyClickRelease)
            {
                if (states.empty())
                    return;
                auto idx = states.size() - 1;
                if (showBetweenFrames && states[idx].followsClick && idx > 0)
                    --idx;
                auto const &state = states[idx];
                if ((!state.betweenFrame || showBetweenFrames) && inPass(state))
                    drawAll(state, 1.f, settings, emit);
                return;
            }

            // With both filters enabled, keep the latest physics position alongside
            // the click history, including inputs received before the next tick.
            TrailState const *player = nullptr;
            if (settings.forceSingle)
                for (auto const &state : states | std::views::reverse)
                    if (!state.betweenFrame)
                    {
                        player = &state;
                        break;
                    }

            auto skip = [&](TrailState const &state)
            {
                return (state.betweenFrame && !showBetweenFrames) ||
                       (onlyClickRelease && &state != player && !isClick(state)) ||
                       !inPass(state) || offscreen(state.rect, visible);
            };
            auto ageOf = [&](TrailState const &state)
            {
                return &state == player ? 1.f : sampleAge(state, settings, now);
            };

            if (settings.globalLayerOrder)
            {
                m_batch.clear();
                for (auto const &state : states)
                {
                    if (skip(state))
                        continue;
                    auto age = ageOf(state);
                    if (age > 0.f)
                        m_batch.push_back({&state, age});
                }
                for (auto layer : settings.layerOrder)
                    for (auto const &item : m_batch)
                        drawLayer(layer, *item.state, item.age, settings, emit);
            }
            else
            {
                for (auto const &state : states)
                {
                    if (skip(state))
                        continue;
                    auto age = ageOf(state);
                    if (age > 0.f)
                        drawAll(state, age, settings, emit);
                }
            }
        }

        template <class Visit>
        static void visitLineMarkers(StateRange states, trailsettings::RenderSettings const &settings,
                                     std::optional<cocos2d::CCRect> const &visible, Visit &&visit)
        {
            if (!settings.colorClicks)
                return;

            for (auto const &state : states)
            {
                if (!state.effects.lineMarker || offscreen(state.rect, visible))
                    continue;
                visit(state.linePosition, settings.lineCol, state.click == TrailState::Click::Release);
            }
        }

        template <class Emit>
        static void drawLineMarkers(StateRange states, trailsettings::RenderSettings const &settings,
                                    std::optional<cocos2d::CCRect> const &visible, Emit &&emit)
        {
            cocos2d::ccColor4F const clear{0.f, 0.f, 0.f, 0.f};
            auto radius = kLineMarkerRadius * settings.masterThick;
            auto releaseThickness = kReleaseThickness * settings.masterThick;
            visitLineMarkers(states, settings, visible, [&](auto centre, auto color, bool release)
            {
                if (release)
                    trailgeometry::appendCircle(emit, centre, radius, releaseThickness, clear, color);
                else
                    trailgeometry::appendCircle(emit, centre, radius, 0.f, color, clear);
            });
        }

        template <class Emit>
        static void drawAll(TrailState const &state, float age,
                            trailsettings::RenderSettings const &settings, Emit &&emit)
        {
            for (auto layer : settings.layerOrder)
                drawLayer(layer, state, age, settings, emit);
        }

        template <class Emit>
        static void drawLayer(Layer layer, TrailState const &state, float age,
                              trailsettings::RenderSettings const &settings, Emit &&emit)
        {
            auto isMini = state.vehicleSize < 0.99f;
            switch (layer)
            {
            case Layer::Main:
            {
                if (!settings.squareOn)
                    return;
                auto thickness = settings.masterThick * settings.mainThick[trailsettings::thickIndex(state.mode)][isMini];
                auto colors = layerColors(state, settings.mainCol, settings.colorClicks, age, settings);
                trailgeometry::appendRect(emit, state.rect, thickness, colors.fill, colors.outline);
                return;
            }
            case Layer::Blue:
            {
                if (!settings.blueOn)
                    return;
                auto rect = trailgeometry::insetRect(state.miniRect, trailsettings::blueInsetFor(state.mode));
                auto thickness = settings.masterThick * settings.blueThick[trailsettings::thickIndex(state.mode)][isMini];
                auto colors = layerColors(state, settings.blueCol,
                                          settings.colorClicks && settings.blueClicks,
                                          age, settings, settings.blueClicks);
                trailgeometry::appendRect(emit, rect, thickness, colors.fill, colors.outline);
                return;
            }
            case Layer::Circle:
            {
                if (!settings.circleOn)
                    return;
                auto cr = state.rect;
                auto ctr = cocos2d::CCPointMake(cr.getMidX(), cr.getMidY());
                auto rad = std::min(cr.size.width, cr.size.height) / 2.f;
                auto circleThick = settings.masterThick * settings.circleThick[trailsettings::thickIndex(state.mode)][isMini];
                auto colors = layerColors(state, settings.circleCol, settings.colorClicks, age, settings);
                trailgeometry::appendCircle(emit, ctr, rad, circleThick,
                                            colors.fill, colors.outline);
                return;
            }
            case Layer::Rotation:
            {
                if (!settings.rotOn)
                    return;
                auto thickness = settings.masterThick * settings.rotThick[trailsettings::thickIndex(state.mode)][isMini];
                auto colors = layerColors(state, settings.rotCol, settings.colorClicks, age, settings);
                trailgeometry::appendRect(emit, state.rect, thickness, colors.fill, colors.outline, state.rotation,
                                          state.rotationCorners ? &*state.rotationCorners : nullptr);
                return;
            }
            }
        }

        std::vector<BatchItem> m_batch;
        std::vector<cocos2d::CCPoint> m_releaseCenters;
        // Pointers are consumed during the same draw; only capacity is reused.
        std::array<PassItems, 2> m_passItems;
    };
}
