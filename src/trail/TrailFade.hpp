#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace hitboxtrail::trailfade
{
    inline constexpr double kDefaultDuration = 1.0;
    inline constexpr double kMinDuration = 0.05;
    inline constexpr double kMaxDuration = 60.0;

    inline double durationSeconds(double value)
    {
        return std::isfinite(value) ? std::clamp(value, kMinDuration, kMaxDuration)
                                    : kDefaultDuration;
    }

    // Advance only with game time. A checkpoint clock rewind starts a new
    // baseline without making existing samples younger or clearing their history.
    class Clock
    {
    public:
        void advance(double gameTime)
        {
            if (!std::isfinite(gameTime))
                return;
            if (m_lastGameTime)
                m_time += std::max(0.0, gameTime - *m_lastGameTime);
            m_lastGameTime = gameTime;
        }

        double now() const { return m_time; }

    private:
        double m_time = 0.0;
        std::optional<double> m_lastGameTime;
    };

    inline float remaining(double capturedAt, double now, double duration)
    {
        auto elapsed = std::max(0.0, now - capturedAt);
        return static_cast<float>(std::clamp(1.0 - elapsed / durationSeconds(duration), 0.0, 1.0));
    }
}
