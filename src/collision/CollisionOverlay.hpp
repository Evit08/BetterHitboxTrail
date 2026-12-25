#pragma once

#include <Geode/Geode.hpp>
#include "CollisionGeometry.hpp"
#include "../trail/TrailTypes.hpp"
#include <array>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace hitboxtrail
{
    enum class CollisionKind
    {
        Square,
        Blue,
        Circle,
        Rotation
    };

    enum class CollisionOutcome
    {
        Contact,
        Damage,
        DeathRequest
    };

    class CollisionOverlayNode : public cocos2d::CCDrawNode
    {
    public:
        using Polygon = collisiongeometry::Polygon;
        using PlayerTimes = std::array<std::optional<double>, 2>;
        struct Snapshot
        {
            Polygon collision;
            CollisionKind kind;
            TrailState::Click click = TrailState::Click::None;
            bool fatal = false;
            bool substepContact = false;
            PlayerTimes lastSeen{};
        };
        using SnapshotList = std::vector<Snapshot>;

        static CollisionOverlayNode *create();
        bool init() override;
        void visit() override;
        void draw() override;

        void reset();
        void refreshSettings();
        SnapshotList snapshot() const;
        void restoreSnapshot(SnapshotList snapshots);
        void syncWithTrail(GJBaseGameLayer *layer);
        void finishTick(GJBaseGameLayer *layer);
        void beginLiveFrame(PlayerObject *player);
        void discardLiveContacts(PlayerObject *player);
        void recordLive(GJBaseGameLayer *layer, PlayerObject *player, GameObject *object);
        void recordIgnoredHazard(GJBaseGameLayer *layer, PlayerObject *player);
        std::optional<Snapshot> captureOverlap(GJBaseGameLayer *layer, PlayerObject *player,
                                               GameObject *object, bool damagePass = true) const;
        std::optional<Snapshot> captureSlopeContact(PlayerObject *player, GameObject *object,
                                                    std::optional<cocos2d::CCRect> flatFace,
                                                    std::optional<cocos2d::CCPoint> rotationOrigin,
                                                    bool damage) const;
        void recordOutcome(PlayerObject *player, GameObject *object, std::optional<Snapshot> sample,
                           CollisionOutcome outcome = CollisionOutcome::Contact);

    private:
        struct Highlight : Snapshot
        {
            geode::WeakRef<PlayerObject> player;
            geode::WeakRef<GameObject> object;
            bool hazardCandidate = false;
        };

        void archive(Highlight const &highlight);
        void appendHistory(Snapshot snapshot);
        bool withinTrailWindow(Snapshot const &highlight) const;
        void updateTrailWindow(GJBaseGameLayer *layer);
        void redraw();
        PlayerTimes m_oldestSamples{};
        std::vector<Highlight> m_fatal;
        std::vector<Highlight> m_live;
        std::map<size_t, Snapshot> m_history;
        std::set<std::pair<double, size_t>> m_historyByX;
        size_t m_nextHistoryIndex = 0;
        double m_maxHistoryWidth = 0.0;
        bool m_dirty = false;
        bool m_trimPending = false;
        std::optional<cocos2d::CCRect> m_visibleRect;
    };

    struct DamageOverlap
    {
        std::optional<CollisionOverlayNode::Snapshot> sample;
        CollisionOutcome outcome = CollisionOutcome::Damage;
    };

    CollisionOverlayNode *getCollisionOverlay(GJBaseGameLayer *layer);
    bool usesSolidHitbox(GameObject const *object);
    bool allowsDamageHighlight(GJBaseGameLayer *layer, PlayerObject *player);
    void noteDeathRequest(GJBaseGameLayer *layer, PlayerObject *player);
    GameObject *activeCollisionObject(PlayerObject *player);
    DamageOverlap captureDamageOverlap(
        CollisionOverlayNode *overlay, GJBaseGameLayer *layer, PlayerObject *player, GameObject *object);
    inline std::optional<CollisionOverlayNode::SnapshotList> s_collisionCarry;
}
