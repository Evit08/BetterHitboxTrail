#include "SettingsMenu.hpp"

#include <Geode/Geode.hpp>

#include <Geode/ui/ColorPickPopup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/TextInput.hpp>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "../trail/TrailSettings.hpp"

using namespace geode::prelude;

namespace hitboxtrail
{
    namespace
    {
        constexpr float kSettingScale = 0.85f;
        constexpr float kInfoWidth = 26.f * kSettingScale;
        constexpr float kRowWidth = 213.f;
        constexpr float kRowHeight = 24.f;
        constexpr float kRowSpacing = 22.f;
        constexpr float kRowGap = 8.f;
        constexpr int kVisibleRows = 6;
        constexpr float kSidebarGap = 1.f;
        constexpr float kTabButtonScale = 0.9f;
        constexpr float kToggleLabelMax = 205.f * kSettingScale;
        constexpr float kNumberLabelMax = 120.f * kSettingScale;
        constexpr float kChoiceLabelMax = 84.f * kSettingScale;
        constexpr float kChoiceValueMax = 96.f * kSettingScale;
        constexpr float kResetMargin = 6.f;
        constexpr float kResetScale = 0.54f;
        constexpr float kSwatchScale = 0.4f * kSettingScale;
        constexpr float kTabPad = 2.f;
        constexpr float kTabPadX = 2.f;
        constexpr float kContentPadX = 2.f;
        constexpr float kRowPadLeft = 2.f;
        constexpr float kPanelGap = 6.f;
        constexpr float kPopupMargin = 6.f;
        constexpr float kPanelShiftY = 5.f; // 탭창+설정창을 위로 올리는 양 (값을 키우면 더 올라감)
        constexpr float kTitleShiftX = 6.f;
        constexpr float kCloseShift = 4.f;
        constexpr float kTitleSpace = 44.f;
        constexpr float kScrollbarInset = 2.f;
        constexpr ccColor3B kBackgroundTint{88, 144, 255};
        constexpr ccColor4B kBackgroundOverlay{87, 80, 255, 20};
        constexpr ccColor3B kPanelTint{30, 30, 30}; // 패널 배경색 (단색 그대로 표시됨, 값을 키우면 더 밝아짐)
        constexpr float kPanelRadius = 6.f;  // 탭창/설정창 모서리 둥글기 (값을 키우면 더 둥글어짐)
        constexpr int kPanelCornerSegments = 20; // 모서리 곡선 부드러움 (값이 클수록 매끈함)
#ifdef GEODE_IS_MOBILE
        constexpr int kPageCount = 7;
#else
        constexpr int kPageCount = 8;
#endif

        constexpr char const *kPageNames[] = {"General", "Layers", "Trail", "Clicks", "Visuals", "Thickness", "Highlight", "Menu"};
        int s_lastPage = 0;

        struct NumberSetting
        {
            char const *label;
            char const *key;
            double fallback;
            double scale;
            double step;
            double lo;
            double hi;
            bool isInt;
            char const *unit = "%";
        };

        ButtonSprite *makeSidebarSprite(char const *name, bool selected)
        {
            return ButtonSprite::create(name, 48, true, "bigFont.fnt",
                                        selected ? "GJ_button_01.png" : "GJ_button_04.png", 21.f, 0.4f);
        }

        struct PopupLayout
        {
            float popupW, popupH;
            float rootOffsetY;
            float tabX, tabY, tabW, tabH;
            float contentX, contentY, contentW, contentH;
            float sidebarFirstY, sidebarSpacing;
            float firstRowY;
        };

        PopupLayout computeLayout()
        {
            PopupLayout l{};

            float buttonW = 0.f;
            float buttonH = 0.f;
            for (int i = 0; i < kPageCount; ++i)
            {
                auto size = makeSidebarSprite(kPageNames[i], false)->getContentSize();
                buttonW = std::max(buttonW, size.width);
                buttonH = std::max(buttonH, size.height);
            }

            l.sidebarSpacing = buttonH + kSidebarGap;
            l.tabW = buttonW * kTabButtonScale + 2.f * kTabPadX;
            l.tabH = static_cast<float>(kPageCount - 1) * l.sidebarSpacing + buttonH + 2.f * kTabPad;

            l.contentW = kRowWidth + 2.f * kContentPadX;
            auto rowsH = static_cast<float>(kVisibleRows - 1) * kRowSpacing + kRowHeight;
            l.contentH = std::max(rowsH, l.tabH);

            auto panelsW = l.tabW + kPanelGap + l.contentW;
            auto tallest = std::max(l.tabH, l.contentH);
            l.popupW = panelsW + 2.f * kPopupMargin;
            l.popupH = tallest + kTitleSpace + kPopupMargin;

            l.rootOffsetY = -l.popupH / 2.f + kPopupMargin + tallest / 2.f + kPanelShiftY;
            auto top = tallest / 2.f;
            l.tabY = top - l.tabH / 2.f;
            l.contentY = top - l.contentH / 2.f;

            auto left = -panelsW / 2.f;
            l.tabX = left + l.tabW / 2.f;
            l.contentX = left + l.tabW + kPanelGap + l.contentW / 2.f;

            l.sidebarFirstY = top - kTabPad - buttonH / 2.f;
            l.firstRowY = l.contentY + l.contentH / 2.f - kRowHeight / 2.f;
            return l;
        }

