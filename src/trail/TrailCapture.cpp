#include "TrailCapture.hpp"

#include <algorithm>
#include <cmath>

namespace hitboxtrail::trailcapture
{
    namespace
    {
        constexpr double kTimeEpsilon = 1e-9;

        cocos2d::CCRect interpolateRect(cocos2d::CCRect const &a, cocos2d::CCRect const &b, float fraction)
        {
            auto mix = [fraction](float first, float second)
            { return first + (second - first) * fraction; };
            return {{mix(a.origin.x, b.origin.x), mix(a.origin.y, b.origin.y)},
                    {mix(a.size.width, b.size.width), mix(a.size.height, b.size.height)}};
        }

        TrailState interpolateState(TrailState const &previous, TrailState const &current, float fraction)
        {
            auto state = current;
            state.rect = interpolateRect(previous.rect, current.rect, fraction);
            state.miniRect = interpolateRect(previous.miniRect, current.miniRect, fraction);
            auto angle = std::remainder(current.rotation - previous.rotation, 360.f);
            state.rotation = previous.rotation + angle * fraction;
            state.vehicleSize = previous.vehicleSize + (current.vehicleSize - previous.vehicleSize) * fraction;
            return state;
        }
    }

    void TrailCapture::reset()
    {
        m_player1Trail.reset();
        m_player2Trail.reset();
        if (m_lineTrails)
            for (auto &trail : *m_lineTrails)
                trail.clear();
        m_breakLineOnResume = false;
        m_clock = {};
    }

    void TrailCapture::setLineTrailEnabled(bool enabled)
    {
        if (m_lineEnabled && !enabled)
            m_breakLineOnResume = true;
        if (enabled && !m_lineTrails)
            m_lineTrails.emplace();
        m_lineEnabled = enabled;
    }

    void TrailCapture::recordLineTick(PlayerObject *player1, PlayerObject *player2, size_t length)
    {
        if (!m_lineEnabled)
            return;

        auto record = [this, length](LineTrail &trail, PlayerObject *player)
        {
            if (player)
            {
                auto position = player->getPosition();
                if (trail.empty() || !trail.back() ||
                    trail.back()->x != position.x || trail.back()->y != position.y)
                {
                    if (m_breakLineOnResume && !trail.empty() && trail.back())
                        trail.push_back(std::nullopt);
                    trail.push_back(position);
                }
            }
            else if (!trail.empty() && trail.back())
                trail.push_back(std::nullopt); // Break the path when a player leaves dual mode.

            while (trail.size() > length)
                trail.pop_front();
        };
        record((*m_lineTrails)[0], player1);
        record((*m_lineTrails)[1], player2);
        m_breakLineOnResume = false;
    }

    void TrailCapture::setEffects(TrailEffects effects)
    {
        // Revoke old effects once at disable time, so re-enabling only affects
        // new samples. Keep the shared geometry and click colors intact.
        if ((m_effects.fill && !effects.fill) || (m_effects.fade && !effects.fade))
        {
            auto revoke = [&](TrailState &state)
            {
                state.effects.fill &= effects.fill;
                state.effects.fade &= effects.fade;
            };
            for (auto *trail : {&m_player1Trail, &m_player2Trail})
            {
                for (auto &state : trail->states)
                    revoke(state);
                if (trail->previousTickState)
                    revoke(*trail->previousTickState);
            }
        }
        m_effects = effects;
    }

    void TrailCapture::suspendTimedSampling()
    {
        // The first tick after resuming initializes the sampling schedule.
        m_player1Trail.previousTickState.reset();
        m_player2Trail.previousTickState.reset();
    }

