#include "CollisionOverlay.hpp"

#include "TrailNode.hpp"
#include "trail/TrailGeometry.hpp"
#include "trail/TrailSettings.hpp"

#include <Geode/binding/OBB2D.hpp>
#include <Geode/binding/LevelSettingsObject.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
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
        Point subtract(Point a, Point b)
        {
            return {a.x - b.x, a.y - b.y};
        }

        float cross(Point a, Point b)
        {
            return a.x * b.y - a.y * b.x;
        }

        float dot(Point a, Point b)
        {
            return a.x * b.x + a.y * b.y;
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

        Polygon circlePolygon(Point center, float radius, int segments = 48)
        {
            if (radius <= 0.f)
                return {};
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

        Polygon overlap(Polygon player, Polygon object);

        Polygon slopeSolidPolygon(GameObject *object)
        {
            if (!object || object->m_objectType != GameObjectType::Slope)
                return {};
            auto rect = object->getObjectRect();
            if (rect.size.width <= 0.f || rect.size.height <= 0.f)
                return {};

            // GD 2.2091 updateDebugDraw (RVA 0x3169c0) constructs the
            // solid triangle this way. slopeFloorTop names the FLAT top,
            // so using it as the diagonal's floor normal reverses the solid.
            Polygon triangle{{rect.getMinX(), rect.getMinY()},
                             {rect.getMinX(), rect.getMaxY()},
                             {rect.getMaxX(), rect.getMinY()}};
            Point topRight{rect.getMaxX(), rect.getMaxY()};
            switch (object->m_slopeDirection)
            {
            case 0:
            case 7:
                triangle[1] = topRight;
                break;
            case 1:
            case 5:
                triangle[0] = topRight;
                break;
            case 2:
            case 4:
                break;
            case 3:
            case 6:
                triangle[2] = topRight;
                break;
            default:
                return {};
            }
            return triangle;
        }

        Polygon slopeContactPolygon(cocos2d::CCRect playerRect, GameObject *object)
        {
            return overlap(rectPolygon(playerRect), slopeSolidPolygon(object));
        }

        GameMode playerMode(PlayerObject *player)
        {
            if (player->m_isDart)
                return GameMode::Wave;
            if (player->m_isSpider)
                return GameMode::Spider;
            return GameMode::Cube;
        }

        cocos2d::CCRect playerBlueRect(PlayerObject *player)
        {
            // Match the order and dimensions used by TrailCapture::record.
            player->getObjectRect(player->m_vehicleSize, player->m_vehicleSize);
            auto miniRect = player->getObjectRect(0.25f, 0.25f);
            return trailgeometry::insetRect(miniRect, trailsettings::blueInsetFor(playerMode(player)));
        }

        TrailState captureVisualState(PlayerObject *player)
        {
            auto rect = player->getObjectRect(player->m_vehicleSize, player->m_vehicleSize);
            auto miniRect = player->getObjectRect(0.25f, 0.25f);
            return {rect, miniRect, player->getRotation(), TrailState::Click::None,
                    playerMode(player), player->m_vehicleSize, false};
        }

        float visibleOutlineThickness(CollisionKind kind, TrailState const &state)
        {
            // kThicknessEntries is ordered Square, Blue, Circle, Rotation for
            // normal, mini, wave and wave mini profiles.
            auto profile = state.mode == GameMode::Wave ? 8u : 0u;
            auto mini = state.vehicleSize < 0.99f ? 4u : 0u;
            auto index = profile + mini + static_cast<size_t>(kind);
            auto master = std::clamp(static_cast<float>(trailsettings::loadDouble("thickness")), 0.01f, 2.f);
            auto layer = std::clamp(static_cast<float>(trailsettings::loadDouble(
                                        trailsettings::kThicknessEntries[index].key)), 0.01f, 10.f);
            return master * layer;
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

        // Both hitboxes are convex. Clip the player's polygon to the object polygon.
        Polygon overlap(Polygon player, Polygon object)
        {
            if (player.size() < 3 || object.size() < 3)
                return {};
            if (signedArea(object) < 0.f)
                std::reverse(object.begin(), object.end());

            for (size_t i = 0; i < object.size() && !player.empty(); ++i)
            {
                auto edgeStart = object[i];
                auto edgeEnd = object[(i + 1) % object.size()];
                auto input = std::move(player);
                player.clear();
                auto previous = input.back();
                auto previousInside = cross(subtract(edgeEnd, edgeStart),
                                            subtract(previous, edgeStart)) >= -kAreaEpsilon;
                for (auto current : input)
                {
                    auto currentInside = cross(subtract(edgeEnd, edgeStart),
                                               subtract(current, edgeStart)) >= -kAreaEpsilon;
                    if (currentInside != previousInside)
                        player.push_back(edgeIntersection(previous, current, edgeStart, edgeEnd));
                    if (currentInside)
                        player.push_back(current);
                    previous = current;
                    previousInside = currentInside;
                }
            }
            if (player.size() < 3 || std::abs(signedArea(player)) < kAreaEpsilon)
                return {};
            return player;
        }

        struct ContactSpan
        {
            float start;
            float end;
        };

        std::optional<ContactSpan> contactSpan(Polygon const &collision, Point outerStart,
                                               Point outerEnd, Point innerStart, Point innerEnd)
        {
            auto contact = overlap(collision, {outerStart, outerEnd, innerEnd, innerStart});
            if (contact.empty())
                return std::nullopt;
            auto edge = subtract(outerEnd, outerStart);
            auto edgeLengthSquared = dot(edge, edge);
            if (edgeLengthSquared <= kAreaEpsilon)
                return std::nullopt;
            float start = 1.f;
            float end = 0.f;
            for (auto point : contact)
            {
                auto position = std::clamp(dot(subtract(point, outerStart), edge) / edgeLengthSquared, 0.f, 1.f);
                start = std::min(start, position);
                end = std::max(end, position);
            }
            if (end - start <= kAreaEpsilon)
                return std::nullopt;
            return ContactSpan{start, end};
        }

        char const *settingKey(CollisionKind kind)
        {
            switch (kind)
            {
            case CollisionKind::Square:
                return "square-hitbox-enabled";
            case CollisionKind::Blue:
                return "blue-hitbox-enabled";
            case CollisionKind::Circle:
                return "circle-hitbox-enabled";
            case CollisionKind::Rotation:
                return "rotation-hitbox-enabled";
            }
            return "hitbox-trail-enabled";
        }

        bool overlayEnabled()
        {
            return trailsettings::loadBool("hitbox-trail-enabled") &&
                   trailsettings::loadBool("collision-overlap-enabled");
        }

        bool categoryEnabled(CollisionKind kind)
        {
            return overlayEnabled() &&
                   trailsettings::loadBool(settingKey(kind));
        }

        cocos2d::ccColor4F colorFor(CollisionKind kind)
        {
            switch (kind)
            {
            case CollisionKind::Square:
                return {1.f, 0.55f, 0.08f, 1.f}; // orange
            case CollisionKind::Blue:
                return {0.02f, 0.95f, 1.f, 1.f}; // cyan
            case CollisionKind::Circle:
                return {1.f, 0.9f, 0.1f, 1.f}; // yellow
            case CollisionKind::Rotation:
                return {0.88f, 0.28f, 1.f, 1.f}; // purple
            }
            return {1.f, 1.f, 1.f, 1.f};
        }

        struct CollisionArea
        {
            Polygon polygon;
            CollisionKind kind;
        };

        std::optional<CollisionArea> collisionArea(GJBaseGameLayer *layer,
                                                   PlayerObject *player, GameObject *object)
        {
            if (!layer || !player || !object)
                return std::nullopt;

            auto playerRect = player->getObjectRect(player->m_vehicleSize, player->m_vehicleSize);
            CollisionArea area{{}, CollisionKind::Square};
            if (object->m_objectType == GameObjectType::Slope)
            {
                // GD's slope collision uses the full player rectangle.
                area.polygon = slopeContactPolygon(player->getObjectRect(), object);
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
        scheduleUpdate();
        return true;
    }

    void CollisionOverlayNode::update(float)
    {
        if (m_blue.empty())
            return;

        bool changed = false;
        for (auto it = m_blue.begin(); it != m_blue.end();)
        {
            auto player = it->player.lock();
            if (!player)
            {
                it = m_blue.erase(it);
                changed = true;
                continue;
            }
            // Preserve the final contact position on the death screen.
            if (player->m_isDead)
            {
                ++it;
                continue;
            }
            if (auto object = it->object.lock())
            {
                auto polygon = blueOverlap(player.data(), object.data());
                if (!polygon.empty())
                {
                    it->collision = std::move(polygon);
                    it->visualState = captureVisualState(player.data());
                    changed = true;
                }
            }
            ++it;
        }
        if (changed)
            redraw();
    }

    void CollisionOverlayNode::reset()
    {
        m_fatal.clear();
        m_live.clear();
        m_blue.clear();
        m_carried.clear();
        m_immuneSpawnSpikes.clear();
        clear();
    }

    void CollisionOverlayNode::refreshSettings()
    {
        redraw();
    }

    CollisionOverlayNode::SnapshotList CollisionOverlayNode::snapshot() const
    {
        auto snapshots = m_carried;
        snapshots.reserve(snapshots.size() + m_fatal.size() + m_live.size() + m_blue.size());
        auto append = [&snapshots](Highlight const &highlight)
        {
            snapshots.push_back({highlight.collision, highlight.visualState,
                                 highlight.color, highlight.kind, highlight.slopeContact});
        };
        for (auto const &highlight : m_fatal)
            append(highlight);
        for (auto const &highlight : m_live)
            append(highlight);
        for (auto const &highlight : m_blue)
            append(highlight);
        return snapshots;
    }

    void CollisionOverlayNode::restoreSnapshot(SnapshotList snapshots)
    {
        reset();
        m_carried = std::move(snapshots);
        redraw();
    }

    void CollisionOverlayNode::syncWithTrail(GJBaseGameLayer *layer)
    {
        if (!layer || !trailsettings::loadBool("hitbox-trail-enabled"))
            return;
        auto trail = getTrail(layer);
        if (!trail)
            return;
        auto sync = [layer, trail](Highlight &highlight)
        {
            auto player = highlight.player.lock();
            if (player)
                if (auto state = trail->latestState(layer, player.data()))
                {
                    highlight.visualState = *state;
                    if (highlight.slopeContact)
                        if (auto object = highlight.object.lock())
                            highlight.collision = slopeContactPolygon(state->rect, object.data());
                }
        };
        for (auto &highlight : m_fatal)
            sync(highlight);
        // Blue contacts are captured before collision response moves the player.
        // Keep their outline at that same position as the saved intersection.
        redraw();
    }

    void CollisionOverlayNode::beginLiveFrame(PlayerObject *player)
    {
        if (!player)
            return;
        std::erase_if(m_live, [player](Highlight const &entry)
        {
            return entry.player == player;
        });
    }

    void CollisionOverlayNode::recordLive(GJBaseGameLayer *layer, PlayerObject *player, GameObject *object)
    {
        if (!overlayEnabled() || !player || player->m_isDead || !object ||
            m_immuneSpawnSpikes.contains(object) ||
            object->m_objectType == GameObjectType::Solid ||
            object->m_objectType == GameObjectType::Breakable)
            return;
        auto area = collisionArea(layer, player, object);
        if (!area || !categoryEnabled(area->kind))
            return;
        auto duplicate = std::find_if(m_live.begin(), m_live.end(), [player, object](Highlight const &entry)
        {
            return entry.player == player && entry.object == object;
        });
        Highlight highlight{player, object, std::move(area->polygon), captureVisualState(player),
                            colorFor(area->kind), area->kind,
                            object->m_objectType == GameObjectType::Slope};
        if (duplicate == m_live.end())
            m_live.push_back(std::move(highlight));
        else
            *duplicate = std::move(highlight);
    }

    void CollisionOverlayNode::finishLiveFrame()
    {
        redraw();
    }

    bool CollisionOverlayNode::recordFatal(GJBaseGameLayer *layer, PlayerObject *player, GameObject *object)
    {
        if (m_immuneSpawnSpikes.contains(object))
            return false;
        auto area = collisionArea(layer, player, object);
        if (!area)
            return false;

        beginLiveFrame(player);

        auto previous = std::find_if(m_fatal.begin(), m_fatal.end(),
                                     [player](Highlight const &highlight)
                                     { return highlight.player == player; });
        Highlight highlight{player, object, std::move(area->polygon), captureVisualState(player),
                            colorFor(area->kind), area->kind,
                            object->m_objectType == GameObjectType::Slope};
        if (previous == m_fatal.end())
            m_fatal.push_back(std::move(highlight));
        else
            *previous = std::move(highlight);
        redraw();
        return true;
    }

    void CollisionOverlayNode::suppressImmuneSpawnSpike(GameObject *object)
    {
        // MegaHack's spawn protection spike has this fixed object and position.
        // Require a cancelled death before suppressing it so a real spike of
        // the same type remains visible.
        if (!object || object->m_objectID != 8 ||
            object->m_objectType != GameObjectType::Hazard)
            return;
        auto position = object->getPosition();
        if (std::abs(position.x) > 0.01f || std::abs(position.y - 105.f) > 0.01f ||
            !m_immuneSpawnSpikes.insert(object).second)
            return;
        auto isThisObject = [object](Highlight const &entry)
        {
            return entry.object == object;
        };
        std::erase_if(m_live, isThisObject);
        std::erase_if(m_fatal, isThisObject);
        redraw();
    }

    void CollisionOverlayNode::refreshFatalSlope(PlayerObject *player, GameObject *object)
    {
        if (!player || !object)
            return;
        auto highlight = std::find_if(m_fatal.begin(), m_fatal.end(),
                                      [player, object](Highlight const &entry)
                                      { return entry.player == player && entry.object == object && entry.slopeContact; });
        if (highlight == m_fatal.end())
            return;
        auto polygon = slopeContact(player, object);
        if (polygon.empty())
            return;
        highlight->collision = std::move(polygon);
        highlight->visualState = captureVisualState(player);
        redraw();
    }

    CollisionOverlayNode::Polygon CollisionOverlayNode::blueOverlap(PlayerObject *player, GameObject *object)
    {
        if (!player || !object ||
            (object->m_objectType != GameObjectType::Solid &&
             object->m_objectType != GameObjectType::Breakable))
            return {};

        return overlap(rectPolygon(playerBlueRect(player)), rectPolygon(object->getObjectRect()));
    }

    CollisionOverlayNode::Polygon CollisionOverlayNode::slopeContact(PlayerObject *player, GameObject *object)
    {
        if (!player)
            return {};
        return slopeContactPolygon(player->getObjectRect(), object);
    }

    void CollisionOverlayNode::recordBlue(PlayerObject *player, GameObject *object, Polygon polygon)
    {
        if (!player || polygon.empty())
            return;
        auto previous = std::find_if(m_blue.begin(), m_blue.end(),
                                     [player](Highlight const &highlight)
                                     { return highlight.player == player; });
        Highlight highlight{player, object, std::move(polygon), captureVisualState(player), colorFor(CollisionKind::Blue),
                            CollisionKind::Blue};
        if (previous == m_blue.end())
            m_blue.push_back(std::move(highlight));
        else
            *previous = std::move(highlight);
        redraw();
    }

    void CollisionOverlayNode::redraw()
    {
        clear();
        auto layer = GJBaseGameLayer::get();
        auto trail = getTrail(layer);
        if (!trail || !trail->hasVisibleTrail())
            return;
        auto draw = [this](auto const &highlight)
        {
            if (!categoryEnabled(highlight.kind))
                return;
            if (highlight.kind == CollisionKind::Rotation)
            {
                auto const &collision = highlight.collision;
                for (size_t i = 1; i + 1 < collision.size(); ++i)
                    drawFlatTriangle(collision[0], collision[i], collision[i + 1], highlight.color);
                return;
            }
            auto drawInterior = [this, &highlight]()
            {
                auto const &collision = highlight.collision;
                for (size_t i = 1; i + 1 < collision.size(); ++i)
                    drawFlatTriangle(collision[0], collision[i], collision[i + 1], highlight.color);
            };
            auto const &state = highlight.visualState;
            auto thickness = visibleOutlineThickness(highlight.kind, state);
            if (highlight.kind == CollisionKind::Circle)
            {
                auto center = Point{state.rect.getMidX(), state.rect.getMidY()};
                auto radius = std::min(state.rect.size.width, state.rect.size.height) * 0.5f;
                if (radius <= 0.f)
                    return;
                auto innerRadius = std::max(radius - thickness, 0.f);
                auto const &unit = trailgeometry::unitCircle();
                bool drewOutline = false;
                for (int i = 0; i < trailgeometry::kCircleSegments; ++i)
                {
                    auto outerStart = Point{center.x + unit[i].x * radius,
                                            center.y + unit[i].y * radius};
                    auto outerEnd = Point{center.x + unit[i + 1].x * radius,
                                          center.y + unit[i + 1].y * radius};
                    auto innerStart = Point{center.x + unit[i].x * innerRadius,
                                            center.y + unit[i].y * innerRadius};
                    auto innerEnd = Point{center.x + unit[i + 1].x * innerRadius,
                                          center.y + unit[i + 1].y * innerRadius};
                    drewOutline |= drawOutlineContact(highlight.collision, outerStart, outerEnd,
                                                      innerStart, innerEnd, highlight.color);
                }
                if (!drewOutline)
                    drawInterior();
                return;
            }

            auto rect = highlight.kind == CollisionKind::Blue
                            ? trailgeometry::insetRect(state.miniRect, trailsettings::blueInsetFor(state.mode))
                            : state.rect;
            if (rect.size.width <= 0.f || rect.size.height <= 0.f)
                return;
            thickness = std::clamp(thickness, 0.f,
                                   std::min(rect.size.width, rect.size.height) / 2.f);
            std::array<Point, 4> outer{{
                {rect.getMinX(), rect.getMinY()},
                {rect.getMaxX(), rect.getMinY()},
                {rect.getMaxX(), rect.getMaxY()},
                {rect.getMinX(), rect.getMaxY()},
            }};
            auto innerRect = trailgeometry::insetRect(rect, thickness);
            std::array<Point, 4> inner{{
                {innerRect.getMinX(), innerRect.getMinY()},
                {innerRect.getMaxX(), innerRect.getMinY()},
                {innerRect.getMaxX(), innerRect.getMaxY()},
                {innerRect.getMinX(), innerRect.getMaxY()},
            }};
            std::array<std::optional<ContactSpan>, 4> spans;
            for (int i = 0; i < 4; ++i)
            {
                auto next = (i + 1) % 4;
                spans[i] = contactSpan(highlight.collision, outer[i], outer[next],
                                       inner[i], inner[next]);
            }

            // Square-ended side bands can overlap at corners. Partition their
            // union into non-overlapping cells so alpha is applied only once.
            std::vector<cocos2d::CCRect> bands;
            auto addBand = [&bands](float x0, float y0, float x1, float y1)
            {
                if (x1 > x0 && y1 > y0)
                    bands.emplace_back(x0, y0, x1 - x0, y1 - y0);
            };
            auto left = rect.getMinX();
            auto right = rect.getMaxX();
            auto bottom = rect.getMinY();
            auto top = rect.getMaxY();
            auto width = rect.size.width;
            auto height = rect.size.height;
            if (spans[0])
                addBand(left + spans[0]->start * width, bottom,
                        left + spans[0]->end * width, bottom + thickness);
            if (spans[1])
                addBand(right - thickness, bottom + spans[1]->start * height,
                        right, bottom + spans[1]->end * height);
            if (spans[2])
                addBand(right - spans[2]->end * width, top - thickness,
                        right - spans[2]->start * width, top);
            if (spans[3])
                addBand(left, top - spans[3]->end * height,
                        left + thickness, top - spans[3]->start * height);
            if (bands.empty())
            {
                drawInterior();
                return;
            }

            std::vector<float> xs;
            std::vector<float> ys;
            for (auto const &band : bands)
            {
                xs.push_back(band.getMinX());
                xs.push_back(band.getMaxX());
                ys.push_back(band.getMinY());
                ys.push_back(band.getMaxY());
            }
            std::sort(xs.begin(), xs.end());
            std::sort(ys.begin(), ys.end());
            xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
            ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
            for (size_t xi = 1; xi < xs.size(); ++xi)
            {
                for (size_t yi = 1; yi < ys.size(); ++yi)
                {
                    auto x0 = xs[xi - 1], x1 = xs[xi];
                    auto y0 = ys[yi - 1], y1 = ys[yi];
                    if (x1 <= x0 || y1 <= y0)
                        continue;
                    auto mid = Point{(x0 + x1) * 0.5f, (y0 + y1) * 0.5f};
                    auto covered = std::any_of(bands.begin(), bands.end(), [mid](auto const &band)
                    {
                        return mid.x >= band.getMinX() && mid.x <= band.getMaxX() &&
                               mid.y >= band.getMinY() && mid.y <= band.getMaxY();
                    });
                    if (!covered)
                        continue;
                    std::array<Point, 4> cell{{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}};
                    drawClippedContact(Polygon(cell.begin(), cell.end()), highlight.collision,
                                       highlight.color);
                }
            }
        };
        for (auto const &highlight : m_carried)
            draw(highlight);
        for (auto const &highlight : m_fatal)
            draw(highlight);
        for (auto const &highlight : m_live)
            draw(highlight);
        for (auto const &highlight : m_blue)
            draw(highlight);
    }

    bool CollisionOverlayNode::drawOutlineContact(Polygon const &collision, Point outerStart,
                                                  Point outerEnd, Point innerStart,
                                                  Point innerEnd, cocos2d::ccColor4F color)
    {
        // Narrowing this sector by its projection onto the outer edge leaves
        // wedges uncovered along the shared radial edges of adjacent sectors.
        return drawClippedContact({outerStart, outerEnd, innerEnd, innerStart}, collision, color);
    }

    bool CollisionOverlayNode::drawClippedContact(Polygon outline, Polygon const &collision,
                                                  cocos2d::ccColor4F color)
    {
        // Outline thickness is an upper bound: a shallow collision must not
        // color pixels farther inside the hitbox than the collision itself.
        auto clipped = overlap(std::move(outline), collision);
        for (size_t i = 1; i + 1 < clipped.size(); ++i)
            drawFlatTriangle(clipped[0], clipped[i], clipped[i + 1], color);
        return !clipped.empty();
    }

    void CollisionOverlayNode::drawFlatTriangle(Point a, Point b, Point c, cocos2d::ccColor4F color)
    {
        constexpr unsigned int kVertexCount = 3;
        if (m_nBufferCount + kVertexCount > m_uBufferCapacity)
        {
            auto newCapacity = m_uBufferCapacity + std::max(m_uBufferCapacity, kVertexCount);
            auto buffer = static_cast<cocos2d::ccV2F_C4B_T2F *>(
                std::realloc(m_pBuffer, newCapacity * sizeof(cocos2d::ccV2F_C4B_T2F)));
            if (!buffer)
                return;
            m_pBuffer = buffer;
            m_uBufferCapacity = newCapacity;
        }
        auto vertexColor = cocos2d::ccc4BFromccc4F(color);
        auto vertex = [vertexColor](Point point)
        {
            return cocos2d::ccV2F_C4B_T2F{{point.x, point.y}, vertexColor, {0.f, 0.f}};
        };
        auto triangles = reinterpret_cast<cocos2d::ccV2F_C4B_T2F_Triangle *>(m_pBuffer + m_nBufferCount);
        triangles[0] = {vertex(a), vertex(b), vertex(c)};
        m_nBufferCount += kVertexCount;
        m_bDirty = true;
    }
}