        // 중심이 (0,0)인 둥근 사각형을 CCDrawNode로 그린다
        CCDrawNode *makeRoundedRect(CCSize size, float radius, ccColor4B color)
        {
            radius = std::max(0.f, std::min(radius, std::min(size.width, size.height) / 2.f));
            auto const halfW = size.width / 2.f;
            auto const halfH = size.height / 2.f;

            // 각 모서리의 (원 중심 x, 원 중심 y, 시작 각도) - 반시계 방향
            struct Corner
            {
                float cx, cy, startDeg;
            };
            Corner const corners[4] = {
                {halfW - radius, halfH - radius, 0.f},    // 오른쪽 위
                {-halfW + radius, halfH - radius, 90.f},  // 왼쪽 위
                {-halfW + radius, -halfH + radius, 180.f}, // 왼쪽 아래
                {halfW - radius, -halfH + radius, 270.f}  // 오른쪽 아래
            };

            std::vector<CCPoint> points;
            points.reserve(4 * (kPanelCornerSegments + 1));
            for (auto const &c : corners)
            {
                for (int i = 0; i <= kPanelCornerSegments; ++i)
                {
                    auto const angle = CC_DEGREES_TO_RADIANS(c.startDeg + 90.f * static_cast<float>(i) / static_cast<float>(kPanelCornerSegments));
                    points.push_back(CCPoint{c.cx + radius * std::cos(angle), c.cy + radius * std::sin(angle)});
                }
            }

            ccColor4F const fill{color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f};
            auto node = CCDrawNode::create();
            node->drawPolygon(points.data(), static_cast<unsigned int>(points.size()), fill, 0.f, fill);
            return node;
        }

        void fitWidth(CCNode *node, float baseScale, float maxWidth)
        {
            auto width = node->getContentSize().width;
            node->setScale(width * baseScale > maxWidth ? maxWidth / width : baseScale);
        }

#ifndef GEODE_IS_MOBILE
        std::string keyName(enumKeyCodes key)
        {
            auto name = CCKeyboardDispatcher::get()->keyToString(key);
            return name && *name ? name : "?";
        }
#endif

        char const *enabledKeyOf(HitboxLayer layer)
        {
            switch (layer)
            {
            case HitboxLayer::Main: return "square-hitbox-enabled";
            case HitboxLayer::Blue: return "blue-hitbox-enabled";
            case HitboxLayer::Circle: return "circle-hitbox-enabled";
            case HitboxLayer::Rotation: return "rotation-hitbox-enabled";
            }
            return "";
        }

        char const *layerInfoOf(HitboxLayer layer)
        {
            switch (layer)
            {
            case HitboxLayer::Main:
                return "Detects contact with Interactive Objects and handles collisions with unrotated spikes and slopes. "
                       "Drag the hitbox to adjust its Layer Order.";
            case HitboxLayer::Blue:
                return "Handles collisions with solid and breakable objects. "
                       "Drag the hitbox to adjust its Layer Order.";
            case HitboxLayer::Circle:
                return "Handles collisions with circular hitboxes. "
                       "Drag the hitbox to adjust its Layer Order.";
            case HitboxLayer::Rotation:
                return "Handles collisions with rotated spikes. A collision is registered only when both the square hitbox "
                       "and the rotation hitbox make contact with the rotated spike. Drag the hitbox to adjust its Layer Order.";
            }
            return "";
        }

        char const *colorKeyOf(HitboxLayer layer)
        {
            switch (layer)
            {
            case HitboxLayer::Main: return "square-hitbox-color";
            case HitboxLayer::Blue: return "blue-hitbox-color";
            case HitboxLayer::Circle: return "circle-hitbox-color";
            case HitboxLayer::Rotation: return "rotation-hitbox-color";
            }
            return "";
        }

