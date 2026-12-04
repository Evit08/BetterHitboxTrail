#pragma once

#include <Geode/Geode.hpp>
#include "trail/TrailTypes.hpp"
#include <optional>
#include <unordered_set>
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

    class CollisionOverlayNode : public cocos2d::CCDrawNode
    {
    public:
        using Polygon = std::vector<cocos2d::CCPoint>;
        struct Snapshot
        {
            Polygon collision;
            TrailState visualState;
            cocos2d::ccColor4F color;
            CollisionKind kind;
            bool slopeContact = false;
        };
        using SnapshotList = std::vector<Snapshot>;

        static CollisionOverlayNode *create();
        bool init() override;
        void update(float dt) override;

        void reset();
        void refreshSettings();
        SnapshotList snapshot() const;
        void restoreSnapshot(SnapshotList snapshots);
        void syncWithTrail(GJBaseGameLayer *layer);
        void beginLiveFrame(PlayerObject *player);
        void recordLive(GJBaseGameLayer *layer, PlayerObject *player, GameObject *object);
        void finishLiveFrame();
        bool recordFatal(GJBaseGameLayer *layer, PlayerObject *player, GameObject *object);
        void suppressImmuneSpawnSpike(GameObject *object);
        void refreshFatalSlope(PlayerObject *player, GameObject *object);
        void recordBlue(PlayerObject *player, GameObject *object, Polygon polygon);
        static Polygon blueOverlap(PlayerObject *player, GameObject *object);
        static Polygon slopeContact(PlayerObject *player, GameObject *object);

    private:
        struct Highlight
        {
            geode::WeakRef<PlayerObject> player;
            geode::WeakRef<GameObject> object;
            Polygon collision;
            TrailState visualState;
            cocos2d::ccColor4F color;
            CollisionKind kind;
            bool slopeContact = false;
        };

        void redraw();
        bool drawOutlineContact(Polygon const &collision, cocos2d::CCPoint outerStart,
                                cocos2d::CCPoint outerEnd, cocos2d::CCPoint innerStart,
                                cocos2d::CCPoint innerEnd, cocos2d::ccColor4F color);
        bool drawClippedContact(Polygon outline, Polygon const &collision,
                                cocos2d::ccColor4F color);
        void drawFlatTriangle(cocos2d::CCPoint a, cocos2d::CCPoint b,
                              cocos2d::CCPoint c, cocos2d::ccColor4F color);
        std::vector<Highlight> m_fatal;
        std::vector<Highlight> m_live;
        std::vector<Highlight> m_blue;
        SnapshotList m_carried;
        std::unordered_set<GameObject *> m_immuneSpawnSpikes;
    };

    CollisionOverlayNode *getCollisionOverlay(GJBaseGameLayer *layer);
    GameObject *activeSlopeCollision(PlayerObject *player);
    inline std::optional<CollisionOverlayNode::SnapshotList> s_collisionCarry;
}
