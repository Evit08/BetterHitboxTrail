#pragma once

#include <Geode/Geode.hpp>
#include <array>
#include <optional>
#include <cstddef>
#include <deque>
#include <iterator>

namespace hitboxtrail
{
    enum class GameMode
    {
        Normal,
        Wave,
        Spider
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

    using RotationCorners = std::array<cocos2d::CCPoint, 4>;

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
        GameMode mode = GameMode::Normal;
        float vehicleSize = 1.f;
        bool betweenFrame = false;
        TrailEffects effects; // Fits in the padding before capturedAt.
        bool extraClickSample = false;
        double capturedAt = 0.0; // Seconds on TrailCapture's game-time clock.
        cocos2d::CCPoint linePosition{}; // Player position at a line marker, independent of the hitbox.
        bool followsClick = false; // Previous sample is this tick's between-frame input.
        std::optional<RotationCorners> rotationCorners{}; // Only exact physics samples have an OBB.
    };

    template <class Sample>
    inline auto trailWindowStart(std::deque<Sample> const &states, size_t length)
    {
        if (length == 0)
            return states.end();
        if (states.size() <= length)
            return states.begin();

        // Keep extra click samples inside the window set by the regular samples.
        for (auto state = states.rbegin(); state != states.rend(); ++state)
            if (!state->extraClickSample && --length == 0)
            {
                auto first = std::prev(state.base());
                // Keep an input and its tick endpoint together, even at length 1.
                if constexpr (requires { first->followsClick; })
                    if (first->followsClick && first != states.begin())
                        --first;
                return first;
            }
        return states.begin();
    }
}