        class SettingsPopup : public Popup
        {
        public:
            static SettingsPopup *create()
            {
                auto popup = new SettingsPopup;
                if (popup->setupPopup())
                {
                    popup->autorelease();
                    return popup;
                }
                delete popup;
                return nullptr;
            }

        private:
            CCNode *m_root = nullptr;
            CCNode *m_pageRoot = nullptr;
            CCNode *m_rowParent = nullptr;
            PopupLayout m_layout{};
            float m_rowX = 0.f;
            float m_rowY = 0.f;
            int m_page = s_lastPage;
            int m_rowIndex = 0;
            std::vector<CCMenu *> m_layerRows;
            CCMenu *m_dragRow = nullptr;
            int m_dragPos = 0;
            float m_dragBaseY = 0.f;

            ~SettingsPopup()
            {
#ifndef GEODE_IS_MOBILE
                cancelOpenKeyCapture();
#endif
            }

            bool setupPopup()
            {
                m_layout = computeLayout();
                if (!Popup::init(m_layout.popupW, m_layout.popupH))
                    return false;
                setTitle("Better Hitbox Trail");
                m_closeBtn->setPosition(m_closeBtn->getPosition() + CCPoint{kCloseShift, -kCloseShift});

                auto bgSize = m_bgSprite->getContentSize();
                auto anchor = m_bgSprite->getAnchorPoint();
                CCPoint center = m_bgSprite->getPosition() +
                                 CCPoint{(0.5f - anchor.x) * bgSize.width, (0.5f - anchor.y) * bgSize.height};

                m_bgSprite->setColor(kBackgroundTint);
                addOverlay();
                addOutline();

                m_root = CCNode::create();
                m_root->setPosition(center + CCPoint{0.f, m_layout.rootOffsetY});
                m_mainLayer->addChild(m_root);
                addPanel(m_root, {m_layout.tabX, m_layout.tabY}, {m_layout.tabW, m_layout.tabH});
                addPanel(m_root, {m_layout.contentX, m_layout.contentY}, {m_layout.contentW, m_layout.contentH});

                m_pageRoot = CCNode::create();
                m_root->addChild(m_pageRoot);

                addTitleResetButton();
                m_title->setPositionX(m_title->getPositionX() - kTitleShiftX);

                populate();
                return true;
            }

            void addOverlay()
            {
                auto size = m_bgSprite->getContentSize();
                m_bgSprite->addChild(CCLayerColor::create(kBackgroundOverlay, size.width, size.height));
            }

            void addOutline()
            {
                using Background = std::remove_pointer_t<decltype(m_bgSprite)>;
                auto size = m_bgSprite->getContentSize();
                auto outline = Background::create("GJ_square07.png");
                outline->setContentSize(size);
                outline->setPosition({size.width / 2.f, size.height / 2.f});
                m_bgSprite->addChild(outline);
            }

            void addPanel(CCNode *parent, CCPoint center, CCSize size)
            {
                auto panel = makeRoundedRect(size, kPanelRadius, ccc4(kPanelTint.r, kPanelTint.g, kPanelTint.b, 255));
                panel->setPosition(center);
                parent->addChild(panel, -1);
            }

            void selectPage(int page)
            {
                if (page == m_page)
                    return;
                m_page = page;
                s_lastPage = page;
                rebuildLater();
            }

            void addSidebar()
            {
                auto menu = CCMenu::create();
                menu->setPosition({0.f, 0.f});
                m_pageRoot->addChild(menu);
                for (int i = 0; i < kPageCount; ++i)
                {
                    auto sprite = makeSidebarSprite(kPageNames[i], i == m_page);
                    sprite->setScale(kTabButtonScale);
                    auto button = CCMenuItemExt::createSpriteExtra(sprite, [this, i](CCMenuItemSpriteExtra *)
                                                                   { selectPage(i); });
                    button->setPosition({m_layout.tabX, m_layout.sidebarFirstY - static_cast<float>(i) * m_layout.sidebarSpacing});
                    menu->addChild(button);
                }
            }

            void onRebuild(float)
            {
#ifndef GEODE_IS_MOBILE
                cancelOpenKeyCapture();
#endif
                m_pageRoot->removeAllChildren();
                populate();
                handleTouchPriority(this);
            }

            void rebuildLater()
            {
                scheduleOnce(schedule_selector(SettingsPopup::onRebuild), 0.f);
            }

