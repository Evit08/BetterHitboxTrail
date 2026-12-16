#include <Geode/modify/LevelEditorLayer.hpp>

#include "../collision/CollisionOverlay.hpp"
#include "../TrailNode.hpp"
#include <algorithm>
#include <utility>

using namespace geode::prelude;
using namespace hitboxtrail;


class $modify(TrailEditorLayer, LevelEditorLayer)
{
    static void onModify(auto &self)
    {
        (void)self.setHookPriorityPre("LevelEditorLayer::playerTookDamage", Priority::VeryEarlyPre);
    }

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
        auto overlay = player && !player->m_isDead && (player == m_player1 || player == m_player2)
                           ? getCollisionOverlay(this) : nullptr;
        GameObject *source = nullptr;
        std::optional<CollisionOverlayNode::Snapshot> sample;
        if (overlay)
        {
            source = activeCollisionObject(player);
            if (source)
                sample = captureDamageOverlap(overlay, this, player, source).sample;
            else
            {
                auto findOverlap = [this, overlay, player, &source, &sample](auto const &objects, int count)
                {
                    auto size = std::min(objects.size(), static_cast<size_t>(std::max(count, 0)));
                    for (size_t i = 0; i < size; ++i)
                    {
                        auto *object = objects[i];
                        sample = overlay->captureOverlap(this, player, object);
                        if (sample)
                        {
                            source = object;
                            return true;
                        }
                    }
                    return false;
                };
                if (!findOverlap(m_hazardCollisionObjects, m_hazardCollisionObjectsCount) &&
                    !findOverlap(m_solidCollisionObjects, m_solidCollisionObjectsCount))
                {
                    source = player->m_collidedObject;
                    sample = overlay->captureOverlap(this, player, source);
                }
            }
        }
        LevelEditorLayer::playerTookDamage(player);
        if (overlay)
            overlay->recordOutcome(player, source, std::move(sample), CollisionOutcome::Damage);
    }
    void onPlaytest()
    {
        LevelEditorLayer::onPlaytest();
        if (auto trail = getTrail(this))
            trail->resetTrails();
        if (auto overlay = getCollisionOverlay(this))
            overlay->reset();
    }

    // Geode's iOS bindings lack addresses for the playtest pause and resume hooks.
#ifndef GEODE_IS_IOS
    void onPausePlaytest()
    {
        LevelEditorLayer::onPausePlaytest();
        if (auto trail = getTrail(this))
            trail->refreshDrawing(this);
    }
#endif

    void onStopPlaytest()
    {
        LevelEditorLayer::onStopPlaytest();
        // Culling only omitted vertices; the captured history is still intact.
        if (auto trail = getTrail(this))
            trail->refreshDrawing(this);
    }

#ifndef GEODE_IS_IOS
    void onResumePlaytest()
    {
        LevelEditorLayer::onResumePlaytest();
        if (auto trail = getTrail(this))
            trail->refreshDrawing(this);
    }
#endif
};
