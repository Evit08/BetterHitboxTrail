#include "TrailNode.hpp"
#include "ModDetection.hpp"
#include "TpsSync.hpp"
#include <algorithm>
#include <cstdlib>

using namespace geode::prelude;

namespace hitboxtrail
{
    TrailNode *TrailNode::create()
    {
        auto node = new TrailNode;
        if (node && node->init())
        {
            node->autorelease();
            return node;
        }
        CC_SAFE_DELETE(node);
        return nullptr;
    }

    bool TrailNode::init()
    {
        if (!CCDrawNode::init())
            return false;
        setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        setVisible(false);
        invalidateRenderSettings();
        return true;
    }

    void TrailNode::resetTrails()
    {
        m_capture.reset();
        m_viewingCarriedTrail = false;
        m_wasDead = false;
        m_recordedDeathFrame = false;
        m_lastLineTickTime.reset();
        ModDetection::refresh();
        setDrawing(nullptr, false);
        constexpr unsigned int kInitialCapacity = 512; // reset buffer
        if (m_uBufferCapacity > kInitialCapacity)
        {
            auto buffer = static_cast<cocos2d::ccV2F_C4B_T2F *>(
                std::realloc(m_pBuffer, kInitialCapacity * sizeof(cocos2d::ccV2F_C4B_T2F)));
            if (buffer)
            {
                m_pBuffer = buffer;
                m_uBufferCapacity = kInitialCapacity;
            }
        }
    }

    bool TrailNode::capture(GJBaseGameLayer *layer, double stepSeconds)
    {
        if (auto editor = typeinfo_cast<LevelEditorLayer *>(layer);
            editor && editor->m_playbackMode != PlaybackMode::Playing)
            return false;

        m_viewingCarriedTrail = false;
        auto gameTime = layer->m_gameState.m_totalTime;
        // Keep aging even on ticks that do not produce a sample. Freeze at death;
        // settings refreshes and editor copies reuse this same clock value.
        if (!m_recordedDeathFrame)
            m_capture.advanceTime(gameTime);
        auto captureSettings = m_settings.cachedCaptureSettings();
        auto captureRate = tpssync::current(layer->m_isEditor);
        if (!captureSettings.trailEnabled)
        {
            m_capture.suspendTimedSampling();
            setDrawing(layer, false);
            return false;
        }

        auto p1Dead = layer->m_player1 && layer->m_player1->m_isDead;
        auto p2Dead = layer->m_player2 && layer->m_player2->m_isDead;
        if ((p1Dead || p2Dead) && m_recordedDeathFrame)
            return false;
        auto length = captureSettings.length;
        if (m_capture.lineTrails())
        {
            // A frame-step pause can still invoke the capture hook without a physics tick.
            if (!p1Dead && !p2Dead && m_lastLineTickTime == gameTime)
                return false;
            m_lastLineTickTime = gameTime;
            auto player2 = layer->m_gameState.m_isDualMode ? layer->m_player2 : nullptr;
            m_capture.recordLineTick(layer->m_player1, player2, length);
        }
        if (p1Dead || p2Dead)
        {
            // Save the final position once, then keep that frozen trail visible after death.
            m_wasDead = true;
            m_capture.record(layer->m_player1, m_capture.player1(), captureSettings, {.allowDead = true});
            if (layer->m_player2 && layer->m_player2->isRunning())
                m_capture.record(layer->m_player2, m_capture.player2(), captureSettings, {.allowDead = true});
            m_capture.trimToMax(length);
            m_recordedDeathFrame = true;
            ModDetection::refresh();
            setDrawing(layer, shouldShowTrail());
            return true;
        }

        m_wasDead = false;
        m_recordedDeathFrame = false;

        if (captureSettings.onlyClickRelease)
        {
            m_capture.suspendTimedSampling();
            m_capture.record(layer->m_player1, m_capture.player1(), captureSettings,
                             {.sampleThisTick = captureSettings.forceSingle});
            if (layer->m_player2 && layer->m_player2->isRunning())
                m_capture.record(layer->m_player2, m_capture.player2(), captureSettings,
                                 {.sampleThisTick = captureSettings.forceSingle});
        }
        else if (captureRate >= 240)
        {
            m_capture.suspendTimedSampling();
            m_capture.record(layer->m_player1, m_capture.player1(), captureSettings, {});
            if (layer->m_player2 && layer->m_player2->isRunning())
                m_capture.record(layer->m_player2, m_capture.player2(), captureSettings, {});
        }
        else
        {
            m_capture.recordTimedTick(layer->m_player1, m_capture.player1(), captureRate,
                                      gameTime, stepSeconds);
            if (layer->m_player2 && layer->m_player2->isRunning())
                m_capture.recordTimedTick(layer->m_player2, m_capture.player2(), captureRate,
                                          gameTime, stepSeconds);
        }

        m_capture.trimToMax(length);
        setDrawing(layer, shouldShowTrail());
        return true;
    }