            CCMenu *newRow()
            {
                auto row = CCMenu::create();
                row->ignoreAnchorPointForPosition(false);
                row->setContentSize({kRowWidth - kRowPadLeft, kRowHeight});
                row->setLayout(RowLayout::create()
                                   ->setAxisAlignment(AxisAlignment::Start)
                                   ->setAutoScale(false)
                                   ->setGap(kRowGap));
                row->setPosition({m_rowX + kRowPadLeft / 2.f, m_rowY - static_cast<float>(m_rowIndex) * kRowSpacing});
                ++m_rowIndex;
                m_rowParent->addChild(row);
                return row;
            }

            CCMenuItemSpriteExtra *makeInfoButton(char const *label, char const *info)
            {
                return CCMenuItemExt::createSpriteExtraWithFrameName("GJ_infoIcon_001.png", 0.5f * kSettingScale, [label, info](CCMenuItemSpriteExtra *)
                                                                          { FLAlertLayer::create(label, info, "OK")->show(); });
            }

            CCMenu *toggleRow(char const *label, char const *key, std::optional<bool> fallback,
                              char const *info = nullptr)
            {
                auto row = newRow();
                auto toggler = CCMenuItemExt::createTogglerWithStandardSprites(0.6f * kSettingScale, [this, key](CCMenuItemToggler *t)
                                                                               {
                    auto on = !t->isToggled();
                    Mod::get()->setSavedValue<bool>(key, on);
                    applySettings();
                    if (std::string_view(key) == "line-trail")
                        rebuildLater();
                });
                if (fallback)
                    toggler->toggle(Mod::get()->getSavedValue<bool>(key, *fallback));
                else
                    toggler->toggle(trailsettings::loadBool(key));
                row->addChild(toggler);
                auto text = CCLabelBMFont::create(label, "bigFont.fnt");
                fitWidth(text, 0.5f * kSettingScale, info ? kToggleLabelMax - kInfoWidth : kToggleLabelMax);
                row->addChild(text);
                if (info)
                    row->addChild(makeInfoButton(label, info));
                return row;
            }

            void addChoice(char const *label, char const *key, char const *fallback,
                           std::vector<std::string> const &options, bool geodeSetting = false,
                           char const *info = nullptr)
            {
                auto row = newRow();
                auto text = CCLabelBMFont::create(fmt::format("{}:", label).c_str(), "bigFont.fnt");
                auto longest = std::max_element(options.begin(), options.end(), [](auto const &a, auto const &b)
                                                { return a.size() < b.size(); });
                auto value = CCLabelBMFont::create(longest->c_str(), "bigFont.fnt");

                auto indexOf = [options, key, fallback, geodeSetting]
                {
                    auto mod = Mod::get();
                    auto current = geodeSetting ? mod->getSettingValue<std::string>(key)
                                                : mod->getSavedValue<std::string>(key, fallback);
                    auto it = std::find(options.begin(), options.end(), current);
                    return it == options.end() ? 0 : static_cast<int>(it - options.begin());
                };
                auto step = [row, value, options, key, indexOf, geodeSetting](int delta)
                {
                    auto count = static_cast<int>(options.size());
                    auto next = (indexOf() + delta + count) % count;
                    if (geodeSetting)
                        Mod::get()->setSettingValue<std::string>(key, options[next]);
                    else
                        Mod::get()->setSavedValue<std::string>(key, options[next]);
                    value->setString(options[next].c_str());
                    row->updateLayout();
                    applySettings();
                };

                auto left = CCMenuItemExt::createSpriteExtraWithFrameName("edit_leftBtn_001.png", 0.6f * kSettingScale, [step](CCMenuItemSpriteExtra *)
                                                                          { step(-1); });
                auto right = CCMenuItemExt::createSpriteExtraWithFrameName("edit_rightBtn_001.png", 0.6f * kSettingScale, [step](CCMenuItemSpriteExtra *)
                                                                           { step(1); });
                row->addChild(left);
                row->addChild(text);
                if (info)
                {
                    auto infoButton = makeInfoButton(label, info);
                    auto controlsWidth = left->getScaledContentSize().width + right->getScaledContentSize().width +
                                         infoButton->getScaledContentSize().width + 4.f * kRowGap;
                    auto textWidth = text->getContentSize().width + value->getContentSize().width;
                    auto scale = std::min(0.5f * kSettingScale, (row->getContentSize().width - controlsWidth) / textWidth);
                    text->setScale(scale);
                    value->setScale(scale);
                    row->addChild(infoButton);
                }
                else
                {
                    fitWidth(text, 0.5f * kSettingScale, kChoiceLabelMax);
                    fitWidth(value, 0.5f * kSettingScale, kChoiceValueMax);
                }

                value->setString(options[indexOf()].c_str());
                row->addChild(value);
                row->addChild(right);
            }

#ifndef GEODE_IS_MOBILE
            void addOpenKey()
            {
                auto row = newRow();
                auto text = CCLabelBMFont::create("Open Menu:", "bigFont.fnt");
                text->setScale(0.5f * kSettingScale);
                row->addChild(text);

                auto sprite = ButtonSprite::create(keyName(trailsettings::loadOpenMenuKey()).c_str());
                sprite->setScale(0.6f * kSettingScale);
                Ref<ButtonSprite> shown = sprite;
                row->addChild(CCMenuItemExt::createSpriteExtra(sprite, [shown](CCMenuItemSpriteExtra *)
                                                               {
                    shown->setString("...");
                    beginOpenKeyCapture([shown](enumKeyCodes key)
                                        {
                        if (key != KEY_Escape)
                            trailsettings::saveOpenMenuKey(key);
                        shown->setString(keyName(trailsettings::loadOpenMenuKey()).c_str()); }); }));
            }
#endif

