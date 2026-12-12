#include "CollisionOverlay.hpp"

#include "TrailNode.hpp"
#include "trail/TrailGeometry.hpp"
#include "trail/TrailRenderer.hpp"
#include "trail/TrailSettings.hpp"

#include <Geode/binding/OBB2D.hpp>
#include <Geode/binding/LevelSettingsObject.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

using namespace geode::prelude;

namespace hitboxtrail
{
    namespace
    {
        using Point = cocos2d::CCPoint;
        using Polygon = CollisionOverlayNode::Polygon;

        constexpr float kAreaEpsilon = 0.0001f;
        constexpr float kContactSampleStep = 1.f;

        bool nearlySamePolygon(Polygon const &a, Polygon const &b)
        {
            return a.size() == b.size() &&
                   std::equal(a.begin(), a.end(), b.begin(), [](Point first, Point second)
                   { return std::abs(first.x - second.x) < kContactSampleStep &&
                            std::abs(first.y - second.y) < kContactSampleStep; });
        }

        cocos2d::CCRect polygonBounds(Polygon const &polygon)
        {
            auto minX = polygon.front().x, maxX = minX;
            auto minY = polygon.front().y, maxY = minY;
            for (auto point : polygon)
            {
                minX = std::min(minX, point.x);
                maxX = std::max(maxX, point.x);
                minY = std::min(minY, point.y);
                maxY = std::max(maxY, point.y);
            }
            return {minX, minY, maxX - minX, maxY - minY};
        }

        Point subtract(Point a, Point b)
        {
            return {a.x - b.x, a.y - b.y};
        }

        float cross(Point a, Point b)
        {
            return a.x * b.y - a.y * b.x;
        }

        float signedArea(Polygon const &polygon)
        {
            float twiceArea = 0.f;
            for (size_t i = 0; i < polygon.size(); ++i)
                twiceArea += cross(polygon[i], polygon[(i + 1) % polygon.size()]);
            return twiceArea * 0.5f;
        }

        Polygon rectPolygon(cocos2d::CCRect rect)
        {
            if (rect.size.width <= 0.f || rect.size.height <= 0.f)
                return {};
            return {{rect.getMinX(), rect.getMinY()},
                    {rect.getMaxX(), rect.getMinY()},
                    {rect.getMaxX(), rect.getMaxY()},
                    {rect.getMinX(), rect.getMaxY()}};
        }

        Polygon circlePolygon(Point center, float radius)
        {
            if (radius <= 0.f)
                return {};
            constexpr int segments = 48;
            Polygon polygon;
            polygon.reserve(segments);
            for (int i = 0; i < segments; ++i)
            {
                auto angle = 2.f * std::numbers::pi_v<float> * i / segments;
                polygon.push_back({center.x + radius * std::cos(angle),
                                   center.y + radius * std::sin(angle)});
            }
            return polygon;
        }

        Polygon orientedPolygon(OBB2D *box)
        {
            if (!box)
                return {};
            return {box->m_corners.begin(), box->m_corners.end()};
        }

        Polygon overlap(Polygon player, Polygon const &object);

        Polygon contactMarker(Point point)
        {
            constexpr float radius = 0.5f;
            return {{point.x, point.y - radius}, {point.x + radius, point.y},
                    {point.x, point.y + radius}, {point.x - radius, point.y}};
        }