    void TrailNode::refreshDrawing(GJBaseGameLayer *layer)
    {
        auto const &captureSettings = m_settings.cachedCaptureSettings();
        if (!captureSettings.trailEnabled)
        {
            setDrawing(layer, false);
            return;
        }
        if (m_viewingCarriedTrail)
        {
            setDrawing(layer, true);
            return;
        }
        setDrawing(layer, shouldShowTrail());
    }

    void TrailNode::refreshModVisibility(GJBaseGameLayer *layer)
    {
        auto const &settings = m_settings.cachedCaptureSettings();
        if (!settings.trailEnabled || !settings.modDetection || settings.alwaysShow ||
            (m_wasDead && settings.showOnDeath) || m_viewingCarriedTrail ||
            (!m_capture.lineTrails() && m_capture.player1().states.empty() && m_capture.player2().states.empty()))
            return;

        ModDetection::refresh();
        auto show = shouldShowTrail();
        if (show != m_showingTrail)
            setDrawing(layer, show);
    }

    void TrailNode::invalidateRenderSettings()
    {
        m_settings.invalidate();
        auto const &settings = m_settings.cachedRenderSettings();
        auto lineEnabled = settings.lineTrail && m_settings.cachedCaptureSettings().trailEnabled;
        if (!lineEnabled)
            m_lastLineTickTime.reset();
        m_capture.setEffects({settings.fillOn, settings.fadeWithAge, lineEnabled});
        m_capture.setLineTrailEnabled(lineEnabled);
    }

    void TrailNode::captureButtonEdge(bool isPlayer1, PlayerObject *player1, PlayerObject *player2,
                                      double gameTime, TrailState::Click buttonEdge)
    {
        if (!m_recordedDeathFrame)
            m_capture.advanceTime(gameTime);
        auto const &settings = m_settings.cachedCaptureSettings();
        m_capture.captureEdge(isPlayer1, player1, player2, settings, buttonEdge);
    }

    std::optional<TrailState::Click> TrailNode::latestClick(GJBaseGameLayer *layer, PlayerObject *player) const
    {
        if (!layer || !player)
            return std::nullopt;
        auto const *trail = player == layer->m_player1 ? &m_capture.player1()
                            : player == layer->m_player2 ? &m_capture.player2()
                                                         : nullptr;
        if (!trail || trail->states.empty())
            return std::nullopt;
        return trail->states.back().click;
    }

    std::array<std::optional<double>, 2> TrailNode::oldestLimitedSampleTimes()
    {
        auto const &settings = m_settings.cachedCaptureSettings();
        if (settings.noLimit)
            return {};
        auto oldest = [length = settings.length](auto const &states) -> std::optional<double>
        {
            auto first = trailWindowStart(states, length);
            if (first == states.end())
                return std::nullopt;
            return first->capturedAt;
        };
        return {oldest(m_capture.player1().states), oldest(m_capture.player2().states)};
    }

    std::optional<cocos2d::CCRect> TrailNode::visibleRect(GJBaseGameLayer *layer)
    {
        // While editing or paused, retain the full drawing so panning the
        // editor camera can reveal older samples without rebuilding each frame.
        if (auto editor = typeinfo_cast<LevelEditorLayer *>(layer);
            editor && editor->m_playbackMode != PlaybackMode::Playing)
            return std::nullopt;
        auto window = cocos2d::CCDirector::get()->getWinSize();
        auto side = std::max(window.width, window.height) / layer->m_gameState.m_cameraZoom;
        auto outer = side * 0.4f;
        auto camera = layer->m_gameState.m_cameraPosition;
        return cocos2d::CCRect(camera.x - outer, camera.y - outer, side + outer * 2.f, side + outer * 2.f);
    }

