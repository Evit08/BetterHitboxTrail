#include <Geode/modify/PlayLayer.hpp>
#include <utility>

#include "../collision/CollisionOverlay.hpp"

using namespace geode::prelude;
using namespace hitboxtrail;

class $modify(CollisionPlayLayer, PlayLayer)
{
    static void onModify(auto &self)
    {
        // Observe the damage request before another hook can consume it.
        (void)self.setHookPriorityPre("PlayLayer::destroyPlayer", Priority::VeryEarlyPre);
    }

    void destroyPlayer(PlayerObject *player, GameObject *object)
    {
        auto overlay = player && !player->m_isDead && (player == m_player1 || player == m_player2)
                           ? getCollisionOverlay(this) : nullptr;
        auto source = object ? object : activeCollisionObject(player);
        if (overlay && (!source || source != m_anticheatSpike))
            noteDeathRequest(this, player);
        auto damage = overlay ? captureDamageOverlap(overlay, this, player, source) : DamageOverlap{};
        PlayLayer::destroyPlayer(player, object);
        if (overlay)
            overlay->recordOutcome(player, source, std::move(damage.sample), damage.outcome);
    }
};