            void addFixedHighlightColors()
            {
                struct ColorOption
                {
                    char const *label;
                    char const *key;
                };
                constexpr ColorOption options[] = {
                    {"SOLID", "fixed-highlight-blue-color"},
                    {"SQUARE", "fixed-highlight-square-color"},
                    {"CIRCLE", "fixed-highlight-circle-color"},
                    {"ROTATION", "fixed-highlight-rotation-color"},
                    {"CONTACTS", "fixed-highlight-contact-color"},
                };

                constexpr float gap = 4.f;
                constexpr auto count = std::size(options);
                constexpr float cellWidth = (kRowWidth - kRowPadLeft - gap * (count - 1)) / count;
                auto colorRow = newRow();
                colorRow->setLayout(RowLayout::create()
                                        ->setAxisAlignment(AxisAlignment::Center)
                                        ->setAutoScale(false)
                                        ->setGap(gap));
                for (auto const &option : options)
                {
                    auto key = option.key;
                    auto cell = CCNode::create();
                    cell->setContentSize({cellWidth, kRowHeight});
                    cell->setAnchorPoint({0.5f, 0.5f});
                    auto swatch = CCSprite::createWithSpriteFrameName("whiteSquare60_001.png");
                    swatch->setScale(0.55f * kSettingScale);
                    swatch->setColor(trailsettings::loadColor(key));
                    swatch->setPosition({cellWidth / 2.f, kRowHeight / 2.f});
                    cell->addChild(swatch);
                    Ref<CCSprite> target = swatch;
                    colorRow->addChild(CCMenuItemExt::createSpriteExtra(cell, [key, target](CCMenuItemSpriteExtra *)
                    {
                        auto picker = ColorPickPopup::create(trailsettings::loadColor(key));
                        picker->setCallback([key, target](auto const &color)
                        {
                            ccColor3B rgb{color.r, color.g, color.b};
                            trailsettings::saveColor(key, rgb);
                            target->setColor(rgb);
                            applySettings();
                        });
                        picker->show();
                    }));
                }

                auto labelRow = newRow();
                labelRow->setLayout(RowLayout::create()
                                        ->setAxisAlignment(AxisAlignment::Center)
                                        ->setAutoScale(false)
                                        ->setGap(gap));
                for (auto const &option : options)
                {
                    auto cell = CCNode::create();
                    cell->setContentSize({cellWidth, kRowHeight});
                    cell->setAnchorPoint({0.5f, 0.5f});
                    auto label = CCLabelBMFont::create(option.label, "bigFont.fnt");
                    fitWidth(label, 0.45f * kSettingScale, cellWidth - gap);
                    label->setAnchorPoint({0.5f, 0.5f});
                    label->setPosition({cellWidth / 2.f, kRowHeight / 2.f + 3.f});
                    cell->addChild(label);
                    labelRow->addChild(cell);
                }
            }

            void addColor(CCMenu *row, char const *key)
            {
                auto swatch = CCSprite::createWithSpriteFrameName("whiteSquare60_001.png");
                swatch->setScale(kSwatchScale);
                swatch->setColor(trailsettings::loadColor(key));
                Ref<CCSprite> target = swatch;
                row->addChild(CCMenuItemExt::createSpriteExtra(swatch, [key, target](CCMenuItemSpriteExtra *)
                                                               {
                    auto picker = ColorPickPopup::create(trailsettings::loadColor(key));
                    picker->setCallback([key, target](auto const &color)
                                        {
                        ccColor3B rgb{color.r, color.g, color.b};
                        trailsettings::saveColor(key, rgb);
                        target->setColor(rgb);
                        applySettings(); });
                    picker->show(); }));
            }

