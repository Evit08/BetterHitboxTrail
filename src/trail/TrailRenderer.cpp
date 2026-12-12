#include "TrailRenderer.hpp"

namespace hitboxtrail::trailrenderer
{
    std::vector<cocos2d::CCPoint> const &TrailRenderer::lineReleaseCenters(
        std::deque<TrailState> const &player1States, std::deque<TrailState> const &player2States,
        trailsettings::RenderSettings const &settings, std::optional<cocos2d::CCRect> const &visible,
        size_t length)
    {
        m_releaseCenters.clear();
        auto collect = [this](cocos2d::CCPoint centre, cocos2d::ccColor4F, bool release)
        {
            if (release)
                m_releaseCenters.push_back(centre);
        };
        visitLineMarkers(recentStates(player1States, length), settings, visible, collect);
        visitLineMarkers(recentStates(player2States, length), settings, visible, collect);
        std::ranges::sort(m_releaseCenters, {}, &cocos2d::CCPoint::x);
        return m_releaseCenters;
    }

    cocos2d::ccColor4F TrailRenderer::trailColor(TrailState::Click click, cocos2d::ccColor4F base,
                                                 bool colorClicks, trailsettings::RenderSettings const &settings,
                                                 bool hitboxColors)
    {
        auto color = base;
        if (colorClicks)
        {
            switch (click)
            {
            case TrailState::Click::Press:
                color = settings.pressCol;
                break;
            case TrailState::Click::Release:
                color = settings.releaseCol;
                break;
            default:
                break;
            }
        }
        if (click == TrailState::Click::Hold && hitboxColors && settings.colorHeld)
            color = settings.holdCol;
        return color;
    }

    TrailRenderer::LayerColors TrailRenderer::layerColors(TrailState const &state, cocos2d::ccColor4F base,
                                                          bool colorClicks, float age,
                                                          trailsettings::RenderSettings const &settings,
                                                          bool hitboxColors)
    {
        auto outline = trailColor(state, base, colorClicks, settings, hitboxColors);
        auto fill = outline;
        auto fade = age * age;
        fill.a = settings.fillOn && state.effects.fill ? settings.fillAlpha * fade * fade * fade : 0.f;
        outline.a = settings.opacity * fade;
        return {fill, outline};
    }
}