        Polygon slopeContactPolygon(PlayerObject *player, GameObject *object,
                                    std::optional<cocos2d::CCRect> const &flatFace, bool damage)
        {
            auto playerPosition = player->getPosition();
            if (flatFace)
            {
                // collidedWithObjectInternal tests the 0.3-scale rectangle for
                // damage from a flat face, and the full rectangle for landing.
                auto playerRect = damage ? player->getObjectRect(0.3f, 0.3f) : player->getObjectRect();
                auto polygon = overlap(rectPolygon(playerRect), rectPolygon(*flatFace));
                if (!polygon.empty())
                    return polygon;
                return contactMarker({std::clamp(playerPosition.x, flatFace->getMinX(), flatFace->getMaxX()),
                                      std::clamp(playerPosition.y, flatFace->getMinY(), flatFace->getMaxY())});
            }

            auto rect = object->getObjectRect();
            if (rect.size.width <= 0.f || rect.size.height <= 0.f)
                return {};

            auto left = rect.getMinX(), right = rect.getMaxX();
            auto direction = object->m_slopeDirection;
            auto solidAbove = direction == 1 || direction == 3 || direction == 5 || direction == 6;
            auto flatY = solidAbove ? rect.getMaxY() : rect.getMinY();
            auto edgeY = [&](float x)
            {
#ifdef GEODE_IS_IOS
                // The iOS bindings do not expose slopeYPos. Reconstruct the diagonal
                // from the collision rectangle, including the engine's hazard offset.
                auto rise = (static_cast<double>(x) - left) * (rect.size.height / rect.size.width);
                auto height = object->m_slopeUphill ? rect.getMinY() + rise : rect.getMaxY() - rise;
                constexpr double hazardOffset = 4.0;
                if (object->m_slopeIsHazard)
                    height += solidAbove ? -hazardOffset : hazardOffset;
                auto y = static_cast<float>(height);
#else
                // The engine includes the hazard offset in the diagonal height.
                auto y = static_cast<float>(object->slopeYPos(x));
#endif
                return solidAbove ? std::min(y, flatY) : std::max(y, flatY);
            };
            auto polygon = overlap(rectPolygon(player->getObjectRect()),
                                   {{left, flatY}, {right, flatY}, {right, edgeY(right)}, {left, edgeY(left)}});
            if (!polygon.empty())
                return polygon;

            // A confirmed snap or damage event can have zero polygon overlap.
            auto contactX = std::clamp(playerPosition.x, left, right);
            return contactMarker({contactX, edgeY(contactX)});
        }

        GameMode playerMode(PlayerObject *player)
        {
            if (player->m_isDart)
                return GameMode::Wave;
            if (player->m_isSpider)
                return GameMode::Spider;
            return GameMode::Cube;
        }

        Point edgeIntersection(Point start, Point end, Point edgeStart, Point edgeEnd)
        {
            auto direction = subtract(end, start);
            auto edge = subtract(edgeEnd, edgeStart);
            auto denominator = cross(direction, edge);
            if (std::abs(denominator) < kAreaEpsilon)
                return end;
            auto ratio = cross(subtract(edgeStart, start), edge) / denominator;
            return {start.x + direction.x * ratio, start.y + direction.y * ratio};
        }

        // Both hitboxes are convex. Keep two buffers and reuse them across edges.
        void clipOverlap(Polygon &polygon, Polygon const &clip, Polygon &scratch)
        {
            auto edgeCount = clip.size();
            if (polygon.size() < 3 || edgeCount < 3)
            {
                polygon.clear();
                return;
            }
            auto clockwise = signedArea(clip) < 0.f;
            for (size_t i = 0; i < edgeCount && !polygon.empty(); ++i)
            {
                auto start = clockwise ? edgeCount - 1 - i : i;
                auto end = (start + (clockwise ? edgeCount - 1 : 1)) % edgeCount;
                auto edgeStart = clip[start];
                auto edgeEnd = clip[end];
                auto edge = subtract(edgeEnd, edgeStart);
                scratch.clear();
                auto previous = polygon.back();
                auto previousInside = cross(edge, subtract(previous, edgeStart)) >= -kAreaEpsilon;
                for (auto current : polygon)
                {
                    auto currentInside = cross(edge, subtract(current, edgeStart)) >= -kAreaEpsilon;
                    if (currentInside != previousInside)
                        scratch.push_back(edgeIntersection(previous, current, edgeStart, edgeEnd));
                    if (currentInside)
                        scratch.push_back(current);
                    previous = current;
                    previousInside = currentInside;
                }
                polygon.swap(scratch);
            }
            if (polygon.size() < 3 || std::abs(signedArea(polygon)) < kAreaEpsilon)
                polygon.clear();
        }

        // Clip the player's polygon to the object polygon.
        Polygon overlap(Polygon player, Polygon const &object)
        {
            Polygon scratch;
            clipOverlap(player, object, scratch);
            return player;
        }

        bool overlayEnabled()
        {
            return trailsettings::loadBool("hitbox-trail-enabled") &&
                   (trailsettings::loadBool("highlight-collisions") ||
                    trailsettings::loadBool("highlight-contacts"));
        }

        bool isRespawnSpike(GJBaseGameLayer const *layer, GameObject const *object)
        {
            return layer && object && object == layer->m_anticheatSpike;
        }

