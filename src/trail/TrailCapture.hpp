#pragma once

#include "TrailSettings.hpp"
#include "TrailFade.hpp"
#include <array>
#include <cstdint>
#include <deque>
#include <optional>

namespace hitboxtrail::trailcapture
{
    struct LineSample
    {
        std::optional<cocos2d::CCPoint> position; // Empty at a path break.
        bool extraClickSample = false;
    };
    using LineTrail = std::deque<LineSample>;

    struct PlayerTrail
    {
        std::deque<TrailState> states;
        bool lastHeld = false; // Jump-button state at the previous sample (regular and between-frame)
        std::optional<TrailState> previousTickState;
        double timeOrigin = 0.0;
        double lastGameTime = 0.0;
        std::uint16_t lastCaptureRate = 0;

        void reset()
        {
            states.clear();
            lastHeld = false;
            previousTickState.reset();
        }
    };

    struct CollisionRotation
    {
        std::optional<float> angle;
        std::optional<RotationCorners> corners;
    };

    struct SampleOptions
    {
        bool allowDead = false;     // record even if the player is dead (final death frame)
        bool sampleThisTick = true; // false: only record when the button state changed
        bool betweenFrame = false;  // state captured from a button edge between game ticks
        TrailState::Click buttonEdge = TrailState::Click::None; // separate jump input while touching a multi-activate orb
    };

    class TrailCapture
    {
    public:
        void reset();
        void setEffects(TrailEffects effects);
        void setLineTrailEnabled(bool enabled);
        void recordLineTick(PlayerObject *player1, PlayerObject *player2, size_t length);
        auto lineTrails() const { return m_lineEnabled ? &*m_lineTrails : nullptr; }
        void advanceTime(double gameTime) { m_clock.advance(gameTime); }
        double time() const { return m_clock.now(); }
        double timeAt(double gameTime) const
        {
            auto clock = m_clock;
            clock.advance(gameTime);
            return clock.now();
        }
        void suspendTimedSampling();
        void recordTimedTick(PlayerObject *player, PlayerTrail &trail, int captureRate,
                             double gameTime, double stepSeconds, bool forceSingle = false,
                             CollisionRotation const &rotation = {});
        void record(PlayerObject *player, PlayerTrail &trail,
                    trailsettings::CaptureSettings const &settings,
                    SampleOptions const &options, CollisionRotation const &rotation = {});
        void captureEdge(bool isPlayer1, PlayerObject *player1, PlayerObject *player2,
                         trailsettings::CaptureSettings const &settings,
                         TrailState::Click buttonEdge = TrailState::Click::None);
        void trimToMax(size_t length);

        PlayerTrail &player1();
        PlayerTrail &player2();
        PlayerTrail const &player1() const;
        PlayerTrail const &player2() const;

    private:
        static GameMode currentGameMode(PlayerObject *player);
        void appendLineSample(size_t index, LineSample sample, size_t length);

        PlayerTrail m_player1Trail;
        PlayerTrail m_player2Trail;
        std::optional<std::array<LineTrail, 2>> m_lineTrails;
        bool m_lineEnabled = false;
        std::array<bool, 2> m_breakLineOnResume{};
        trailfade::Clock m_clock;
        TrailEffects m_effects;
    };
}