    void TrailNode::setDrawing(GJBaseGameLayer *layer, bool show)
    {
        m_showingTrail = show;
        clear();
        if (!show)
            return;

        auto const &settings = m_settings.cachedRenderSettings();
        std::optional<cocos2d::CCRect> visible;
        auto const &captureSettings = m_settings.cachedCaptureSettings();
        auto const &player1 = m_capture.player1().states;
        auto const &player2 = m_capture.player2().states;
        auto now = m_capture.time();
        auto lines = m_capture.lineTrails();
        auto length = captureSettings.length;
        if (layer && (lines || captureSettings.noLimit))
            visible = visibleRect(layer);
        if (lines && !settings.onlyClickRelease)
        {
            auto const &releaseCenters = m_renderer.lineReleaseCenters(player1, player2, settings, visible, length);
            for (auto const &trail : *lines)
                drawLineTrail(trail, length, visible, settings.masterThick, settings.lineCol, releaseCenters);
        }
        m_renderer.drawTrail(player1, player2, settings, visible, now,
                             [this](auto a, auto b, auto c, auto col)
                             { drawFlatTriangle(a, b, c, col); }, length);
    }

    void TrailNode::drawLineTrail(trailcapture::LineTrail const &trail, size_t length,
                                  std::optional<cocos2d::CCRect> const &visible, float thickness, cocos2d::ccColor4F color,
                                  std::span<cocos2d::CCPoint const> releaseCenters)
    {
        using trailrenderer::TrailRenderer;
        auto radius = thickness * 0.75f;
        // Include the stroke radius so the rounded ends stay outside the hole.
        auto cutoutRadius = thickness * (TrailRenderer::kLineMarkerRadius - TrailRenderer::kReleaseThickness) + radius;
        std::vector<std::pair<double, double>> cuts;
        auto start = trail.size() - std::min(trail.size(), length);
        for (size_t i = start + 1; i < trail.size(); ++i)
        {
            auto const &from = trail[i - 1];
            auto const &to = trail[i];
            if (!from || !to || (from->x == to->x && from->y == to->y))
                continue;
            if (visible && (std::max(from->x, to->x) + radius < visible->getMinX() ||
                            std::min(from->x, to->x) - radius > visible->getMaxX() ||
                            std::max(from->y, to->y) + radius < visible->getMinY() ||
                            std::min(from->y, to->y) - radius > visible->getMaxY()))
                continue;
            if (releaseCenters.empty())
                drawSegment(*from, *to, radius, color);
            else
                trailgeometry::drawOutsideCircles(*from, *to, cutoutRadius, releaseCenters, cuts,
                                                 [&](auto a, auto b)
                {
                    if (a.x != b.x || a.y != b.y)
                        drawSegment(a, b, radius, color);
                });
        }
    }

    bool TrailNode::shouldShowTrail()
    {
        auto const &settings = m_settings.cachedCaptureSettings();
        return settings.alwaysShow || (m_wasDead && settings.showOnDeath) ||
               (settings.modDetection && ModDetection::enabled());
    }

    void TrailNode::drawFlatTriangle(cocos2d::CCPoint const &a, cocos2d::CCPoint const &b,
                                     cocos2d::CCPoint const &c, cocos2d::ccColor4F color)
    {
        if (color.a <= 0.f)
            return;
        constexpr unsigned int kVertexCount = 3;
        if (m_nBufferCount + kVertexCount > m_uBufferCapacity)
        {
            auto newCapacity = m_uBufferCapacity + std::max(m_uBufferCapacity, kVertexCount);
            auto newBuffer = static_cast<cocos2d::ccV2F_C4B_T2F *>(
                std::realloc(m_pBuffer, newCapacity * sizeof(cocos2d::ccV2F_C4B_T2F)));
            if (!newBuffer)
                return;
            m_pBuffer = newBuffer;
            m_uBufferCapacity = newCapacity;
        }

        auto vertexColor = cocos2d::ccc4BFromccc4F(color);
        auto makeVertex = [&](cocos2d::CCPoint point)
        {
            return cocos2d::ccV2F_C4B_T2F{{point.x, point.y}, vertexColor, {0.f, 0.f}};
        };
        auto triangles = reinterpret_cast<cocos2d::ccV2F_C4B_T2F_Triangle *>(m_pBuffer + m_nBufferCount);
        triangles[0] = {makeVertex(a), makeVertex(b), makeVertex(c)};
        m_nBufferCount += kVertexCount;
        m_bDirty = true;
    }
}
