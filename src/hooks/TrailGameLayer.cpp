#include <Geode/modify/GJBaseGameLayer.hpp>

#include "../collision/CollisionOverlay.hpp"
#include "../TrailNode.hpp"
#include <algorithm>
#include <utility>

using namespace geode::prelude;
using namespace hitboxtrail;

namespace
{
    bool touchingMultiActivateOrb(PlayerObject *player)
    {
        if (!player || !player->m_touchingRings)
            return false;
        auto rings = player->m_touchingRings;
        for (unsigned int i = 0; i < rings->count(); ++i)
        {
            auto ring = typeinfo_cast<RingObject *>(rings->objectAtIndex(i));
            if (ring && ring->m_isMultiActivate)
                return true;
        }
        return false;
    }
}

class $modify(TrailGameLayer, GJBaseGameLayer)
{
    struct CollisionPass
    {
        PlayerObject *player;
        bool allowDamageHighlights;
        bool collectedObjects = false;
        bool deathRequested = false;
    };

    struct Fields
    {
        TrailNode *trail = nullptr;
        Ref<CollisionOverlayNode> collisionOverlay;
        bool reachedTickEnd = false;
        CollisionPass *collisionPass = nullptr;
    };

    static void onModify(auto &self)
    {
        (void)self.setHookPriorityPre("GJBaseGameLayer::checkCollisions", Priority::EarlyPre);
    }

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
        auto jump = button == static_cast<int>(PlayerButton::Jump);
        auto targetPlayer1 = isPlayer1 || !m_gameState.m_isDualMode;
        auto target = targetPlayer1 ? m_player1 : m_player2;
        auto onMultiActivateOrb = jump && touchingMultiActivateOrb(target);
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
        if (m_fields->trail && jump)
        {
            auto orbAfter = touchingMultiActivateOrb(target);
            auto buttonEdge = onMultiActivateOrb || orbAfter
                                  ? (down ? TrailState::Click::Press : TrailState::Click::Release)
                                  : TrailState::Click::None;
            // In single-player mode, P2 keybinds still change player 1's jump state.
            m_fields->trail->captureButtonEdge(targetPlayer1, m_player1, m_player2, m_gameState.m_totalTime, buttonEdge);
            if (m_gameState.m_isDualMode)
                m_fields->trail->captureButtonEdge(!isPlayer1, m_player1, m_player2, m_gameState.m_totalTime);
        }
    }
    int checkCollisions(PlayerObject *player, float dt, bool ignoreDamage)
    {
        auto realPlayer = player && !player->m_isDead && (player == m_player1 || player == m_player2);
        auto overlay = realPlayer ? m_fields->collisionOverlay.data() : nullptr;
        // The editor can disable damage while still running a real playtest.
        auto editorPlaytest = m_isEditor && m_playbackMode == PlaybackMode::Playing;
        CollisionPass pass{overlay ? player : nullptr, !ignoreDamage || editorPlaytest};
        auto previous = std::exchange(m_fields->collisionPass, &pass);
        if (overlay)
            overlay->beginLiveFrame(player);

        auto result = GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);

        // A destroy request already captured the pose before the death response.
        if (realPlayer && !pass.deathRequested && m_fields->trail)
            m_fields->trail->rememberRotation(this, player);

        // The game's lethal hit result is independent of the death callback.
        // Bounds checks can return it before replacing the previous hazard list.
        auto checkHazardResult = overlay && pass.allowDamageHighlights && result == 1 &&
                                 pass.collectedObjects && !player->m_isDead;
        if (checkHazardResult)
            overlay->recordIgnoredHazard(this, player);
        // Noclip can consume destroyPlayer without setting m_isDead.
        auto lethal = overlay && (pass.deathRequested || player->m_isDead ||
                                  (pass.allowDamageHighlights && result == 1));
        if (lethal)
            overlay->discardLiveContacts(player);
        m_fields->collisionPass = previous;
        return result;
    }
    void collisionCheckObjects(PlayerObject *player, std::vector<GameObject *> *objects,
                               int objectCount, float dt)
    {
        auto pass = m_fields->collisionPass;
        if (pass && pass->player && pass->player == player)
            pass->collectedObjects = true;

        // Sample contacts before the response moves the player, including damage-ignored substeps.
        if (auto overlay = m_fields->collisionOverlay.data(); overlay && objects && player &&
            (player == m_player1 || player == m_player2) &&
            (!pass || pass->player == player))
        {
            auto candidates = std::min(objects->size(), static_cast<size_t>(std::max(objectCount, 0)));
            for (size_t i = 0; i < candidates; ++i)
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
            if (m_fields->trail->capture(this, 0.0) && m_fields->collisionOverlay)
                m_fields->collisionOverlay->finishTick(this);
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
            // GD passes camera delta in 60 Hz units; m_totalTime uses seconds.
            if (m_fields->trail->capture(this, static_cast<double>(dt) / 60.0) && m_fields->collisionOverlay)
                m_fields->collisionOverlay->finishTick(this);
        }
    }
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
        m_fields->trail->setVisible(true);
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
        m_fields->collisionOverlay->removeFromParentAndCleanup(false);
        gameplayParent->addChild(m_fields->collisionOverlay, overlayZ);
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

    bool allowsDamageHighlight(GJBaseGameLayer *layer, PlayerObject *player)
    {
        auto pass = layer ? base_cast<TrailGameLayer *>(layer)->m_fields->collisionPass : nullptr;
        return !pass || pass->player != player || pass->allowDamageHighlights;
    }

    void noteDeathRequest(GJBaseGameLayer *layer, PlayerObject *player)
    {
        auto pass = base_cast<TrailGameLayer *>(layer)->m_fields->collisionPass;
        if (pass && pass->player == player)
        {
            pass->deathRequested = true;
            if (auto trail = getTrail(layer))
                trail->rememberRotation(layer, player);
        }
    }
}