    void TrailCapture::recordTimedTick(PlayerObject *player, PlayerTrail &trail, int captureRate,
                                       double gameTime, double stepSeconds)
    {
        if (!player || player->m_isDead)
            return;

        advanceTime(gameTime);

        auto heldBefore = trail.lastHeld;
        auto held = player->m_holdingButtons[static_cast<int>(PlayerButton::Jump)];
        auto changed = held != heldBefore;
        auto click = changed ? (held ? TrailState::Click::Press : TrailState::Click::Release)
                             : (held ? TrailState::Click::Hold : TrailState::Click::None);
        trail.lastHeld = held;

        TrailState current{player->getObjectRect(player->m_vehicleSize, player->m_vehicleSize),
                           player->getObjectRect(0.25f, 0.25f), player->getRotation(),
                           click, currentGameMode(player), player->m_vehicleSize, false, m_effects, false, time()};
        current.effects.lineMarker &= changed;

        auto rate = static_cast<std::uint16_t>(std::clamp(captureRate, 1, 240));
        if (!std::isfinite(gameTime))
            return;
        // The game already advanced one physics step before this callback.
        if (!trail.previousTickState || trail.lastCaptureRate != rate ||
            gameTime < trail.lastGameTime - kTimeEpsilon)
        {
            trail.timeOrigin = gameTime - (std::isfinite(stepSeconds) ? std::max(0.0, stepSeconds) : 0.0);
            trail.states.push_back(current);
            trail.previousTickState = current;
            trail.lastGameTime = gameTime;
            trail.lastCaptureRate = rate;
            return;
        }

        auto previousTime = trail.lastGameTime - trail.timeOrigin;
        auto currentTime = gameTime - trail.timeOrigin;
        auto duration = currentTime - previousTime;
        // GeodeMenu's TPS bypass uses 1.0f / TPS, then promotes that float
        // result to double. Match its tick period so the sample at each TPS
        // boundary lands on the actual player state rather than one tick late.
        auto samplePeriod = static_cast<double>(1.0f / static_cast<float>(rate));
        bool capturedEdge = false;
        if (duration > kTimeEpsilon)
        {
            // m_totalTime advances by the actual physics step duration. A TPS
            // bypass can divide 1/rate into a different number of game steps
            // than 240/rate, so schedule against this clock instead of ticks.
            auto nextIndex = std::floor((previousTime + kTimeEpsilon) / samplePeriod) + 1.0;
            for (size_t generated = 0; generated < 256; ++generated, ++nextIndex)
            {
                auto sampleTime = nextIndex * samplePeriod;
                if (sampleTime > currentTime + kTimeEpsilon)
                    break;
                auto atTickEnd = std::abs(sampleTime - currentTime) <= kTimeEpsilon;
                auto fraction = std::clamp(static_cast<float>((sampleTime - previousTime) / duration), 0.f, 1.f);
                auto sample = atTickEnd ? current : interpolateState(*trail.previousTickState, current, fraction);
                sample.capturedAt = atTickEnd ? time() : time() - std::max(0.0, currentTime - sampleTime);
                sample.click = atTickEnd ? click
                                         : (heldBefore ? TrailState::Click::Hold : TrailState::Click::None);
                sample.effects.lineMarker &= atTickEnd;
                capturedEdge |= changed && atTickEnd;
                trail.states.push_back(sample);
                // Keep the schedule anchored to the game's clock whenever a
                // sample coincides with a real physics step. Repeated double
                // additions to m_totalTime can otherwise drift over a run.
                if (atTickEnd)
                    trail.timeOrigin = gameTime - sampleTime;
            }
        }
        // A click between scheduled samples still needs a state at its real position.
        if (changed && !capturedEdge)
        {
            auto edge = current;
            edge.extraClickSample = true;
            trail.states.push_back(edge);
        }
        trail.previousTickState = current;
        trail.lastGameTime = gameTime;
    }

    void TrailCapture::record(PlayerObject *player, PlayerTrail &trail,
                              trailsettings::CaptureSettings const &settings,
                              SampleOptions const &options)
    {
        if (!player || (player->m_isDead && !options.allowDead))
            return;

        bool held = player->m_holdingButtons[static_cast<int>(PlayerButton::Jump)];
        bool changed = held != trail.lastHeld;
        TrailState::Click click = TrailState::Click::None;
        if (changed)
            click = held ? TrailState::Click::Press : TrailState::Click::Release;
        else if (held)
            click = TrailState::Click::Hold;
        if (options.buttonEdge != TrailState::Click::None)
            click = options.buttonEdge;
        trail.lastHeld = held;

        if (!options.sampleThisTick && !changed && options.buttonEdge == TrailState::Click::None)
            return;

        auto effects = m_effects;
        effects.lineMarker &= click == TrailState::Click::Press || click == TrailState::Click::Release;
        if (settings.onlyClickRelease && settings.forceSingle)
        {
            if (click == TrailState::Click::Press || click == TrailState::Click::Release)
            {
                trail.flashClick = click;
                trail.flashTicks = kFlashTicks;
            }
            if (trail.flashTicks > 0)
            {
                click = trail.flashClick;
                --trail.flashTicks;
            }
            else
            {
                click = TrailState::Click::None;
            }
        }

        trail.states.push_back({player->getObjectRect(player->m_vehicleSize, player->m_vehicleSize),
                                player->getObjectRect(0.25f, 0.25f),
                                player->getRotation(),
                                click,
                                currentGameMode(player),
                                player->m_vehicleSize,
                                options.betweenFrame, effects, options.betweenFrame && !settings.onlyClickRelease,
                                time()});
    }

    void TrailCapture::captureEdge(bool isPlayer1, PlayerObject *player1, PlayerObject *player2,
                                   trailsettings::CaptureSettings const &settings,
                                   TrailState::Click buttonEdge)
    {
        if (!settings.trailEnabled)
            return;
        auto *player = isPlayer1 ? player1 : player2;
        auto &trail = isPlayer1 ? m_player1Trail : m_player2Trail;
        if (!player)
            return;

        record(player, trail, settings,
               {.sampleThisTick = false, .betweenFrame = true, .buttonEdge = buttonEdge});
    }

    void TrailCapture::trimToMax(size_t length)
    {
        for (auto *trail : {&m_player1Trail, &m_player2Trail})
            trail->states.erase(trail->states.begin(), trailWindowStart(trail->states, length));
    }

    PlayerTrail &TrailCapture::player1()
    {
        return m_player1Trail;
    }

    PlayerTrail &TrailCapture::player2()
    {
        return m_player2Trail;
    }

    PlayerTrail const &TrailCapture::player1() const
    {
        return m_player1Trail;
    }

    PlayerTrail const &TrailCapture::player2() const
    {
        return m_player2Trail;
    }

    GameMode TrailCapture::currentGameMode(PlayerObject *player)
    {
        if (player->m_isShip)
            return GameMode::Ship;
        if (player->m_isBall)
            return GameMode::Ball;
        if (player->m_isBird)
            return GameMode::Ufo;
        if (player->m_isDart)
            return GameMode::Wave;
        if (player->m_isRobot)
            return GameMode::Robot;
        if (player->m_isSpider)
            return GameMode::Spider;
        if (player->m_isSwing)
            return GameMode::Swing;
        return GameMode::Cube;
    }
}
