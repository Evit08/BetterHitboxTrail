#include "ModDetection.hpp"

#include <Geode/Geode.hpp>
#include <Geode/loader/Loader.hpp>
#include <Geode/utils/file.hpp>
#include <matjson.hpp>
#include <asp/fs/fs.hpp>
#include <eclipse.eclipse-menu/config.hpp>
#include <optional>
#ifdef GEODE_IS_WINDOWS
#include "TrailNode.hpp"
#include <Geode/loader/GameEvent.hpp>
#include <Windows.h>
#include <compare>
#include <cstddef>
#include <functional>
#include <unordered_map>

// Match the callback parameter in Mega Hack's ext/hackpro/basic_types.h.
namespace hackpro
{
    class Tag
    {
    public:
        explicit constexpr Tag(std::size_t n) noexcept : m_tag(n) {}
        constexpr Tag() noexcept : Tag(0) {}

        [[nodiscard]] constexpr std::size_t get() const noexcept { return m_tag; }

        constexpr auto operator<=>(const Tag &) const noexcept = default;

    private:
        std::size_t m_tag;
    };
}
#endif

using namespace geode::prelude;

namespace hitboxtrail::qolRuntime
{
    bool isEnabled(Mod &mod, std::string const &id)
    {
#ifdef GEODE_IS_WINDOWS
        struct QolModule;
        struct ModuleExports
        {
            QolModule *(__cdecl *getByID)(std::string) = nullptr;
            bool(__cdecl *getRealEnabled)(QolModule *) = nullptr;
        };
        // QOLMod exports its internal module methods in the Windows build.
        static auto const exports = []
        {
            ModuleExports result;
            if (auto dll = GetModuleHandleW(L"thesillydoggo.qolmod.dll"))
            {
                result.getByID = reinterpret_cast<decltype(result.getByID)>(GetProcAddress(
                    dll, "?getByID@Module@@SAPEAV1@V?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z"));
                result.getRealEnabled = reinterpret_cast<decltype(result.getRealEnabled)>(GetProcAddress(
                    dll, "?getRealEnabled@Module@@QEAA_NXZ"));
            }
            return result;
        }();
        if (exports.getByID && exports.getRealEnabled)
        {
            static std::unordered_map<std::string, QolModule *> modules;
            auto &module = modules[id];
            if (!module)
                module = exports.getByID(id);
            if (module)
                return exports.getRealEnabled(module);
        }
#endif
        return !mod.getSavedValue<bool>("safe-mode/disable-cheats-ui_enabled") &&
               mod.getSavedValue<bool>(id + "_enabled");
    }
}

namespace hitboxtrail::megaHackRuntime
{
    std::optional<bool> isEnabled([[maybe_unused]] std::string const &key)
    {
#ifdef GEODE_IS_WINDOWS
        using Query = bool(__cdecl *)(std::string const &);
        static auto const query = []() -> Query
        {
            auto module = GetModuleHandleA("absolllute.megahack.dll");
            return module ? reinterpret_cast<Query>(GetProcAddress(
                module,
                "?isHackEnabled@extensions@hackpro@@YA_NAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z")) : nullptr;
        }();
        if (query)
            return query(key);
#endif
        return std::nullopt;
    }

    std::optional<double> getDecimal([[maybe_unused]] std::string const &key)
    {
#ifdef GEODE_IS_WINDOWS
        using Query = double(__cdecl *)(std::string const &);
        static auto const query = []() -> Query
        {
            auto module = GetModuleHandleA("absolllute.megahack.dll");
            return module ? reinterpret_cast<Query>(GetProcAddress(
                module,
                "??$getConfigVar@N@extensions@hackpro@@YANAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@@Z")) : nullptr;
        }();
        if (query)
            return query(key);
#endif
        return std::nullopt;
    }
}

namespace hitboxtrail::eclipseRuntime
{
    std::optional<bool> getBool(std::string_view key)
    {
        // The public getters return their defaults when the API is unavailable.
        if (!eclipse::__internal__::getVTable().Config_getBoolInternal)
            return std::nullopt;
        return eclipse::config::getInternal<bool>(key, false);
    }

    std::optional<double> getDouble(std::string_view key, double defaultValue)
    {
        if (!eclipse::__internal__::getVTable().Config_getDoubleInternal)
            return std::nullopt;
        return eclipse::config::getInternal<double>(key, defaultValue);
    }
}

namespace hitboxtrail::ModDetection
{
    namespace
    {
        const std::string kMegaHackShowHitboxes = "LEVEL/SHOW_HITBOXES/HACK_SHOW_HITBOXES";
        constexpr auto kEclipseShowHitboxes = "level.showhitboxes";