            bool ccTouchBegan(CCTouch *touch, CCEvent *event) override
            {
                auto local = m_rowParent->convertToNodeSpace(touch->getLocation());
                for (size_t i = 0; i < m_layerRows.size(); ++i)
                {
                    auto row = m_layerRows[i];
                    if (row->boundingBox().containsPoint(local))
                    {
                        m_dragRow = row;
                        m_dragPos = static_cast<int>(m_layerRows.size() - 1 - i);
                        m_dragBaseY = row->getPositionY();
                        row->setZOrder(1);
                        break;
                    }
                }
                return Popup::ccTouchBegan(touch, event);
            }

            void ccTouchMoved(CCTouch *touch, CCEvent *event) override
            {
                if (!m_dragRow)
                    return Popup::ccTouchMoved(touch, event);
                m_dragRow->setPositionY(m_dragBaseY + touch->getLocation().y - touch->getStartLocation().y);
            }

            void ccTouchEnded(CCTouch *touch, CCEvent *event) override
            {
                if (!m_dragRow)
                    return Popup::ccTouchEnded(touch, event);
                auto last = static_cast<int>(m_layerRows.size()) - 1;
                auto shift = static_cast<int>(std::lround((m_dragRow->getPositionY() - m_dragBaseY) / kRowSpacing));
                auto from = m_dragPos;
                auto to = std::clamp(from + shift, 0, last);
                m_dragRow = nullptr;
                if (to != from)
                {
                    auto order = trailsettings::loadLayerOrder();
                    auto step = to > from ? 1 : -1;
                    for (int i = from; i != to; i += step)
                        std::swap(order[i], order[i + step]);
                    trailsettings::saveLayerOrder(order);
                    applySettings();
                }
                rebuildLater();
            }

            void ccTouchCancelled(CCTouch *touch, CCEvent *event) override
            {
                if (!m_dragRow)
                    return Popup::ccTouchCancelled(touch, event);
                ccTouchEnded(touch, event);
            }

            static void disableRow(CCMenu *row)
            {
                for (auto child : CCArrayExt<CCNode *>(row->getChildren()))
                {
                    if (auto item = typeinfo_cast<CCMenuItem *>(child))
                        item->setEnabled(false);
                    else if (auto input = typeinfo_cast<TextInput *>(child))
                        input->setEnabled(false);
                    else if (auto label = typeinfo_cast<CCLabelBMFont *>(child))
                        label->setColor({128, 128, 128});
                }
            }

            CCMenu *addNumber(NumberSetting const &s)
            {
                auto row = newRow();
                auto text = CCLabelBMFont::create(fmt::format("{}:", s.label).c_str(), "bigFont.fnt");
                fitWidth(text, 0.5f * kSettingScale, kNumberLabelMax);

                auto input = TextInput::create(70.f, "", "bigFont.fnt");
                input->setAlignment(Label::Alignment::Left);
                input->setScale(0.8f * kSettingScale);
                input->setLayoutOptions(AxisLayoutOptions::create()->setPrevGap(2.f));
                input->setCommonFilter(CommonFilter::Uint);
                input->setMaxCharCount(static_cast<int>(std::to_string(static_cast<int>(s.hi)).size()));
                Ref<TextInput> shown = input;

                CCLabelBMFont *unit = nullptr;
                if (!s.isInt)
                {
                    unit = CCLabelBMFont::create(s.unit, "bigFont.fnt");
                    unit->setScale(0.4f);
                    unit->setColor({170, 170, 170});
                    unit->setAnchorPoint({0.f, 0.f});
                    input->addChild(unit);
                }
                auto fitInput = [input, unit]
                {
                    auto padding = input->getPadding().x;
                    auto valueWidth = input->getContentLabel()->getContentSize().width * input->getFontScale();
                    // Keep an empty field usable while fitting populated fields to their value and unit.
                    valueWidth = std::max(12.f, valueWidth);
                    auto unitWidth = unit ? 2.f + unit->getScaledContentSize().width : 0.f;
                    input->setContentSize({padding * 2.f + valueWidth + unitWidth, input->getContentSize().height});
                    if (unit)
                        unit->setPosition({padding + valueWidth + 2.f, 3.f});
                    if (auto parent = input->getParent())
                        parent->updateLayout();
                };

                auto read = [s]
                {
                    auto mod = Mod::get();
                    auto stored = s.isInt
                                      ? static_cast<double>(trailsettings::loadInt(s.key))
                                      : mod->getSavedValue<double>(s.key, s.fallback);
                    return std::round(stored * s.scale);
                };
                auto show = [shown, read, fitInput]
                {
                    shown->setString(std::to_string(static_cast<int>(read())), false);
                    fitInput();
                };
                auto store = [s](double value)
                {
                    auto next = std::clamp(value, s.lo, s.hi);
                    if (s.isInt)
                        Mod::get()->setSavedValue<int64_t>(s.key, static_cast<int64_t>(next));
                    else
                        Mod::get()->setSavedValue<double>(s.key, next / s.scale);
                    applySettings();
                };
                auto change = [store, read, show](double delta)
                {
                    store(read() + delta);
                    show();
                };
                input->setCallback([store, fitInput](std::string const &typed)
                                   {
                    fitInput();
                    auto value = utils::numFromString<int>(typed);
                    if (value.isOk())
                        store(value.unwrap()); });
                show();

                row->addChild(CCMenuItemExt::createSpriteExtraWithFrameName("edit_leftBtn_001.png", 0.6f * kSettingScale, [change, s](CCMenuItemSpriteExtra *)
                                                                            { change(-s.step); }));
                row->addChild(text);
                row->addChild(input);
                row->addChild(CCMenuItemExt::createSpriteExtraWithFrameName("edit_rightBtn_001.png", 0.6f * kSettingScale, [change, s](CCMenuItemSpriteExtra *)
                                                                            { change(s.step); }));
                return row;
            }

