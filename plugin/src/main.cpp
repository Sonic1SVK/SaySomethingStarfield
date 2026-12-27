#include "SFSE/SFSE.h"
#include "RE/Starfield.h"

#include "ba2.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <sstream>
#include <thread>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr std::string_view kPluginName = "SaySomethingStarfield";
    constexpr std::string_view kPluginVersion = "1.0.0";
    constexpr std::string_view kEspName = "SaySomethingStarfield.esm";

    // EditorIDs from SaySomethingStarfield.esm
    constexpr std::string_view kGlobVoiceMode = "SSF_Glob_VoiceMode";
    constexpr std::string_view kGlobSpeakChance = "SSF_Glob_SpeakChance";
    constexpr std::string_view kGlobCooldown = "SSF_Glob_Cooldown";

    enum class VoiceMode : int
    {
        Off = 0,
        FemaleEvenToned = 1,
        MaleEvenToned = 2,
        PlayerVoiceFemale = 3,
        PlayerVoiceMale = 4,
        RandomSupported = 5,
    };

    struct VoiceRow
    {
        std::string plugin;
        std::string category;
        std::string voiceType;
        std::string wemPath;
        std::string dialogue;
    };

    struct Settings
    {
        bool enabled{ true };
        int voiceMode{ 1 };      // 0..5
        int speakChance{ 100 };  // 0..100
        int cooldownSeconds{ 5 }; // 0..60
        std::string wwiseEventName{ "Play_Dialogue" };
        std::uint32_t wwiseEventIdHex{ 0 }; // optional override
        bool logVerbose{ false };
    };

    struct State
    {
        std::mutex mtx;
        Settings settings;
        std::vector<VoiceRow> rows;
        std::unordered_map<std::string, std::vector<std::size_t>> byVoiceType;
        std::chrono::steady_clock::time_point lastPlay{};
        bool hasPlayed{ false };
        std::mt19937 rng{ std::random_device{}() };
        std::atomic<bool> globalsCached{ false };
        RE::TESGlobal* globVoiceMode{ nullptr };
        RE::TESGlobal* globSpeakChance{ nullptr };
        RE::TESGlobal* globCooldown{ nullptr };
        std::filesystem::path dataDir;
    };

    State g_state;

    std::string Trim(std::string s)
    {
        auto isWs = [](unsigned char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
        while (!s.empty() && isWs(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
        while (!s.empty() && isWs(static_cast<unsigned char>(s.back()))) s.pop_back();
        return s;
    }

    std::string ToLower(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    std::vector<std::string> ParseCsvLine(const std::string& line)
    {
        std::vector<std::string> out;
        std::string cur;
        bool inQuotes = false;
        for (std::size_t i = 0; i < line.size(); ++i) {
            char c = line[i];
            if (inQuotes) {
                if (c == '"') {
                    if (i + 1 < line.size() && line[i + 1] == '"') {
                        cur.push_back('"');
                        ++i;
                    } else {
                        inQuotes = false;
                    }
                } else {
                    cur.push_back(c);
                }
            } else {
                if (c == ',') {
                    out.push_back(cur);
                    cur.clear();
                } else if (c == '"') {
                    inQuotes = true;
                } else {
                    cur.push_back(c);
                }
            }
        }
        out.push_back(cur);
        return out;
    }

    std::filesystem::path DetectDataDir()
    {
        try {
            std::filesystem::path cwd = std::filesystem::current_path();
            // Common case: game root cwd.
            if (std::filesystem::exists(cwd / "Data" / "Starfield.esm")) return cwd / "Data";
            if (std::filesystem::exists(cwd / "Starfield.esm")) return cwd;
            // Fallback: relative to DLL location is not trivial here; use cwd/Data.
            return cwd / "Data";
        } catch (...) {
            return std::filesystem::path("Data");
        }
    }

    std::unordered_map<std::string, std::string> LoadIni(const std::filesystem::path& path)
    {
        std::unordered_map<std::string, std::string> kv;
        std::ifstream in(path);
        if (!in.is_open()) return kv;
        std::string line;
        while (std::getline(in, line)) {
            line = Trim(line);
            if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            auto key = Trim(line.substr(0, eq));
            auto val = Trim(line.substr(eq + 1));
            kv[ToLower(key)] = val;
        }
        return kv;
    }

    int ParseInt(const std::unordered_map<std::string, std::string>& kv, const char* key, int def)
    {
        auto it = kv.find(ToLower(key));
        if (it == kv.end() || it->second.empty()) return def;
        try { return std::stoi(it->second); } catch (...) { return def; }
    }

    std::uint32_t ParseHexU32(const std::unordered_map<std::string, std::string>& kv, const char* key, std::uint32_t def)
    {
        auto it = kv.find(ToLower(key));
        if (it == kv.end() || it->second.empty()) return def;
        try {
            auto s = it->second;
            if (s.size() > 2 && (s[0] == '0') && (s[1] == 'x' || s[1] == 'X')) s = s.substr(2);
            return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16));
        } catch (...) { return def; }
    }

    std::string ParseString(const std::unordered_map<std::string, std::string>& kv, const char* key, std::string def)
    {
        auto it = kv.find(ToLower(key));
        if (it == kv.end()) return def;
        return it->second;
    }

    bool ParseBool(const std::unordered_map<std::string, std::string>& kv, const char* key, bool def)
    {
        auto it = kv.find(ToLower(key));
        if (it == kv.end()) return def;
        auto v = ToLower(Trim(it->second));
        if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
        if (v == "0" || v == "false" || v == "no" || v == "off") return false;
        return def;
    }

    void LoadSettings()
    {
        std::scoped_lock lock(g_state.mtx);
        g_state.dataDir = DetectDataDir();
        auto iniPath = g_state.dataDir / "SFSE" / "Plugins" / "SaySomethingStarfield.ini";
        auto kv = LoadIni(iniPath);
        g_state.settings.enabled = ParseBool(kv, "Enabled", true);
        g_state.settings.voiceMode = std::clamp(ParseInt(kv, "VoiceMode", 1), 0, 5);
        g_state.settings.speakChance = std::clamp(ParseInt(kv, "SpeakChance", 100), 0, 100);
        g_state.settings.cooldownSeconds = std::clamp(ParseInt(kv, "CooldownSeconds", 5), 0, 3600);
        g_state.settings.wwiseEventName = ParseString(kv, "WwiseEventName", "Play_Dialogue");
        g_state.settings.wwiseEventIdHex = ParseHexU32(kv, "WwiseEventIDHex", 0);
        g_state.settings.logVerbose = ParseBool(kv, "LogVerbose", false);
        REX::INFO("{}: settings loaded (enabled={}, mode={}, chance={}, cooldown={}, event='{}', eventHex=0x{:X}, ini={})",
            kPluginName,
            g_state.settings.enabled,
            g_state.settings.voiceMode,
            g_state.settings.speakChance,
            g_state.settings.cooldownSeconds,
            g_state.settings.wwiseEventName,
            g_state.settings.wwiseEventIdHex,
            iniPath.string());
    }

    void LoadVoiceIndex()
    {
        std::scoped_lock lock(g_state.mtx);
        g_state.rows.clear();
        g_state.byVoiceType.clear();

        // Preferred location: Data/SFSE/Plugins/SaySomethingStarfield/voice_index.csv
        // Fallbacks: next to plugin ini, or Data/voice_index.csv
        const std::vector<std::filesystem::path> candidates = {
            g_state.dataDir / "SFSE" / "Plugins" / "SaySomethingStarfield" / "voice_index.csv",
            g_state.dataDir / "SFSE" / "Plugins" / "voice_index.csv",
            g_state.dataDir / "voice_index.csv",
        };

        std::filesystem::path used;
        for (const auto& p : candidates) {
            if (std::filesystem::exists(p)) { used = p; break; }
        }
        if (used.empty()) {
            REX::WARN("{}: voice_index.csv not found. Looked in Data/SFSE/Plugins/SaySomethingStarfield/ and Data/SFSE/Plugins/.", kPluginName);
            return;
        }

        std::ifstream in(used);
        if (!in.is_open()) {
            REX::WARN("{}: could not open voice_index.csv: {}", kPluginName, used.string());
            return;
        }

        std::string headerLine;
        if (!std::getline(in, headerLine)) return;
        auto header = ParseCsvLine(headerLine);
        auto idxOf = [&](const char* name) -> int {
            for (std::size_t i = 0; i < header.size(); ++i) {
                if (ToLower(Trim(header[i])) == ToLower(name)) return static_cast<int>(i);
            }
            return -1;
        };
        const int iPlugin = idxOf("Plugin");
        const int iCategory = idxOf("Category");
        const int iVoiceType = idxOf("VoiceType");
        const int iWemPath = idxOf("WemPath");
        const int iDialogue = idxOf("Dialogue");
        if (iPlugin < 0 || iCategory < 0 || iVoiceType < 0 || iWemPath < 0 || iDialogue < 0) {
            REX::WARN("{}: voice_index.csv missing required columns.", kPluginName);
            return;
        }

        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            auto cols = ParseCsvLine(line);
            auto get = [&](int i) -> std::string {
                return (i >= 0 && static_cast<std::size_t>(i) < cols.size()) ? Trim(cols[static_cast<std::size_t>(i)]) : std::string{};
            };
            VoiceRow row{ get(iPlugin), get(iCategory), get(iVoiceType), get(iWemPath), get(iDialogue) };
            if (row.voiceType.empty() || row.wemPath.empty()) continue;
            const std::size_t idx = g_state.rows.size();
            g_state.rows.push_back(std::move(row));
            g_state.byVoiceType[ToLower(g_state.rows.back().voiceType)].push_back(idx);
        }

        REX::INFO("{}: loaded {} voice rows from {}", kPluginName, g_state.rows.size(), used.string());
        for (const auto& [k, v] : g_state.byVoiceType) {
            REX::INFO("{}:   {} -> {} lines", kPluginName, k, v.size());
        }
    }

    void CacheGlobals()
    {
        // Must be called on main thread (game thread).
        auto* vm = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobVoiceMode);
        auto* vc = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobSpeakChance);
        auto* cd = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobCooldown);
        std::scoped_lock lock(g_state.mtx);
        g_state.globVoiceMode = vm;
        g_state.globSpeakChance = vc;
        g_state.globCooldown = cd;
        g_state.globalsCached = (vm || vc || cd);
        REX::INFO("{}: globals cached (VoiceMode={}, Chance={}, Cooldown={})",
            kPluginName,
            vm ? std::to_string(vm->GetValue()) : std::string("missing"),
            vc ? std::to_string(vc->GetValue()) : std::string("missing"),
            cd ? std::to_string(cd->GetValue()) : std::string("missing"));
    }

    int ReadGlobalInt(RE::TESGlobal* g, int fallback)
    {
        if (!g) return fallback;
        return static_cast<int>(std::lround(g->GetValue()));
    }

    bool IsPlayerFemale()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return false;
        auto* npc = player->GetNPC();
        if (!npc) return false;
        return npc->IsFemale();
    }

    std::string ResolveVoiceTypeForMode(int mode)
    {
        switch (static_cast<VoiceMode>(mode)) {
        case VoiceMode::FemaleEvenToned: return "GenericFemaleEvenToned";
        case VoiceMode::MaleEvenToned: return "GenericMaleEvenToned";
        case VoiceMode::PlayerVoiceFemale: return "PlayerVoiceFemale01";
        case VoiceMode::PlayerVoiceMale: return "PlayerVoiceMale01";
        case VoiceMode::RandomSupported: {
            static const std::vector<std::string> all = {
                "GenericFemaleEvenToned", "GenericMaleEvenToned", "PlayerVoiceFemale01", "PlayerVoiceMale01"
            };
            std::scoped_lock lock(g_state.mtx);
            std::uniform_int_distribution<std::size_t> dist(0, all.size() - 1);
            return all[dist(g_state.rng)];
        }
        case VoiceMode::Off:
        default:
            return {};
        }
    }

    bool ShouldTriggerForMenu(std::string_view menuName, int mode)
    {
        // Supported triggers per request: BarterMenu, DialogueMenu, DataMenu.
        if (menuName != "BarterMenu" && menuName != "DialogueMenu" && menuName != "DataMenu") {
            return false;
        }
        if (mode <= 0) return false;
        return true;
    }

    std::optional<VoiceRow> PickLine(const std::string& voiceType)
    {
        std::scoped_lock lock(g_state.mtx);
        auto it = g_state.byVoiceType.find(ToLower(voiceType));
        if (it == g_state.byVoiceType.end() || it->second.empty()) return std::nullopt;
        std::uniform_int_distribution<std::size_t> dist(0, it->second.size() - 1);
        const auto rowIdx = it->second[dist(g_state.rng)];
        return g_state.rows[rowIdx];
    }

    std::optional<std::vector<std::uint8_t>> ReadFileBytes(const std::filesystem::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) return std::nullopt;
        in.seekg(0, std::ios::end);
        const auto size = in.tellg();
        if (size <= 0) return std::nullopt;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        in.seekg(0, std::ios::beg);
        in.read(reinterpret_cast<char*>(bytes.data()), size);
        if (!in) return std::nullopt;
        return bytes;
    }

    // Worker thread only: owns the archive cache, so no lock is held during disk I/O.
    std::optional<std::vector<std::uint8_t>> LoadWemBytes(const std::string& wemPath)
    {
        const auto dataDir = g_state.dataDir;  // written once, before the worker starts

        // 1) Loose file in Data/ (useful for dev/testing).
        const auto loose = dataDir / std::filesystem::path(ba2::Normalize(wemPath));
        if (std::filesystem::exists(loose)) {
            return ReadFileBytes(loose);
        }

        // 2) Voice BA2 archives. The patch archive goes first so that it overrides the others.
        static std::unordered_map<std::string, ba2::Archive> cache;
        for (const char* name : { "Starfield - VoicesPatch.ba2", "Starfield - Voices01.ba2", "Starfield - Voices02.ba2" }) {
            auto it = cache.find(name);
            if (it == cache.end()) {
                it = cache.emplace(name, ba2::Archive{}).first;
                if (!it->second.Open(dataDir / name)) {
                    REX::WARN("{}: could not index '{}' (missing, or not a BTDX v2 GNRL archive).", kPluginName, name);
                }
            }
            if (auto bytes = it->second.Read(wemPath)) {
                return bytes;
            }
        }
        return std::nullopt;
    }

    // Wwise reads an in-memory external source while it plays, so each post owns its buffer
    // until the end-of-event callback frees it.
    constexpr std::uint32_t kAkEndOfEvent = 0x0001;

    struct AkCallbackHead
    {
        void* cookie;  // first member of AK's AkCallbackInfo
    };

    void OnWwiseEvent(std::uint32_t a_type, AkCallbackHead* a_info)
    {
        if (a_type == kAkEndOfEvent && a_info) {
            delete static_cast<std::vector<std::uint8_t>*>(a_info->cookie);
        }
    }

    void PostWwiseExternal(std::vector<std::uint8_t> wemBytes, const std::string& wemNameForLog)
    {
        Settings s;
        {
            std::scoped_lock lock(g_state.mtx);
            s = g_state.settings;
        }

        std::uint32_t eventId = s.wwiseEventIdHex;
        if (eventId == 0 && !s.wwiseEventName.empty()) {
            eventId = RE::BGSAudio::AkSoundEngine::GetIDFromString(s.wwiseEventName.c_str());
        }
        if (eventId == 0) {
            REX::WARN("{}: no Wwise event resolved (name='{}' hex=0x{:X}); cannot post external source. "
                      "Set WwiseEventName or WwiseEventIDHex in Data/SFSE/Plugins/SaySomethingStarfield.ini.",
                kPluginName, s.wwiseEventName, s.wwiseEventIdHex);
            return;
        }

        auto buffer = std::make_unique<std::vector<std::uint8_t>>(std::move(wemBytes));
        const auto size = buffer->size();

        RE::BGSAudio::AkExternalSourceInfo ext{};
        ext.iExternalSrcCookie = RE::BGSAudio::kExternalSourceCookie; // "External_Source" cookie
        ext.idCodec = static_cast<std::uint32_t>(RE::BGSAudio::AkCodecID::kVorbis);
        ext.szFile = nullptr;
        ext.pInMemory = buffer->data();
        ext.uiMemorySize = static_cast<std::uint32_t>(size);
        ext.idFile = 0;

        // Post on the player game object (engine special case = 2).
        const auto playingId = RE::BGSAudio::AkSoundEngine::PostEvent(
            eventId,
            RE::BGSAudio::AkSoundEngine::kPlayerGameObject,
            kAkEndOfEvent,
            reinterpret_cast<void*>(&OnWwiseEvent),
            buffer.get(),
            1,
            &ext,
            0);

        // A successful post hands the buffer to the callback; a rejected one is freed here.
        if (playingId != 0) {
            (void)buffer.release();
        }

        if (playingId == 0) {
            REX::WARN("{}: PostEvent returned 0 (eventId=0x{:X}, wem='{}', bytes={}). "
                      "The event may not exist or may not have an external-source slot.",
                kPluginName, eventId, wemNameForLog, size);
        } else {
            REX::INFO("{}: playing '{}' (eventId=0x{:X}, playingId={}, bytes={})",
                kPluginName, wemNameForLog, eventId, playingId, size);
        }
    }

    // One background thread does the disk I/O, decompression and posting.
    // Heap-allocated and never destroyed, so nothing is torn down under the thread at game exit.
    struct Worker
    {
        std::mutex mtx;
        std::condition_variable cv;
        std::optional<VoiceRow> pending;

        void Submit(VoiceRow a_row)
        {
            {
                std::scoped_lock lock(mtx);
                pending = std::move(a_row);
            }
            cv.notify_one();
        }

        void Run()
        {
            for (;;) {
                std::unique_lock lock(mtx);
                cv.wait(lock, [this] { return pending.has_value(); });
                const VoiceRow row = std::move(*pending);
                pending.reset();
                lock.unlock();
                try {
                    auto bytes = LoadWemBytes(row.wemPath);
                    if (!bytes || bytes->empty()) {
                        REX::WARN("{}: could not load WEM bytes for '{}'.", kPluginName, row.wemPath);
                        continue;
                    }
                    PostWwiseExternal(std::move(*bytes), row.wemPath);
                } catch (const std::exception& e) {
                    REX::WARN("{}: playback of '{}' failed: {}", kPluginName, row.wemPath, e.what());
                }
            }
        }
    };

    Worker& GetWorker()
    {
        static Worker* worker = [] {
            auto* w = new Worker();
            std::thread([w] { w->Run(); }).detach();
            return w;
        }();
        return *worker;
    }

    void TrySpeak(std::string_view menuName)
    {
        Settings s;
        RE::TESGlobal* gMode = nullptr;
        RE::TESGlobal* gChance = nullptr;
        RE::TESGlobal* gCooldown = nullptr;
        {
            std::scoped_lock lock(g_state.mtx);
            s = g_state.settings;
            gMode = g_state.globVoiceMode;
            gChance = g_state.globSpeakChance;
            gCooldown = g_state.globCooldown;
        }

        if (!s.enabled) return;

        // Globals override INI when present (Papyrus quest syncs Gameplay Options -> globals).
        const int mode = gMode ? ReadGlobalInt(gMode, s.voiceMode) : s.voiceMode;
        const int chance = std::clamp(gChance ? ReadGlobalInt(gChance, s.speakChance) : s.speakChance, 0, 100);
        const int cooldown = std::clamp(gCooldown ? ReadGlobalInt(gCooldown, s.cooldownSeconds) : s.cooldownSeconds, 0, 3600);

        if (!ShouldTriggerForMenu(menuName, mode)) return;

        {
            std::scoped_lock lock(g_state.mtx);
            if (cooldown > 0 && g_state.hasPlayed) {
                const auto now = std::chrono::steady_clock::now();
                const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - g_state.lastPlay).count();
                if (elapsed < cooldown) {
                    if (s.logVerbose) REX::INFO("{}: cooldown active ({}s < {}s), skipping.", kPluginName, elapsed, cooldown);
                    return;
                }
            }
        }

        // Chance roll.
        {
            std::scoped_lock lock(g_state.mtx);
            std::uniform_int_distribution<int> d(1, 100);
            const int roll = d(g_state.rng);
            if (roll > chance) {
                if (s.logVerbose) REX::INFO("{}: chance roll {} > {} ({}), skipping.", kPluginName, roll, chance, menuName);
                return;
            }
        }

        auto voiceType = ResolveVoiceTypeForMode(mode);
        if (voiceType.empty()) return;

        // Optional player-sex convenience: if RandomSupported and we want a sensible default, keep random.
        // If a player-voice mode is selected, it is used as-is. (The menu trigger is the same either way.)
        (void)IsPlayerFemale();

        auto row = PickLine(voiceType);
        if (!row) {
            REX::WARN("{}: no voice lines found for voice type '{}'.", kPluginName, voiceType);
            return;
        }

        REX::INFO("{}: trigger menu='{}' mode={} voiceType='{}' line='{}' wem='{}'",
            kPluginName, menuName, mode, voiceType, row->dialogue, row->wemPath);

        GetWorker().Submit(std::move(*row));

        {
            std::scoped_lock lock(g_state.mtx);
            g_state.lastPlay = std::chrono::steady_clock::now();
            g_state.hasPlayed = true;
        }
    }

    class MenuOpenCloseHandler : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
    {
    public:
        static MenuOpenCloseHandler* GetSingleton()
        {
            static MenuOpenCloseHandler singleton;
            return &singleton;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
        {
            // We trigger on menu open (not close) for BarterMenu/DialogueMenu/DataMenu.
            if (a_event.opening) {
                // Cache globals lazily on the game thread (safe here: event sink runs on game thread).
                bool needsCache = false;
                {
                    std::scoped_lock lock(g_state.mtx);
                    needsCache = !g_state.globalsCached;
                }
                if (needsCache) {
                    CacheGlobals();
                }

                const auto menu = std::string_view(a_event.menuName.c_str());
                TrySpeak(menu);
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void OnMessage(SFSE::MessagingInterface::Message* a_msg)
    {
        if (!a_msg) return;

        switch (a_msg->type) {
        case SFSE::MessagingInterface::kPostLoad:
            REX::INFO("{} v{}: PostLoad.", kPluginName, kPluginVersion);
            break;
        case SFSE::MessagingInterface::kPostDataLoad:
            REX::INFO("{}: PostDataLoad - loading voice index and caching globals.", kPluginName);
            LoadVoiceIndex();
            CacheGlobals();

            if (auto* ui = RE::UI::GetSingleton()) {
                // UI inherits multiple BSTEventSource bases; qualify to avoid ambiguity.
                ui->RE::BSTEventSource<RE::MenuOpenCloseEvent>::RegisterSink(MenuOpenCloseHandler::GetSingleton());
                REX::INFO("{}: registered MenuOpenCloseEvent sink (BarterMenu/DialogueMenu/DataMenu).", kPluginName);
            } else {
                REX::WARN("{}: UI singleton not available; cannot register menu sink.", kPluginName);
            }
            break;
        default:
            break;
        }
    }
}

extern "C" __declspec(dllexport) constinit auto SFSEPlugin_Version = []() noexcept {
    SFSE::PluginVersionData v{};
    v.PluginVersion({ 1, 0, 0, 0 });
    v.PluginName("SaySomethingStarfield");
    v.AuthorName("Sonic1SVK");
    v.UsesAddressLibrary(false);
    v.UsesStructsPost629(true);
    v.CompatibleVersions({ SFSE::RUNTIME_LATEST });
    return v;
}();

SFSE_PLUGIN_VERSION(
    []() noexcept {
        SFSE::PluginVersionData v{};
        v.PluginVersion({ 1, 0, 0, 0 });
        v.PluginName("SaySomethingStarfield");
        v.AuthorName("Sonic1SVK");
        v.UsesAddressLibrary(false);
        v.UsesStructsPost629(true);
        v.CompatibleVersions({ REL::Version{ 1, 16, 244, 0 } });
        return v;
    }()
);

namespace {
    struct RawSFSEPluginVersionData {
        std::uint32_t dataVersion{ 1 };
        std::uint32_t pluginVersion{ (1u << 24) | (0u << 16) | (0u << 4) | 0u };
        char          pluginName[256]{ "SaySomethingStarfield" };
        char          author[256]{ "Sonic1SVK" };
        std::uint32_t addressIndependence{ 1u << 0 }; // signatures / AOBs
        std::uint32_t structureCompatibility{ 1u << 0 }; // post-1.14.70 structs
        std::uint32_t compatibleVersions[16]{ 0 };
        std::uint32_t xseMinimum{ 0 };
        std::uint32_t reservedNonBreaking{ 0 };
        std::uint32_t reservedBreaking{ 0 };
        std::uint8_t  reserved[512]{};
    };
    static_assert(sizeof(RawSFSEPluginVersionData) == 1064);
}

extern "C" __declspec(dllexport) constinit RawSFSEPluginVersionData SFSEPlugin_Version{};

SFSE_PLUGIN_LOAD(const SFSE::LoadInterface* a_sfse)
{
    SFSE::Init(a_sfse);
    REX::INFO("{} v{} loading...", kPluginName, kPluginVersion);

    LoadSettings();

    if (const auto* messaging = SFSE::GetMessagingInterface()) {
        messaging->RegisterListener(OnMessage);
    } else {
        REX::WARN("{}: messaging interface unavailable.", kPluginName);
    }

    REX::INFO("{}: initialized (waiting for DataLoaded).", kPluginName);
    return true;
}