        std::optional<cocos2d::CCRect> overlayVisibleRect(GJBaseGameLayer *layer)
        {
            if (!layer || typeinfo_cast<LevelEditorLayer *>(layer) ||
                layer->m_gameState.m_cameraZoom <= 0.f)
                return std::nullopt;
            auto window = cocos2d::CCDirector::get()->getWinSize();
            auto side = std::max(window.width, window.height) / layer->m_gameState.m_cameraZoom;
            auto margin = side * 0.15f;
            auto camera = layer->m_gameState.m_cameraPosition;
            return cocos2d::CCRect(camera.x - margin, camera.y - margin,
                                   side + margin * 2.f, side + margin * 2.f);
        }

        cocos2d::ccColor4F colorFor(CollisionKind kind, TrailState::Click click, bool fatal,
                                   trailsettings::RenderSettings const &settings)
        {
            if (!settings.complementaryHighlightColor)
            {
                if (!fatal)
                    return settings.fixedHighlightContactCol;

                switch (kind)
                {
                case CollisionKind::Square:
                    return settings.fixedHighlightSquareCol;
                case CollisionKind::Blue:
                    return settings.fixedHighlightBlueCol;
                case CollisionKind::Circle:
                    return settings.fixedHighlightCircleCol;
                case CollisionKind::Rotation:
                    return settings.fixedHighlightRotationCol;
                default:
                    return {1.f, 1.f, 1.f, 1.f};
                }
            }

            cocos2d::ccColor4F base;
            switch (kind)
            {
            case CollisionKind::Square:
                base = settings.mainCol;
                break;
            case CollisionKind::Blue:
                base = settings.blueCol;
                break;
            case CollisionKind::Circle:
                base = settings.circleCol;
                break;
            case CollisionKind::Rotation:
                base = settings.rotCol;
                break;
            default:
                return {1.f, 1.f, 1.f, 1.f};
            }
            auto blueColors = kind != CollisionKind::Blue || settings.blueClicks;
            auto actual = trailrenderer::TrailRenderer::trailColor(
                click, base, settings.colorClicks && blueColors, settings, blueColors);
            return {1.f - actual.r, 1.f - actual.g, 1.f - actual.b, 1.f};
        }

        struct CollisionArea
        {
            Polygon polygon;
            CollisionKind kind;
        };

        bool touchesHazard(GJBaseGameLayer *layer, PlayerObject *player, GameObject *object,
                           cocos2d::CCRect const &playerRect)
        {
            if (!object || object->m_isGroupDisabled || object->m_isDisabled)
                return false;

            auto objectRect = object->getObjectRect();
            auto circular = object->m_objectRadius > 0.f;
            if (circular ? !layer->playerCircleCollision(player, object) : !playerRect.intersectsRect(objectRect))
                return false;

            auto fixedRadius = circular && layer->m_levelSettings &&
                               layer->m_levelSettings->m_fixRadiusCollision;
            if (!object->m_shouldUseOuterOb || fixedRadius)
                return true;
            auto playerBox = player->getOrientedBox();
            auto objectBox = object->getOrientedBox();
            return playerBox && objectBox && playerBox->overlaps1Way(objectBox) && objectBox->overlaps1Way(playerBox);
        }

        std::optional<CollisionArea> collisionArea(GJBaseGameLayer *layer,
                                                   PlayerObject *player, GameObject *object)
        {
            if (!layer)
                return std::nullopt;
            if (object->m_objectType == GameObjectType::Slope)
                return std::nullopt;

            auto playerRect = player->getObjectRect(player->m_vehicleSize, player->m_vehicleSize);
            CollisionArea area{{}, CollisionKind::Square};
            if (object->m_objectType == GameObjectType::Solid ||
                object->m_objectType == GameObjectType::Breakable)
            {
                area.kind = CollisionKind::Blue;
                auto miniRect = player->getObjectRect(0.25f, 0.25f);
                auto solidRect = trailgeometry::insetRect(miniRect, trailsettings::blueInsetFor(playerMode(player)));
                area.polygon = overlap(rectPolygon(solidRect), rectPolygon(object->getObjectRect()));
            }
            else if (object->m_objectRadius > 0.f)
            {
                auto fixedRadius = layer->m_levelSettings &&
                                   layer->m_levelSettings->m_fixRadiusCollision;
                area.kind = fixedRadius ? CollisionKind::Circle : CollisionKind::Square;
                auto center = Point{playerRect.getMidX(), playerRect.getMidY()};
                auto radius = std::min(playerRect.size.width, playerRect.size.height) * 0.5f;
                area.polygon = overlap(fixedRadius ? circlePolygon(center, radius) : rectPolygon(playerRect),
                                       circlePolygon(object->getPosition(), object->getObjectRadius()));
            }
            else if (object->m_shouldUseOuterOb)
            {
                area.kind = CollisionKind::Rotation;
                area.polygon = overlap(orientedPolygon(player->getOrientedBox()),
                                       orientedPolygon(object->getOrientedBox()));
                area.polygon = overlap(std::move(area.polygon), rectPolygon(playerRect));
            }
            else
            {
                area.polygon = overlap(rectPolygon(playerRect), rectPolygon(object->getObjectRect()));
            }
            if (area.polygon.empty())
                return std::nullopt;
            return area;
        }