            void addTitleResetButton()
            {
                auto sprite = ButtonSprite::create("Reset");
                sprite->setScale(kResetScale);
                auto button = CCMenuItemExt::createSpriteExtra(sprite, [this](CCMenuItemSpriteExtra *)
                                                               {
                    createQuickPopup("Reset", "Reset all settings to their default values?", "Cancel", "Reset",
                                     [this](FLAlertLayer *, bool confirmed)
                                     {
                                         if (!confirmed)
                                             return;
                                         trailsettings::resetAll();
                                         applySettings();
                                         rebuildLater();
                                     }); });

                button->setPosition({m_title->getPositionX() + (m_layout.popupW - sprite->getScaledContentSize().width) / 2.f - kResetMargin,
                                     m_title->getPositionY()});
                auto menu = CCMenu::create();
                menu->setPosition({0.f, 0.f});
                menu->addChild(button);
                m_title->getParent()->addChild(menu);
            }

            ScrollLayer *beginScroll(int rows)
            {
                auto height = static_cast<float>(rows) * kRowSpacing + 4.f;
                auto scroll = ScrollLayer::create(CCSize{m_layout.contentW, m_layout.contentH}, true, true);
                scroll->ignoreAnchorPointForPosition(false);
                scroll->setAnchorPoint({0.f, 0.f});
                scroll->setPosition({m_layout.contentX - m_layout.contentW / 2.f, m_layout.contentY - m_layout.contentH / 2.f});
                scroll->m_contentLayer->setContentSize({m_layout.contentW, height});
                m_pageRoot->addChild(scroll);
                m_rowParent = scroll->m_contentLayer;
                m_rowX = m_layout.contentW / 2.f;
                m_rowY = height - kRowHeight / 2.f;
                return scroll;
            }

            void endScroll(ScrollLayer *scroll)
            {
                scroll->scrollToTop();
                auto bar = Scrollbar::create(scroll, Scrollbar::Style::GDScrollbar);
                bar->setPosition({m_layout.contentX + m_layout.contentW / 2.f - kScrollbarInset, m_layout.contentY});
                m_pageRoot->addChild(bar);
            }

