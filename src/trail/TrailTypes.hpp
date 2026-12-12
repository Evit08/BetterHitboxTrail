#pragma once

#include <Geode/Geode.hpp>
#include <cstddef>
#include <deque>
#include <iterator>

namespace hitboxtrail
{
    enum class GameMode
    {
        Cube,
        Ship,
        Ball,
        Ufo,
        Wave,
        Robot,
        Spider,
        Swing
    };

    // Hitbox layers drawn for every trail state. Default draw order is the declaration
    // order: later layers are drawn on top of earlier ones.
    enum class HitboxLayer
    {
        Rotation,
        Circle,
        Main,
        Blue
    };
    inline constexpr size_t kHitboxLayerCount = 4;

    struct TrailEffects
    {
        bool fill = false;
        bool fade = false;
        bool lineMarker = false;
    };

    struct TrailState
    {
        cocos2d::CCRect rect;
        cocos2d::CCRect miniRect;
        float rotation = 0.f;
        enum class Click
        {
            None,
            Press,
            Release,
            Hold
        } click = Click::None;
        GameMode mode = GameMode::Cube;
        float vehicleSize = 1.f;
        bool betweenFrame = false;
        TrailEffects effects; // Fits in the padding before capturedAt.
        bool extraClickSample = false;
        double capturedAt = 0.0; // Seconds on TrailCapture's game-time clock.
    };

    inline auto trailWindowStart(std::deque<TrailState> const &states, size_t length)
    {
        if (length == 0)
            return states.end();
        if (states.size() <= length)
            return states.begin();

        // Keep extra click samples inside the window set by the regular samples.
        for (auto state = states.rbegin(); state != states.rend(); ++state)
            if (!state->extraClickSample && --length == 0)
                return std::prev(state.base());
        return states.begin();
    }

    // Used both for the capture flash lifetime and the renderer's force-single
    // lookback window. Changing one side without the other silently breaks the other.
    static constexpr int kFlashTicks = 2; // 1 is not displayed
}