        void drawFlatPolygon(CCDrawNode &node, Polygon const &polygon, cocos2d::ccColor4F color)
        {
            auto count = static_cast<unsigned int>((polygon.size() - 2) * 3);
            auto required = node.m_nBufferCount + count;
            if (required > node.m_uBufferCapacity)
            {
                auto capacity = std::max(required, node.m_uBufferCapacity * 2);
                auto buffer = static_cast<cocos2d::ccV2F_C4B_T2F *>(
                    std::realloc(node.m_pBuffer, capacity * sizeof(cocos2d::ccV2F_C4B_T2F)));
                if (!buffer)
                    return;
                node.m_pBuffer = buffer;
                node.m_uBufferCapacity = capacity;
            }
            auto vertexColor = cocos2d::ccc4BFromccc4F(color);
            auto vertex = [vertexColor](Point point)
            {
                return cocos2d::ccV2F_C4B_T2F{{point.x, point.y}, vertexColor, {0.f, 0.f}};
            };
            auto first = vertex(polygon.front());
            auto buffer = node.m_pBuffer + node.m_nBufferCount;
            for (size_t i = 1; i + 1 < polygon.size(); ++i)
            {
                *buffer++ = first;
                *buffer++ = vertex(polygon[i]);
                *buffer++ = vertex(polygon[i + 1]);
            }
            node.m_nBufferCount = required;
            node.m_bDirty = true;
        }
    }

    CollisionOverlayNode *CollisionOverlayNode::create()
    {
        auto node = new CollisionOverlayNode;
        if (node && node->init())
        {
            node->autorelease();
            return node;
        }
        CC_SAFE_DELETE(node);
        return nullptr;
    }

    bool CollisionOverlayNode::init()
    {
        if (!CCDrawNode::init())
            return false;
        setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        return true;
    }

    void CollisionOverlayNode::draw()
    {
        auto layer = GJBaseGameLayer::get();
        updateTrailWindow(layer);
        auto visible = overlayVisibleRect(layer);
        auto viewportChanged = visible.has_value() != m_visibleRect.has_value();
        if (visible && m_visibleRect)
            viewportChanged |= std::abs(visible->origin.x - m_visibleRect->origin.x) > 32.f ||
                               std::abs(visible->origin.y - m_visibleRect->origin.y) > 32.f ||
                               visible->size.width != m_visibleRect->size.width ||
                               visible->size.height != m_visibleRect->size.height;
        if (m_dirty || viewportChanged)
        {
            m_visibleRect = visible;
            redraw();
            m_dirty = false;
        }
        if (m_nBufferCount > 0)
            CCDrawNode::draw();
    }

    void CollisionOverlayNode::reset()
    {
        m_fatal.clear();
        m_live.clear();
        m_history.clear();
        m_historyByX.clear();
        m_nextHistoryIndex = 0;
        m_maxHistoryWidth = 0.f;
        m_dirty = false;
        m_trimPending = false;
        m_oldestSamples = {};
        m_visibleRect.reset();
        clear();
    }

    void CollisionOverlayNode::refreshSettings()
    {
        auto layer = GJBaseGameLayer::get();
        updateTrailWindow(layer);
        m_visibleRect = overlayVisibleRect(layer);
        redraw();
        m_dirty = false;
    }

