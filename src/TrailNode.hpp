#pragma once

#include <Geode/Geode.hpp>
#include "trail/TrailCapture.hpp"
#include "trail/TrailRenderer.hpp"
#include "trail/TrailMeshBuffer.hpp"
#include "trail/TrailSettings.hpp"
#include <array>
#include <span>

namespace hitboxtrail
{
    class TrailNode : public cocos2d::CCDrawNode
    {
    public:
        static TrailNode *create();
        bool init() override;
        void draw() override;

        void resetTrails();
        void rememberRotation(GJBaseGameLayer *layer, PlayerObject *player);
        bool capture(GJBaseGameLayer *layer, double stepSeconds);
        void refreshDrawing(GJBaseGameLayer *layer);
        void refreshModVisibility(GJBaseGameLayer *layer);
        void invalidateRenderSettings();
        void captureButtonEdge(bool isPlayer1, PlayerObject *player1, PlayerObject *player2,
                               double gameTime,
                               TrailState::Click buttonEdge = TrailState::Click::None);
        std::optional<TrailState::Click> latestClick(GJBaseGameLayer *layer, PlayerObject *player) const;
        std::array<std::optional<double>, 2> oldestLimitedSampleTimes();
        double captureTimeAt(double gameTime) const { return m_capture.timeAt(gameTime); }
        void copyFrom(TrailNode *other)
        {
            m_capture = other->m_capture;
            invalidateRenderSettings();
            setVisible(true);
            m_viewingCarriedTrail = true;
            refreshDrawing(nullptr);
        }

    private:
        static std::optional<cocos2d::CCRect> visibleRect(GJBaseGameLayer *layer);
        void setDrawing(GJBaseGameLayer *layer, bool show);
        void drawLineTrail(trailcapture::LineTrail const &trail, size_t length,
                           std::optional<cocos2d::CCRect> const &visible, float thickness, cocos2d::ccColor4F color,
                           std::span<cocos2d::CCPoint const> releaseCenters);
        bool shouldShowTrail();
#ifdef GEODE_IS_ANDROID
        void restoreBuffers(cocos2d::CCObject *sender);
#endif

        trailgeometry::TrailMesh m_mesh;
        trailgeometry::TrailMeshBuffer m_meshBuffer;
        trailcapture::TrailCapture m_capture;
        std::array<trailcapture::CollisionRotation, 2> m_collisionRotations{};
        trailsettings::TrailSettings m_settings;
        trailrenderer::TrailRenderer m_renderer;
        bool m_showingTrail = false;
        bool m_viewingCarriedTrail = false;
        bool m_recordedDeathFrame = false;
        std::optional<double> m_lastLineTickTime;
    };

    inline geode::Ref<TrailNode> s_carry;

    TrailNode *getTrail(GJBaseGameLayer *layer);
    void restoreTrail(GJBaseGameLayer *layer);
}
