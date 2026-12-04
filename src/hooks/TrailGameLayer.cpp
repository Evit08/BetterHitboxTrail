#include <Geode/modify/GJBaseGameLayer.hpp>

#include "../CollisionOverlay.hpp"
#include "../TrailNode.hpp"
#include <algorithm>

using namespace geode::prelude;
using namespace hitboxtrail;

class $modify(TrailGameLayer, GJBaseGameLayer)
{
    struct Fields
    {
        TrailNode *trail = nullptr;
        CollisionOverlayNode *collisionOverlay = nullptr;
        bool reachedTickEnd = false;
    };

    bool init()
    {
        if (!GJBaseGameLayer::init())
            return false;
        m_fields->trail = TrailNode::create();
        if (m_fields->trail)
        {
            m_fields->trail->setID("hitbox-trail"_spr);
            m_fields->trail->setZOrder(m_uiLayer->getZOrder() - 1);
            insertBefore(m_fields->trail, m_uiLayer);
            attachTrail();
        }
        m_fields->collisionOverlay = CollisionOverlayNode::create();
        if (m_fields->collisionOverlay)
        {
            m_fields->collisionOverlay->setID("collision-hitbox-overlay"_spr);
            attachCollisionOverlay();
        }
        return true;
    }
    // Capture the exact click point of the CBF.
    void handleButton(bool down, int button, bool isPlayer1)
    {
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (m_fields->trail && button == static_cast<int>(PlayerButton::Jump))
        {
            m_fields->trail->captureButtonEdge(isPlayer1, m_player1, m_player2);
            if (m_gameState.m_isDualMode)
                m_fields->trail->captureButtonEdge(!isPlayer1, m_player1, m_player2);
        }
    }
    float getModifiedDelta(float dt)
    {
        auto modified = GJBaseGameLayer::getModifiedDelta(dt);
        if (m_fields->trail)
            m_fields->trail->setLastTickDt(modified);
        return modified;
    }
    int checkCollisions(PlayerObject *player, float dt, bool ignoreDamage)
    {
        auto overlay = m_fields->collisionOverlay;
        if (overlay)
            overlay->beginLiveFrame(player);
        auto result = GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
        if (overlay)
            overlay->finishLiveFrame();
        return result;
    }
    void collisionCheckObjects(PlayerObject *player, std::vector<GameObject *> *objects,
                               int objectCount, float dt)
    {
        // Capture the intersection before GD's collision response moves the player.
        if (auto overlay = m_fields->collisionOverlay; overlay && objects && player)
        {
            auto count = std::min(objects->size(), static_cast<size_t>(std::max(objectCount, 0)));
            for (size_t i = 0; i < count; ++i)
                overlay->recordLive(this, player, (*objects)[i]);
        }
        GJBaseGameLayer::collisionCheckObjects(player, objects, objectCount, dt);
    }
    void checkRepellPlayer()
    {
        GJBaseGameLayer::checkRepellPlayer();
        attachTrail();
        attachCollisionOverlay();
        if (m_fields->trail && ((m_player1 && m_player1->m_isDead) || (m_player2 && m_player2->m_isDead)))
        {
            m_fields->reachedTickEnd = false;
            if (m_fields->collisionOverlay)
            {
                if (m_player1 && m_player1->m_isDead)
                    m_fields->collisionOverlay->beginLiveFrame(m_player1);
                if (m_player2 && m_player2->m_isDead)
                    m_fields->collisionOverlay->beginLiveFrame(m_player2);
            }
            m_fields->trail->capture(this);
            if (m_fields->collisionOverlay)
                m_fields->collisionOverlay->syncWithTrail(this);
            return;
        }
        m_fields->reachedTickEnd = true;
    }
    void updateCamera(float dt)
    {
        GJBaseGameLayer::updateCamera(dt);
        if (m_fields->reachedTickEnd && m_fields->trail)
        {
            m_fields->reachedTickEnd = false;
            m_fields->trail->capture(this);
            if (m_fields->collisionOverlay)
                m_fields->collisionOverlay->syncWithTrail(this);
        }
    }
    // Adapted from thesillydoggo.qolmod
    void resetLevelVariables()
    {
        GJBaseGameLayer::resetLevelVariables();
        if (!typeinfo_cast<LevelEditorLayer *>(this))
        {
            if (m_fields->trail)
                m_fields->trail->resetTrails();
            if (m_fields->collisionOverlay)
                m_fields->collisionOverlay->reset();
        }
    }

    void attachTrail()
    {
        if (!m_fields->trail || !m_debugDrawNode)
            return;
        auto gameplayParent = m_debugDrawNode->getParent();
        if (!gameplayParent || m_fields->trail->getParent() == gameplayParent)
            return;
        m_fields->trail->retain();
        m_fields->trail->removeFromParentAndCleanup(false);
        gameplayParent->addChild(m_fields->trail, m_debugDrawNode->getZOrder() - 1);
        m_fields->trail->release();
        m_fields->trail->setAttached(true);
    }

    void attachCollisionOverlay()
    {
        if (!m_fields->collisionOverlay || !m_debugDrawNode)
            return;
        auto gameplayParent = m_debugDrawNode->getParent();
        if (!gameplayParent)
            return;
        auto overlayZ = std::max(100000, m_debugDrawNode->getZOrder() + 1);
        if (m_fields->collisionOverlay->getParent() == gameplayParent)
        {
            if (m_fields->collisionOverlay->getZOrder() != overlayZ)
                m_fields->collisionOverlay->setZOrder(overlayZ);
            return;
        }
        m_fields->collisionOverlay->retain();
        m_fields->collisionOverlay->removeFromParentAndCleanup(false);
        gameplayParent->addChild(m_fields->collisionOverlay, overlayZ);
        m_fields->collisionOverlay->release();
    }
};

namespace hitboxtrail
{
    void restoreTrail(GJBaseGameLayer *layer)
    {
        if (!s_carry)
            return;
        auto self = base_cast<TrailGameLayer *>(layer);
        if (!self->m_fields->trail)
            return;
        self->attachTrail();
        self->m_fields->trail->copyFrom(s_carry.data());
        s_carry = nullptr;
    }

    TrailNode *getTrail(GJBaseGameLayer *layer)
    {
        if (!layer)
            return nullptr;
        return base_cast<TrailGameLayer *>(layer)->m_fields->trail;
    }

    CollisionOverlayNode *getCollisionOverlay(GJBaseGameLayer *layer)
    {
        if (!layer)
            return nullptr;
        return base_cast<TrailGameLayer *>(layer)->m_fields->collisionOverlay;
    }
}
