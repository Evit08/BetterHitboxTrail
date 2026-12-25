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
            // Interpolated timestamps have no engine OBB. Use the interpolated
            // position and shortest-arc angle instead of the next tick's corners.
            state.rotationCorners.reset();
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
        m_breakLineOnResume.fill(false);
        m_clock = {};
    }

    void TrailCapture::setLineTrailEnabled(bool enabled)
    {
        if (m_lineEnabled && !enabled)
            m_breakLineOnResume.fill(true);
        if (enabled && !m_lineTrails)
            m_lineTrails.emplace();
        m_lineEnabled = enabled;
    }

    void TrailCapture::appendLineSample(size_t index, LineSample sample, size_t length)
    {
        auto &trail = (*m_lineTrails)[index];
        auto const &point = sample.position;
        auto last = trail.empty() ? nullptr : &trail.back();
        if (!point)
        {
            if (last && last->position)
                trail.push_back(sample);
        }
        else if (last && last->position && point->x == last->position->x && point->y == last->position->y)
        {
            // A tick landing on an input vertex makes it a regular sample.
            if (!sample.extraClickSample)
                last->extraClickSample = false;
        }
        else
        {
            if (m_breakLineOnResume[index] && last && last->position)
                trail.push_back({std::nullopt});
            trail.push_back(sample);
        }
        m_breakLineOnResume[index] = false;
        trail.erase(trail.begin(), trailWindowStart(trail, length));
    }

    void TrailCapture::recordLineTick(PlayerObject *player1, PlayerObject *player2, size_t length)
    {
        if (!m_lineEnabled)
            return;

        // A missing player breaks the path when leaving dual mode.
        auto tick = [](PlayerObject *player) -> LineSample
        {
            if (!player)
                return {std::nullopt};
            return {player->getPosition()};
        };
        appendLineSample(0, tick(player1), length);
        appendLineSample(1, tick(player2), length);
    }

    void TrailCapture::setEffects(TrailEffects effects)
    {
        // Revoke old effects once at disable time, so re-enabling only affects
        // new samples. Keep the shared geometry and click colors intact.
        if ((m_effects.fill && !effects.fill) || (m_effects.fade && !effects.fade))
        {
            for (auto *trail : {&m_player1Trail, &m_player2Trail})
                for (auto &state : trail->states)
                {
                    state.effects.fill &= effects.fill;
                    state.effects.fade &= effects.fade;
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
                                       double gameTime, double stepSeconds, bool forceSingle,
                                       CollisionRotation const &rotation)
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
                           player->getObjectRect(0.25f, 0.25f),
                           rotation.angle ? *rotation.angle : player->getRotation(),
                           click, currentGameMode(player), player->m_vehicleSize, false, m_effects, false,
                           time(), {}, false, rotation.corners};
        current.effects.lineMarker &= changed;
        if (current.effects.lineMarker)
            current.linePosition = player->getPosition();

        auto appendSample = [&](TrailState sample)
        {
            sample.followsClick = forceSingle && !trail.states.empty() && trail.states.back().betweenFrame &&
                                  sample.click != TrailState::Click::Press && sample.click != TrailState::Click::Release;
            trail.states.push_back(sample);
        };
        auto rate = static_cast<std::uint16_t>(std::clamp(captureRate, 1, 240));
        if (!std::isfinite(gameTime))
            return;
        // The game already advanced one physics step before this callback.
        if (!trail.previousTickState || trail.lastCaptureRate != rate ||
            gameTime < trail.lastGameTime - kTimeEpsilon)
        {
            trail.timeOrigin = gameTime - (std::isfinite(stepSeconds) ? std::max(0.0, stepSeconds) : 0.0);
            appendSample(current);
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
                appendSample(sample);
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
                              SampleOptions const &options, CollisionRotation const &rotation)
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

        auto edge = click == TrailState::Click::Press || click == TrailState::Click::Release;
        auto followsClick = settings.forceSingle && !options.betweenFrame && !edge &&
                            !trail.states.empty() && trail.states.back().betweenFrame;
        if (followsClick)
            trail.states.back().extraClickSample = true;

        auto effects = m_effects;
        effects.lineMarker &= edge;
        trail.states.push_back({player->getObjectRect(player->m_vehicleSize, player->m_vehicleSize),
                                player->getObjectRect(0.25f, 0.25f),
                                rotation.angle ? *rotation.angle : player->getRotation(),
                                click,
                                currentGameMode(player),
                                player->m_vehicleSize,
                                options.betweenFrame, effects, options.betweenFrame && !settings.onlyClickRelease,
                                time(), {}, followsClick, rotation.corners});
        if (effects.lineMarker)
            trail.states.back().linePosition = player->getPosition();
    }

    void TrailCapture::captureEdge(bool isPlayer1, PlayerObject *player1, PlayerObject *player2,
                                   trailsettings::CaptureSettings const &settings,
                                   TrailState::Click buttonEdge)
    {
        if (!settings.trailEnabled)
            return;
        auto *player = isPlayer1 ? player1 : player2;
        auto &trail = isPlayer1 ? m_player1Trail : m_player2Trail;
        auto before = trail.states.size();
        record(player, trail, settings,
               {.sampleThisTick = false, .betweenFrame = true, .buttonEdge = buttonEdge});
        // A direction change can occur between tick endpoints. Route the stroke
        // through the exact marker without consuming another tick of history.
        if (m_lineEnabled && trail.states.size() != before && trail.states.back().effects.lineMarker)
            appendLineSample(isPlayer1 ? 0 : 1, {trail.states.back().linePosition, true}, settings.length);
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
        // Preserve mode priority when multiple flags are set during a transition.
        if (player->m_isShip || player->m_isBall || player->m_isBird)
            return GameMode::Normal;
        if (player->m_isDart)
            return GameMode::Wave;
        if (!player->m_isRobot && player->m_isSpider)
            return GameMode::Spider;
        return GameMode::Normal;
    }
}