            void populate()
            {
                m_rowIndex = 0;
                m_layerRows.clear();
                m_rowParent = m_pageRoot;
                m_rowX = m_layout.contentX;
                m_rowY = m_layout.firstRowY;
                addSidebar();
                auto lineTrail = trailsettings::loadBool("line-trail");

                switch (m_page)
                {
                case 0: // General
                {
                    toggleRow("Hitbox Trail", "hitbox-trail-enabled", true);
                    toggleRow("Show on Death", "hitbox-trail-on-death", true);
                    toggleRow("Always Show", "always-show-hitbox-trail", false);
                    toggleRow("Only Player", "only-player-enabled", false);
                    toggleRow("Only Click", "only-click-enabled", false);
                    toggleRow("Mod Detection", "mod-detection", true,
                              "Automatically turns on the hitbox trail when Show Hitboxes is enabled in MegaHack, QOLMod, or Eclipse.");
                    break;
                }

                case 1: // Layers
                {
                    auto order = trailsettings::loadLayerOrder();
                    constexpr int kLast = static_cast<int>(kHitboxLayerCount) - 1;
                    for (int pos = kLast; pos >= 0; --pos)
                    {
                        auto row = toggleRow(trailsettings::layerLabel(order[pos]), enabledKeyOf(order[pos]), true,
                                             layerInfoOf(order[pos]));
                        addColor(row, colorKeyOf(order[pos]));
                        m_layerRows.push_back(row);
                    }

                    toggleRow("Global Layer Order", "global-layer-order", false,
                              "Draws hitboxes in layer order across the whole trail.");
                    break;
                }

                case 2: // Trail
                {
                    addNumber({"Length", "trail-length", 240, 1, 10, 1, 1024, true});
                    toggleRow("Unlimited", "trail-no-limit", false,
                              "Uses camera culling during gameplay. The full trail is shown when you enter the editor.");
                    auto opacity = addNumber({"Opacity", "opacity", 1.0, 100, 5, 0, 100, false});
                    if (lineTrail)
                        disableRow(opacity);
                    addNumber({"Thickness", "thickness", 1.0, 100, 5, 1, 200, false});
                    break;
                }

                case 3: // Clicks
                {
                    auto clicks = toggleRow("Color Clicks", "color-clicks", true,
                                            "Colors hitboxes on press and release. "
                                            "For sub-tick inputs, adds a hitbox at the input position.");
                    addColor(clicks, "click-color");
                    addColor(clicks, "release-color");
                    toggleRow("Draw on Top", "click-release-on-top", true);
                    auto held = toggleRow("Color when Held", "color-when-held", true);
                    addColor(held, "hold-color");
                    toggleRow("Solid Hitbox Color Clicks", "blue-hitbox-color-clicks", false);
                    break;
                }

                case 4: // Visuals
                {
                    auto fill = toggleRow("Fill Hitbox", "fill-hitbox", false);
                    auto fillOpacity = addNumber({"Fill Opacity", "fill-opacity", 0.25, 100, 5, 0, 100, false});
                    auto fade = toggleRow("Fade with Age", "fade-with-age", false);
                    auto fadeTime = addNumber({"Fade Time", "fade-duration", trailfade::kDefaultDuration, 1000, 50, 50, 60000, false, "ms"});
                    if (lineTrail)
                        for (auto row : {fill, fillOpacity, fade, fadeTime})
                            disableRow(row);
                    auto line = toggleRow("Line Trail", "line-trail", false,
                                          "Shows the hitbox trail as a line and clicks as dots.");
                    addColor(line, "line-trail-color");
                    break;
                }

                case 5: // Thickness
                {
                    auto scroll = beginScroll(static_cast<int>(trailsettings::kThicknessEntries.size()));
                    for (size_t group = 0; group < trailsettings::kThicknessEntries.size(); group += 4)
                        for (auto offset : {1u, 0u, 2u, 3u})
                        {
                            auto const &entry = trailsettings::kThicknessEntries[group + offset];
                            addNumber({entry.label, entry.key, entry.fallback, 100, 10, 1, 1000, false});
                        }
                    endScroll(scroll);
                    break;
                }

                case 6: // Highlight
                {
                    toggleRow("Highlight Collisions", "highlight-collisions", true,
                              "Highlights death contacts, including deaths prevented by Noclip.");
                    toggleRow("Highlight Contacts", "highlight-contacts", false,
                              "Highlights non-lethal contacts (e.g., orbs, portals, triggers, slopes).");
                    addFixedHighlightColors();
                    toggleRow("Complementary Highlight Color", trailsettings::kComplementaryHighlightColorKey,
                              std::nullopt,
                              "Uses the opposite of the hitbox color for highlights. "
                              "When off, uses the colors selected above.");
                    break;
                }

#ifndef GEODE_IS_MOBILE
                default: // Menu
                    addOpenKey();
                    addChoice("Menu Font", "menu-font", "Ubuntu Mono", {"DejaVu Sans Mono", "Ubuntu Mono", "Hack", "Liberation Mono"});
                    addChoice("Open Settings Via", trailsettings::kOpenSettingsViaKey, trailsettings::kDefaultOpenSettingsVia,
                              {"Keybind", "Pause Menu", "Both"}, true,
                              "You can also change this in the Geode mod settings.");
                    break;
#endif
                }

                for (auto child : CCArrayExt<CCNode *>(m_rowParent->getChildren()))
                    child->updateLayout();
            }
        };
    }

    void showTrailSettings()
    {
        if (auto popup = SettingsPopup::create())
            popup->show();
    }
}