    CollisionOverlayNode::SnapshotList CollisionOverlayNode::snapshot() const
    {
        SnapshotList snapshots;
        snapshots.reserve(m_history.size() + m_fatal.size() + m_live.size());
        for (auto const &[index, highlight] : m_history)
            snapshots.push_back(highlight);
        for (auto const &highlight : m_fatal)
            snapshots.push_back(highlight);
        for (auto const &highlight : m_live)
            if (!highlight.hazardCandidate)
                snapshots.push_back(highlight);
        return snapshots;
    }

    void CollisionOverlayNode::restoreSnapshot(SnapshotList snapshots)
    {
        reset();
        auto layer = GJBaseGameLayer::get();
        updateTrailWindow(layer);
        for (auto &highlight : snapshots)
            appendHistory(std::move(highlight));
        m_visibleRect = overlayVisibleRect(layer);
        redraw();
    }

    void CollisionOverlayNode::archive(Highlight const &highlight)
    {
        // Preserve each substep position, including moves smaller than the contact merge distance.
        if (highlight.substepContact)
        {
            appendHistory(highlight);
            return;
        }

        // A tick can produce several contacts, so check the recent records.
        size_t checked = 0;
        for (auto it = m_history.rbegin(); it != m_history.rend() && checked < 32; ++it, ++checked)
        {
            auto &previous = it->second;
            if (!previous.substepContact &&
                previous.kind == highlight.kind &&
                previous.fatal == highlight.fatal &&
                previous.click == highlight.click &&
                nearlySamePolygon(previous.collision, highlight.collision))
            {
                // A repeated contact still belongs to the latest player's trail window.
                for (size_t player = 0; player < previous.lastSeen.size(); ++player)
                    previous.lastSeen[player] = std::max(previous.lastSeen[player], highlight.lastSeen[player]);
                return;
            }
        }
        appendHistory(highlight);
    }

    void CollisionOverlayNode::appendHistory(Snapshot snapshot)
    {
        if (snapshot.collision.empty())
            return;
        auto bounds = polygonBounds(snapshot.collision);
        auto index = m_nextHistoryIndex++;
        m_history.emplace(index, std::move(snapshot));
        m_historyByX.emplace(bounds.getMinX(), index);
        m_maxHistoryWidth = std::max(m_maxHistoryWidth, bounds.size.width);
        m_dirty = true;
    }

    void CollisionOverlayNode::syncWithTrail(GJBaseGameLayer *layer)
    {
        if (!layer || !trailsettings::loadBool("hitbox-trail-enabled"))
            return;
        auto trail = getTrail(layer);
        if (!trail)
            return;
        auto syncClick = [this, layer, trail](Highlight &highlight)
        {
            if (auto player = highlight.player.lock())
                if (auto click = trail->latestClick(layer, player.data()); click && *click != highlight.click)
                {
                    highlight.click = *click;
                    m_dirty |= highlight.fatal;
                }
        };
        for (auto &highlight : m_fatal)
            syncClick(highlight);
        // Keep the tick's click state for live records that become collisions.
        for (auto &highlight : m_live)
            syncClick(highlight);
    }

    bool CollisionOverlayNode::withinTrailWindow(Snapshot const &highlight) const
    {
        bool hasTimestamp = false;
        for (size_t player = 0; player < highlight.lastSeen.size(); ++player)
        {
            auto time = highlight.lastSeen[player];
            if (!time)
                continue;
            hasTimestamp = true;
            if (time >= m_oldestSamples[player])
                return true;
        }
        return !hasTimestamp;
    }

    void CollisionOverlayNode::updateTrailWindow(GJBaseGameLayer *layer)
    {
        auto trail = getTrail(layer);
        auto oldest = trail ? trail->oldestLimitedSampleTimes() : PlayerTimes{};
        if (oldest == m_oldestSamples)
            return;
        m_oldestSamples = oldest;
        m_dirty |= !m_history.empty() || !m_live.empty() || !m_fatal.empty();
        m_trimPending = oldest[0].has_value() || oldest[1].has_value();
    }