        size_t tick = 30;
        bool qolCached = false;
        bool megaHackCached = false;
        bool eclipseCached = false;
        bool eclKnown = false;
        bool eclShow = false;
        std::optional<asp::SystemTime> eclTime;
        std::optional<bool> megaHackSaved;
        std::optional<asp::SystemTime> megaHackTime;

#ifdef GEODE_IS_WINDOWS
        void onMegaHackShowHitboxesChanged(hackpro::Tag, bool const &)
        {
            queueInMainThread([]
            {
                auto editor = typeinfo_cast<LevelEditorLayer *>(GJBaseGameLayer::get());
                if (editor && editor->m_playbackMode != PlaybackMode::Playing)
                    if (auto trail = getTrail(editor))
                        trail->refreshModVisibility(editor);
            });
        }

        $on_game(Loaded)
        {
            auto module = GetModuleHandleA("absolllute.megahack.dll");
            if (!module)
                return;

            using HackListener = std::function<void(hackpro::Tag, bool const &)>;
            using RegisterHackListener = void(__cdecl *)(std::string const &, HackListener);
            auto registerListener = reinterpret_cast<RegisterHackListener>(GetProcAddress(
                module,
                "?registerHackListener@extensions@hackpro@@YAXAEBV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@V?$function@$$A6AXVTag@hackpro@@AEB_N@Z@4@@Z"));
            if (registerListener)
                registerListener(kMegaHackShowHitboxes, onMegaHackShowHitboxesChanged);
        }
#endif

        bool megaHackLoaded()
        {
            static auto const loaded = Loader::get()->isModLoaded("absolllute.megahack");
            return loaded;
        }

        void syncMegaHackFile()
        {
            auto mod = Loader::get()->getLoadedMod("absolllute.megahack");
            if (!mod)
            {
                megaHackSaved.reset();
                return;
            }
            auto path = mod->getSaveDir() / "v9" / "hackpro.json";
            auto meta = asp::fs::metadata(path);
            if (!meta)
            {
                megaHackSaved.reset();
                megaHackTime.reset();
                return;
            }
            auto writeTime = meta.unwrap().modifiedAt;
            if (megaHackTime == writeTime)
                return;

            megaHackSaved.reset();
            auto json = utils::file::readJson(path);
            if (json && json.unwrap().isObject())
            {
                auto root = json.unwrap();
                if (root.contains("PROFILE") && root.contains("PROFILES") &&
                    root["PROFILES"].isObject())
                {
                    auto profile = root["PROFILE"].asString();
                    if (profile && root["PROFILES"].contains(profile.unwrap()))
                    {
                        auto hacks = root["PROFILES"][profile.unwrap()].asArray();
                        if (hacks)
                        {
                            megaHackSaved = false;
                            for (auto const &hack : hacks.unwrap())
                            {
                                auto name = hack.asString();
                                if (name && name.unwrap() == kMegaHackShowHitboxes)
                                {
                                    megaHackSaved = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            megaHackTime = writeTime;
        }

        void syncFile(asp::fs::PathView path, std::optional<asp::SystemTime> &lastWrite,
                      bool &known, bool &value, std::string const &key)
        {
            auto meta = asp::fs::metadata(path);
            if (!meta)
            {
                value = false;
                known = false;
                return;
            }
            auto writeTime = meta.unwrap().modifiedAt;
            if (known && writeTime == lastWrite)
                return;
            auto json = utils::file::readJson(path);
            if (!json)
                return;
            auto root = json.unwrap();
            value = root.isObject() && root.contains(key) && root[key].asBool().unwrapOr(false);
            lastWrite = writeTime;
            known = true;
        }
    }

    bool enabled()
    {
        auto loaded = megaHackLoaded();
        auto runtimeShow = loaded ? megaHackRuntime::isEnabled(kMegaHackShowHitboxes) : std::nullopt;
        auto eclipseMod = Loader::get()->getLoadedMod("eclipse.eclipse-menu");
        auto eclipseShow = eclipseMod ? eclipseRuntime::getBool(kEclipseShowHitboxes) : std::nullopt;
        if (++tick >= 30)
        {
            tick = 0;
            if (loaded && !runtimeShow.has_value())
                syncMegaHackFile();
            if (eclipseMod && !eclipseShow.has_value())
            {
                syncFile(eclipseMod->getSaveDir() / "config.json", eclTime, eclKnown,
                         eclShow, kEclipseShowHitboxes);
            }
        }
        auto qolmod = Loader::get()->getLoadedMod("thesillydoggo.qolmod");
        qolCached = qolmod && qolRuntime::isEnabled(*qolmod, "show-hitboxes");
        eclipseCached = eclipseMod && eclipseShow.value_or(eclShow);
        megaHackCached = loaded && runtimeShow.value_or(megaHackSaved.value_or(false));
        return qolCached || megaHackCached || eclipseCached;
    }

    void refresh() { tick = 30; }

    bool changed()
    {
        auto before = qolCached || megaHackCached || eclipseCached;
        refresh();
        return enabled() != before;
    }
}
