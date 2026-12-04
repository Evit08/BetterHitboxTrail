#include <Geode/modify/PlayLayer.hpp>

#include "../CollisionOverlay.hpp"

using namespace geode::prelude;
using namespace hitboxtrail;

class $modify(CollisionPlayLayer, PlayLayer)
{
    void destroyPlayer(PlayerObject *player, GameObject *object)
    {
        auto wasDead = player && player->m_isDead;
        auto slope = object && object->m_objectType == GameObjectType::Slope
                         ? object : (object ? nullptr : activeSlopeCollision(player));
        if (!slope)
            if (auto overlay = getCollisionOverlay(this))
                overlay->recordFatal(this, player, object);
        if (slope && player && !wasDead)
            if (auto overlay = getCollisionOverlay(this))
                overlay->recordFatal(this, player, slope);
        PlayLayer::destroyPlayer(player, object);
        if (player && !wasDead && !player->m_isDead)
            if (auto overlay = getCollisionOverlay(this))
                overlay->suppressImmuneSpawnSpike(slope ? slope : object);
    }
};