    void CollisionOverlayNode::finishTick(GJBaseGameLayer *layer)
    {
        syncWithTrail(layer);
        updateTrailWindow(layer);
        // Settings refreshes change the visible window, but only a tick can discard history.
        if (!m_trimPending)
            return;
        m_trimPending = false;

        m_dirty |= std::erase_if(m_history, [this](auto const &entry)
        {
            auto const &[index, highlight] = entry;
            if (withinTrailWindow(highlight))
                return false;
            m_historyByX.erase({polygonBounds(highlight.collision).getMinX(), index});
            return true;
        }) > 0;
        auto expired = [this](Snapshot const &highlight) { return !withinTrailWindow(highlight); };
        m_dirty |= std::erase_if(m_live, expired) > 0;
        m_dirty |= std::erase_if(m_fatal, expired) > 0;
    }

    void CollisionOverlayNode::beginLiveFrame(PlayerObject *player)
    {
        if (!player)
            return;
        m_dirty |= std::erase_if(m_live, [this, player](Highlight const &entry)
        {
            if (entry.player != player)
                return false;
            if (!entry.hazardCandidate)
                archive(entry);
            return true;
        }) > 0;
    }

    void CollisionOverlayNode::discardLiveContacts(PlayerObject *player)
    {
        auto removed = std::erase_if(m_live, [player](Highlight const &entry)
        {
            return entry.player == player && !entry.fatal;
        });
        m_dirty |= removed > 0;
    }

    void CollisionOverlayNode::recordLive(GJBaseGameLayer *layer, PlayerObject *player, GameObject *object)
    {
        if (trailsettings::loadBool("highlight-contacts"))
            if (auto sample = captureOverlap(layer, player, object))
                recordOutcome(player, object, std::move(sample));
    }

    void CollisionOverlayNode::recordIgnoredHazard(GJBaseGameLayer *layer, PlayerObject *player)
    {
        if (!overlayEnabled())
            return;

        // The game returns on the first hazard that passes its damage hitbox test.
        auto const &objects = layer->m_hazardCollisionObjects;
        auto count = std::min(objects.size(), static_cast<size_t>(std::max(layer->m_hazardCollisionObjectsCount, 0)));
        auto playerRect = player->getObjectRect();
        for (size_t i = 0; i < count; ++i)
        {
            auto object = objects[i];
            if (!touchesHazard(layer, player, object, playerRect))
                continue;
            recordOutcome(player, object, captureOverlap(layer, player, object), CollisionOutcome::Damage);
            return;
        }
    }

    std::optional<CollisionOverlayNode::Snapshot> CollisionOverlayNode::captureOverlap(
        GJBaseGameLayer *layer, PlayerObject *player, GameObject *object) const
    {
        if (!overlayEnabled() || !player || player->m_isDead || !object ||
            isRespawnSpike(layer, object))
            return std::nullopt;
        auto area = collisionArea(layer, player, object);
        if (!area)
            return std::nullopt;
        return Snapshot{std::move(area->polygon), area->kind};
    }

    std::optional<CollisionOverlayNode::Snapshot> CollisionOverlayNode::captureSlopeContact(
        PlayerObject *player, GameObject *object, std::optional<cocos2d::CCRect> flatFace,
        std::optional<cocos2d::CCPoint> rotationOrigin, bool damage) const
    {
        if (!overlayEnabled() || !player || player->m_isDead || !object)
            return std::nullopt;
        auto polygon = slopeContactPolygon(player, object, flatFace, damage);
        if (polygon.empty())
            return std::nullopt;
        if (rotationOrigin)
            for (auto &point : polygon)
                point = trailgeometry::rotatePointAround(point, *rotationOrigin, 0.f, -1.f);
        return Snapshot{std::move(polygon), CollisionKind::Square};
    }

