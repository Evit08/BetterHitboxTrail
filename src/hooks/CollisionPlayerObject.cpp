#include <Geode/modify/PlayerObject.hpp>
#include <Geode/binding/GJBaseGameLayer.hpp>
#include <utility>

#include "../CollisionOverlay.hpp"

using namespace geode::prelude;
using namespace hitboxtrail;

namespace
{
    thread_local PlayerObject *s_slopePlayer = nullptr;
    thread_local GameObject *s_slopeObject = nullptr;

    struct ActiveSlopeScope
    {
        PlayerObject *previousPlayer = s_slopePlayer;
        GameObject *previousObject = s_slopeObject;

        ActiveSlopeScope(PlayerObject *player, GameObject *object)
        {
            s_slopePlayer = player;
            s_slopeObject = object;
        }

        ~ActiveSlopeScope()
        {
            s_slopePlayer = previousPlayer;
            s_slopeObject = previousObject;
        }
    };
}

namespace hitboxtrail
{
    GameObject *activeSlopeCollision(PlayerObject *player)
    {
        return player == s_slopePlayer ? s_slopeObject : nullptr;
    }
}

class $modify(CollisionPlayerObject, PlayerObject)
{
    bool collidedWithObject(float dt, GameObject *object, cocos2d::CCRect rect, bool skipCheck)
    {
        // The collision response moves the player, so capture the overlap first.
        auto layer = GJBaseGameLayer::get();
        auto overlay = layer && (this == layer->m_player1 || this == layer->m_player2)
                           ? getCollisionOverlay(layer) : nullptr;
        auto polygon = overlay ? CollisionOverlayNode::blueOverlap(this, object)
                               : CollisionOverlayNode::Polygon{};
        auto collided = PlayerObject::collidedWithObject(dt, object, rect, skipCheck);
        if (collided && overlay)
            overlay->recordBlue(this, object, std::move(polygon));
        return collided;
    }

    void collidedWithSlopeInternal(float dt, GameObject *object, bool forced)
    {
        // Fatal slope collisions call destroyPlayer with a null object before
        // m_currentSlope is assigned. Preserve the object for that callback.
        ActiveSlopeScope active(this, object);
        PlayerObject::collidedWithSlopeInternal(dt, object, forced);
        auto layer = GJBaseGameLayer::get();
        if (layer && (this == layer->m_player1 || this == layer->m_player2))
            if (auto overlay = getCollisionOverlay(layer))
                overlay->refreshFatalSlope(this, object);
    }

    bool handleRotatedCollisionInternal(float dt, GameObject *object, cocos2d::CCRect rect,
                                        bool skipCheck, bool skipPre, bool slope)
    {
        auto collided = PlayerObject::handleRotatedCollisionInternal(
            dt, object, rect, skipCheck, skipPre, slope);
        if (slope && object)
        {
            auto layer = GJBaseGameLayer::get();
            if (layer && (this == layer->m_player1 || this == layer->m_player2))
                if (auto overlay = getCollisionOverlay(layer))
                    overlay->refreshFatalSlope(this, object);
        }
        return collided;
    }
};
