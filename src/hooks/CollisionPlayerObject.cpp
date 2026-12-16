#include <Geode/modify/PlayerObject.hpp>
#include <Geode/binding/GJBaseGameLayer.hpp>
#include <utility>

#include "../collision/CollisionOverlay.hpp"

using namespace geode::prelude;
using namespace hitboxtrail;

namespace
{
    struct ActiveCollisionScope
    {
        static thread_local ActiveCollisionScope *current;
        ActiveCollisionScope *previous = current;
        PlayerObject *player;
        GameObject *object;
        CollisionOverlayNode *slopeOverlay = nullptr;
        std::optional<cocos2d::CCPoint> rotationOrigin;
        std::optional<cocos2d::CCRect> flatFace;
        std::optional<CollisionOverlayNode::Snapshot> contact;
        bool damageReported = false;

        ActiveCollisionScope(PlayerObject *player, GameObject *object)
            : player(player), object(object)
        {
            if (auto parent = forPlayer(player))
                rotationOrigin = parent->rotationOrigin;
            current = this;
        }

        ~ActiveCollisionScope()
        {
            current = previous;
        }

        static ActiveCollisionScope *forPlayer(PlayerObject *player)
        {
            for (auto scope = current; scope; scope = scope->previous)
                if (scope->player == player && scope->object)
                    return scope;
            return nullptr;
        }

        std::optional<CollisionOverlayNode::Snapshot> captureSlopeContact(bool damage) const
        {
            return slopeOverlay->captureSlopeContact(player, object, flatFace, rotationOrigin, damage);
        }

        void recordSlopeOutcome(bool collided, bool damageDetected)
        {
            if (!slopeOverlay || damageReported || (!contact && !collided && !damageDetected))
                return;
            if (!contact || damageDetected)
                contact = captureSlopeContact(damageDetected);
            auto outcome = damageDetected ? CollisionOutcome::Damage : CollisionOutcome::Contact;
            slopeOverlay->recordOutcome(player, object, std::move(contact), outcome);
        }
    };

    thread_local ActiveCollisionScope *ActiveCollisionScope::current = nullptr;
}

namespace hitboxtrail
{
    GameObject *activeCollisionObject(PlayerObject *player)
    {
        auto scope = ActiveCollisionScope::forPlayer(player);
        return scope ? scope->object : nullptr;
    }

    DamageOverlap captureDamageOverlap(
        CollisionOverlayNode *overlay, GJBaseGameLayer *layer, PlayerObject *player, GameObject *object)
    {
        if (auto scope = ActiveCollisionScope::forPlayer(player);
            scope && scope->object == object && scope->slopeOverlay)
        {
            scope->damageReported = true;
            return {scope->captureSlopeContact(true), CollisionOutcome::DeathRequest};
        }
        auto sample = overlay->captureOverlap(layer, player, object);
        if (usesSolidHitbox(object) && !allowsDamageHighlight(layer, player))
        {
            // The response can move the player before destroyPlayer. Consume the
            // pre-response sample so collidedWithObject cannot overwrite this hit.
            for (auto scope = ActiveCollisionScope::current; scope; scope = scope->previous)
            {
                if (scope->player != player || scope->object != object || !scope->contact)
                    continue;
                if (!sample)
                    sample = std::move(scope->contact);
                scope->contact.reset();
                break;
            }
            return {std::move(sample), CollisionOutcome::DeathRequest};
        }
        return {std::move(sample)};
    }
}

class $modify(CollisionPlayerObject, PlayerObject)
{
    bool collidedWithObject(float dt, GameObject *object, cocos2d::CCRect rect, bool skipCheck)
    {
        // The collision response moves the player, so capture the overlap first.
        auto layer = GJBaseGameLayer::get();
        auto overlay = layer && !m_isDead && (this == layer->m_player1 || this == layer->m_player2)
                           ? getCollisionOverlay(layer) : nullptr;
        ActiveCollisionScope active(this, object);
        if (overlay)
            active.contact = overlay->captureOverlap(layer, this, object);
        auto hadDamage = m_maybeIsColliding;
        auto collided = PlayerObject::collidedWithObject(dt, object, rect, skipCheck);
        auto damageDetected = !hadDamage && m_maybeIsColliding;
        auto confirmed = collided || m_isDead || damageDetected;
        if (active.contact && confirmed)
        {
            auto outcome = damageDetected ? CollisionOutcome::Damage : CollisionOutcome::Contact;
            overlay->recordOutcome(this, object, std::move(active.contact), outcome);
        }
        return collided;
    }

    void collidedWithSlopeInternal(float dt, GameObject *object, bool forced)
    {
        auto layer = GJBaseGameLayer::get();
        // Fatal slope collisions call destroyPlayer with a null object before
        // m_currentSlope is assigned. Preserve the object for that callback.
        ActiveCollisionScope active(this, object);
        if (layer && !m_isDead && (this == layer->m_player1 || this == layer->m_player2))
            active.slopeOverlay = getCollisionOverlay(layer);
        auto hadDamage = m_maybeIsColliding;
        PlayerObject::collidedWithSlopeInternal(dt, object, forced);
        active.recordSlopeOutcome(false, !hadDamage && m_maybeIsColliding);
    }

    bool collidedWithObjectInternal(float dt, GameObject *object, cocos2d::CCRect rect, bool skipCheck)
    {
        auto slope = ActiveCollisionScope::forPlayer(this);
        if (!slope || !slope->slopeOverlay || slope->object != object)
            return PlayerObject::collidedWithObjectInternal(dt, object, rect, skipCheck);

        // The slope precheck supplies the actual rectangle for its flat face.
        ActiveCollisionScope active(this, object);
        active.slopeOverlay = slope->slopeOverlay;
        active.flatFace = rect;
        auto hadDamage = m_maybeIsColliding;
        auto collided = PlayerObject::collidedWithObjectInternal(dt, object, rect, skipCheck);
        auto damageDetected = !hadDamage && m_maybeIsColliding;
        active.recordSlopeOutcome(collided, damageDetected);
        slope->damageReported |= active.damageReported || damageDetected;
        return collided;
    }

    void setPosition(cocos2d::CCPoint const &position)
    {
        // Capture the original position when the engine commits a slope snap.
        if (auto scope = ActiveCollisionScope::forPlayer(this);
            scope && scope->slopeOverlay && !scope->damageReported && !scope->contact)
            scope->contact = scope->captureSlopeContact(false);
        PlayerObject::setPosition(position);
    }

    bool handleRotatedCollisionInternal(float dt, GameObject *object, cocos2d::CCRect rect,
                                        bool skipCheck, bool skipPre, bool slope)
    {
        ActiveCollisionScope active(this, object);
        if (slope)
            active.rotationOrigin = getPosition();
        return PlayerObject::handleRotatedCollisionInternal(dt, object, rect, skipCheck, skipPre, slope);
    }
};
