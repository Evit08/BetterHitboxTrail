#include <Geode/modify/LevelEditorLayer.hpp>

#include "../CollisionOverlay.hpp"
#include "../TrailNode.hpp"
#include <algorithm>
#include <utility>

using namespace geode::prelude;
using namespace hitboxtrail;


//Adapted from thesillydoggo.qolmod
class $modify(TrailEditorLayer, LevelEditorLayer)
{
    void updateEditor(float dt)
    {
        LevelEditorLayer::updateEditor(dt);
        restoreTrail(this);
        if (s_collisionCarry)
        {
            if (auto overlay = getCollisionOverlay(this))
            {
                overlay->restoreSnapshot(std::move(*s_collisionCarry));
                s_collisionCarry.reset();
            }
        }
        // The editor can replace its debug draw node when playtesting starts.
        // Keep the overlap in the same world-space parent as the hitbox trail.
        if (auto overlay = getCollisionOverlay(this); overlay && m_debugDrawNode)
        {
            auto parent = m_debugDrawNode->getParent();
            auto overlayZ = std::max(100000, m_debugDrawNode->getZOrder() + 1);
            if (parent && overlay->getParent() != parent)
            {
                overlay->retain();
                overlay->removeFromParentAndCleanup(false);
                parent->addChild(overlay, overlayZ);
                overlay->release();
            }
            else if (parent && overlay->getZOrder() != overlayZ)
                overlay->setZOrder(overlayZ);
        }
    }

    void playerTookDamage(PlayerObject *player)
    {
        // Unlike PlayLayer::destroyPlayer, the editor damage callback has no
        // object argument. Its collision lists hold the nearby candidates.
        if (auto overlay = getCollisionOverlay(this); overlay && player)
        {
            if (auto slope = activeSlopeCollision(player))
            {
                overlay->recordFatal(this, player, slope);
                LevelEditorLayer::playerTookDamage(player);
                return;
            }
            auto recordFirstOverlap = [this, overlay, player](auto const &objects)
            {
                for (auto *object : objects)
                    if (overlay->recordFatal(this, player, object))
                        return true;
                return false;
            };
            if (!recordFirstOverlap(m_hazardCollisionObjects) &&
                !recordFirstOverlap(m_solidCollisionObjects))
                overlay->recordFatal(this, player, player->m_collidedObject);
        }
        LevelEditorLayer::playerTookDamage(player);
    }
    void onPlaytest()
    {
        LevelEditorLayer::onPlaytest();
        if (auto trail = getTrail(this))
            trail->resetTrails();
        if (auto overlay = getCollisionOverlay(this))
            overlay->reset();
    }
};