    void CollisionOverlayNode::recordOutcome(PlayerObject *player, GameObject *object,
                                             std::optional<Snapshot> sample, CollisionOutcome outcome)
    {
        auto layer = GJBaseGameLayer::get();
        if (!player || !object || isRespawnSpike(layer, object))
            return;
        auto allowsDamage = allowsDamageHighlight(layer, player);
        auto fatal = outcome != CollisionOutcome::Contact || player->m_isDead;
        // Keep normal-tick hazard candidates as fallback geometry for confirmed damage.
        auto hazardCandidate = !fatal && (object->m_objectType == GameObjectType::Hazard ||
                                          object->m_objectType == GameObjectType::AnimatedHazard);
        if (hazardCandidate && !allowsDamage)
            return;

        // The slope's direct destroyPlayer request bypasses checkCollisions' ignoreDamage test.
        if (outcome == CollisionOutcome::Damage && !player->m_isDead && !allowsDamage)
            return;
        auto sameContact = [player, object](Highlight const &entry)
        {
            return entry.player == player && entry.object == object;
        };
        auto survivingContact = [&sameContact](Highlight const &entry)
        {
            return sameContact(entry) && !entry.fatal;
        };
        if (fatal)
        {
            // The object may already have been sampled before collision response.
            if (!sample)
                if (auto contact = std::find_if(m_live.begin(), m_live.end(), survivingContact); contact != m_live.end())
                    sample = Snapshot{std::move(contact->collision), contact->kind, contact->click};
            m_dirty |= std::erase_if(m_live, survivingContact) > 0;
        }
        if (!sample || (!fatal && !trailsettings::loadBool("highlight-contacts")))
            return;
        if (!fatal && std::any_of(m_live.begin(), m_live.end(), [&sameContact](Highlight const &entry)
                                  { return entry.fatal && sameContact(entry); }))
            return;

        // Archive noclip hits with the live tick and keep death highlights visible after it.
        auto &highlights = player->m_isDead ? m_fatal : m_live;
        auto previous = std::find_if(highlights.begin(), highlights.end(), [&sameContact, &sample](Highlight const &entry)
        {
            return sameContact(entry) && entry.kind == sample->kind;
        });
        sample->fatal = fatal;
        sample->substepContact = !fatal && !allowsDamage;
        if (layer)
        {
            if (auto trail = getTrail(layer))
            {
                sample->lastSeen[player == layer->m_player2] =
                    trail->captureTimeAt(layer->m_gameState.m_totalTime);
                // The next collision pass can archive a surviving slope hit before finishTick.
                if (outcome == CollisionOutcome::SlopeDeathRequest && !player->m_isDead)
                    sample->click = trail->latestClick(layer, player).value_or(sample->click);
            }
        }
        Highlight highlight{std::move(*sample), player, object, hazardCandidate};
        if (previous == highlights.end())
            highlights.push_back(std::move(highlight));
        else
            *previous = std::move(highlight);
        m_dirty = true;
    }

    void CollisionOverlayNode::redraw()
    {
        clear();
        if (!overlayEnabled())
            return;
        trailsettings::TrailSettings trailSettings;
        auto const &settings = trailSettings.cachedRenderSettings();
        auto highlightCollisions = trailsettings::loadBool("highlight-collisions");
        auto highlightContacts = trailsettings::loadBool("highlight-contacts");
        auto limited = m_oldestSamples[0].has_value() || m_oldestSamples[1].has_value();
        auto draw = [&](Snapshot const &highlight, bool fatal)
        {
            if (highlight.fatal != fatal || (limited && !withinTrailWindow(highlight)))
                return;
            auto const &polygon = highlight.collision;
            if (polygon.size() < 3)
                return;
            if (m_visibleRect && !m_visibleRect->intersectsRect(polygonBounds(polygon)))
                return;
            auto color = colorFor(highlight.kind, highlight.click, fatal, settings);
            drawFlatPolygon(*this, polygon, color);
        };
        std::vector<size_t> visibleHistory;
        if (m_visibleRect)
        {
            auto first = m_historyByX.lower_bound({m_visibleRect->getMinX() - m_maxHistoryWidth, 0});
            auto last = m_historyByX.upper_bound({m_visibleRect->getMaxX(), std::numeric_limits<size_t>::max()});
            for (auto it = first; it != last; ++it)
                visibleHistory.push_back(it->second);
            std::sort(visibleHistory.begin(), visibleHistory.end());
        }
        auto drawHighlights = [&](bool fatal)
        {
            if (m_visibleRect)
                for (auto index : visibleHistory)
                    draw(m_history.at(index), fatal);
            else
                for (auto const &[index, highlight] : m_history)
                    draw(highlight, fatal);
            if (fatal)
                for (auto const &highlight : m_fatal)
                    draw(highlight, fatal);
            for (auto const &highlight : m_live)
                if (!highlight.hazardCandidate)
                    draw(highlight, fatal);
        };
        // Append collisions last so they cover contacts in the same draw batch.
        if (highlightContacts)
            drawHighlights(false);
        if (highlightCollisions)
            drawHighlights(true);
    }
}
