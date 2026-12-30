#include "SFSE/SFSE.h"
#include "RE/Starfield.h"

#include "ba2.h"

#include <algorithm>
#include <array>
#include <intrin.h>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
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
    constexpr std::string_view kPluginVersion = "1.5.9";
    constexpr std::string_view kEspName = "SaySomethingStarfield.esm";

    // EditorIDs from SaySomethingStarfield.esm
    constexpr std::string_view kGlobVoiceMode = "SSF_Glob_VoiceMode";
    constexpr std::string_view kGlobSpeakChance = "SSF_Glob_SpeakChance";
    constexpr std::string_view kGlobCooldown = "SSF_Glob_Cooldown";
    constexpr std::string_view kGlobCombatCounter = "SSF_CombatTriggerCounter";
    constexpr std::string_view kGlobVehicleCounter = "SSF_VehicleTriggerCounter";
    constexpr std::string_view kGlobLootCounter = "SSF_Glob_LootTriggerCounter";
    constexpr std::string_view kGlobLastLootFormID = "SSF_Glob_LastLootFormID";
    constexpr std::string_view kGlobThrowCounter = "SSF_ThrowTriggerCounter";
    constexpr std::string_view kGlobLastThrowFormID = "SSF_Glob_LastThrowFormID";
    constexpr std::string_view kGlobLastThrowReason = "SSF_Glob_LastThrowReason";
    constexpr std::string_view kGlobPowerCounter = "SSF_PowerTriggerCounter";
    constexpr std::string_view kGlobLastPowerFormID = "SSF_Glob_LastPowerFormID";
    constexpr std::string_view kGlobLipSyncRequest = "SSF_Glob_LipSyncRequest";
    constexpr std::string_view kGlobVolumeGlobal = "SSF_VolumeGlobal";
    constexpr std::string_view kGlobEnabled = "SSF_Glob_Enabled";
    constexpr std::string_view kGlobClearLog = "SSF_Glob_ClearLog";
    constexpr std::string_view kGlobTestVoice = "SSF_Glob_TestVoice";

    enum class VoiceMode : int
    {
        Off = 0,
        FemaleEvenToned = 1,
        MaleEvenToned = 2,
        PlayerVoiceFemale = 3,
        PlayerVoiceMale = 4,
        RandomSupported = 5,
        Auto = 6,  // match the player's gender
    };

    // Menu is the v1.0 trigger. The others come from polling the player on the game thread,
    // because CommonLibSF has no address for the combat, hit or furniture event sources.
    enum Trigger : std::size_t { kMenu, kCombat, kHit, kVehicle, kOxygen, kHazard, kLoot, kThrow, kPower, kTriggerCount };

    struct TriggerInfo
    {
        const char* name;  // also the INI key and EditorID stem
        bool        enabled;
        int         cooldown;
    };

    // Hazard is off by default: cold and heat can't be told apart yet, and its value is uncalibrated.
    constexpr std::array<TriggerInfo, kTriggerCount> kTriggers{ {
        { "Menu", true, 5 },
        { "Combat", true, 30 },
        { "Hit", true, 20 },
        { "Vehicle", true, 30 },
        { "Oxygen", true, 45 },
        { "Hazard", false, 60 },
        { "Loot", true, 25 },
        { "Throw", true, 10 },
        { "Power", true, 20 },
    } };

    struct VoiceRow
    {
        std::string plugin;
        std::string category;
        std::string voiceType;
        std::string wemPath;
        std::string dialogue;
        std::uint32_t eventId{ 0 };   // 0 = use configured event from settings
        std::uint64_t gameObject{ 0 }; // 0 = use kPlayerGameObject default
    };

    struct Settings
    {
        bool enabled{ true };
        int voiceMode{ 6 };      // 0..6
        int speakChance{ 100 };  // 0..100
        int cooldownSeconds{ 5 }; // 0..60
        std::string wwiseEventName{ "Dialogue_6_Combat" };
        std::uint32_t wwiseEventIdHex{ 0 }; // optional override
        int volumePercent{ 120 };
        std::array<bool, kTriggerCount> triggerEnabled{};
        std::array<int, kTriggerCount>  triggerCooldown{};
        bool logVerbose{ false };
        bool lipSyncVendors{ true };
    };

    struct State
    {
        std::mutex mtx;
        Settings settings;
        std::vector<VoiceRow> rows;
        std::unordered_map<std::string, std::vector<std::size_t>> byVoiceType;
        std::array<std::chrono::steady_clock::time_point, kTriggerCount> lastPlay{};
        std::array<RE::TESGlobal*, kTriggerCount> globEnabled{};
        std::array<RE::TESGlobal*, kTriggerCount> globTriggerCooldown{};
        std::mt19937 rng{ std::random_device{}() };
        std::atomic<bool> globalsCached{ false };
        RE::TESGlobal* globVoiceMode{ nullptr };
        RE::TESGlobal* globSpeakChance{ nullptr };
        RE::TESGlobal* globCooldown{ nullptr };
        RE::TESGlobal* globCombatCounter{ nullptr };
        RE::TESGlobal* globVehicleCounter{ nullptr };
        RE::TESGlobal* globLootCounter{ nullptr };
        RE::TESGlobal* globLastLootFormID{ nullptr };
        RE::TESGlobal* globThrowCounter{ nullptr };
        RE::TESGlobal* globLastThrowFormID{ nullptr };
        RE::TESGlobal* globLastThrowReason{ nullptr };
        RE::TESGlobal* globPowerCounter{ nullptr };
        RE::TESGlobal* globLastPowerFormID{ nullptr };
        RE::TESGlobal* globLipSyncRequest{ nullptr };
        RE::TESGlobal* globVolumeGlobal{ nullptr };
        RE::TESGlobal* globMasterEnabled{ nullptr };  // master SSF_Enabled
        RE::TESGlobal* globClearLog{ nullptr };
        RE::TESGlobal* globTestVoice{ nullptr };
        int lastCombatCounter = -1;
        int lastVehicleCounter = -1;
        int lastLootCounter = -1;
        int lastThrowCounter = -1;
        int lastPowerCounter = -1;
        std::string menuFilter;
        bool pendingMenuDelay{ false };
        std::string pendingMenuName;
        std::chrono::steady_clock::time_point pendingMenuFire{};
        bool pendingVehicleDelay{ false };
        std::chrono::steady_clock::time_point pendingVehicleFire{};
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
        g_state.settings.voiceMode = std::clamp(ParseInt(kv, "VoiceMode", 6), 0, 6);
        g_state.settings.speakChance = std::clamp(ParseInt(kv, "SpeakChance", 100), 0, 100);
        g_state.settings.cooldownSeconds = std::clamp(ParseInt(kv, "CooldownSeconds", 5), 0, 3600);
        g_state.settings.wwiseEventName = ParseString(kv, "WwiseEventName", "Dialogue_6_Combat");
        g_state.settings.wwiseEventIdHex = ParseHexU32(kv, "WwiseEventIDHex", 0);
        g_state.settings.volumePercent = std::clamp(ParseInt(kv, "VolumePercent", 120), 10, 200);
        g_state.settings.logVerbose = ParseBool(kv, "LogVerbose", false);
        g_state.settings.lipSyncVendors = ParseBool(kv, "LipSyncVendors", true);
        for (std::size_t i = kCombat; i < kTriggerCount; ++i) {
            const std::string name = kTriggers[i].name;
            g_state.settings.triggerEnabled[i] = ParseBool(kv, (name + "Enabled").c_str(), kTriggers[i].enabled);
            g_state.settings.triggerCooldown[i] = std::clamp(ParseInt(kv, (name + "Cooldown").c_str(), kTriggers[i].cooldown), 0, 3600);
        }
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
        auto* cc = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobCombatCounter);
        auto* vtc = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobVehicleCounter);
        auto* lc = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobLootCounter);
        auto* llf = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobLastLootFormID);
        auto* thc = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobThrowCounter);
        auto* thf = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobLastThrowFormID);
        auto* thr = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobLastThrowReason);
        auto* pwc = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobPowerCounter);
        auto* pwf = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobLastPowerFormID);
        auto* lsr = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobLipSyncRequest);
        auto* vg = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobVolumeGlobal);
        auto* ge = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobEnabled);
        auto* cl = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobClearLog);
        auto* tv = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobTestVoice);
        std::scoped_lock lock(g_state.mtx);
        for (std::size_t i = kCombat; i < kTriggerCount; ++i) {
            if (i == kLoot) {
                g_state.globEnabled[i] = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>("SSF_Glob_EnableLoot");
                g_state.globTriggerCooldown[i] = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>("SSF_Glob_LootCooldown");
                continue;
            }
            const std::string stem = std::string("SSF_Glob_") + kTriggers[i].name;
            g_state.globEnabled[i] = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(stem + "Enabled");
            g_state.globTriggerCooldown[i] = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(stem + "Cooldown");
        }
        g_state.globVoiceMode = vm;
        g_state.globSpeakChance = vc;
        g_state.globCooldown = cd;
        g_state.globCombatCounter = cc;
        g_state.globVehicleCounter = vtc;
        g_state.globLootCounter = lc;
        g_state.globLastLootFormID = llf;
        g_state.globThrowCounter = thc;
        g_state.globLastThrowFormID = thf;
        g_state.globLastThrowReason = thr;
        g_state.globPowerCounter = pwc;
        g_state.globLastPowerFormID = pwf;
        g_state.globLipSyncRequest = lsr;
        g_state.globVolumeGlobal = vg;
        g_state.globMasterEnabled = ge;
        g_state.globClearLog = cl;
        g_state.globTestVoice = tv;
        g_state.globalsCached = (vm || vc || cd || cc || lc || llf || vg || ge);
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

    bool KeywordEditorIdIndicatesRarity(std::string_view editorId)
    {
        const auto lower = ToLower(std::string(editorId));
        return lower.find("rare") != std::string::npos ||
               lower.find("epic") != std::string::npos ||
               lower.find("legendary") != std::string::npos;
    }

    bool FormHasRarityKeyword(RE::TESForm* form)
    {
        if (!form) return false;
        auto* keywordForm = starfield_cast<RE::BGSKeywordForm*>(form);
        if (!keywordForm) return false;
        const auto count = keywordForm->keywords.size();
        for (std::uint32_t i = 0; i < count; ++i) {
            auto* keyword = keywordForm->keywords[i];
            if (!keyword) continue;
            const char* edid = keyword->GetFormEditorID();
            if (!edid || !*edid) continue;
            if (KeywordEditorIdIndicatesRarity(edid)) {
                REX::INFO("{}: form {:08X} has rarity keyword '{}'", kPluginName, form->GetFormID(), edid);
                return true;
            }
        }
        return false;
    }

    bool FormHasKeywordEditorID(RE::TESForm* form, std::initializer_list<std::string_view> editorIds)
    {
        if (!form) return false;
        auto* keywordForm = starfield_cast<RE::BGSKeywordForm*>(form);
        if (!keywordForm) return false;
        const auto count = keywordForm->keywords.size();
        for (std::uint32_t i = 0; i < count; ++i) {
            auto* keyword = keywordForm->keywords[i];
            if (!keyword) continue;
            const char* edid = keyword->GetFormEditorID();
            if (!edid || !*edid) continue;
            const std::string keywordId = ToLower(edid);
            for (const auto wanted : editorIds) {
                if (keywordId == ToLower(std::string(wanted))) return true;
            }
        }
        return false;
    }

    bool FormEditorIDContains(RE::TESForm* form, std::string_view needle)
    {
        if (!form) return false;
        const char* edid = form->GetFormEditorID();
        if (!edid || !*edid) return false;
        return ToLower(edid).find(ToLower(std::string(needle))) != std::string::npos;
    }

    // Grenades, mines and other throwables are WEAP records carrying the throwable
    // inventory/weapon-type keywords. The keywords come from the base game (and are
    // used by vanilla/Starvival Papyrus filters), so no FormID or editor-specific
    // lookup is needed.
    bool LooksLikeThrowable(RE::TESForm* form)
    {
        if (!form || form->GetFormType() != RE::FormType::kWEAP) return false;
        if (FormHasKeywordEditorID(form, { "InventoryCategoryWeaponThrowable", "WeaponTypeThrown", "WeaponTypeMine", "Throwable" })) {
            return true;
        }
        if (FormEditorIDContains(form, "grenade") || FormEditorIDContains(form, "landmine")) return true;
        const char* edid = form->GetFormEditorID();
        if (edid && *edid) {
            const auto lower = ToLower(edid);
            if (lower.size() >= 4 && lower.compare(lower.size() - 4, 4, "mine") == 0) return true;
        }
        return false;
    }

    // Starborn powers are SPEL records with the Artifact_Power keyword (the vanilla
    // check in CompanionAffinityEventsScript.psc) and an ArtifactPower* EditorID
    // (e.g. ArtifactPowerSupernova_Spell).
    bool LooksLikeStarbornPower(RE::TESForm* form)
    {
        if (!form || form->GetFormType() != RE::FormType::kSPEL) return false;
        if (FormHasKeywordEditorID(form, { "Artifact_Power" })) return true;
        const char* edid = form->GetFormEditorID();
        if (!edid || !*edid) return false;
        return ToLower(edid).starts_with("artifactpower");
    }

    bool IsPlayerFemale()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return false;
        auto* npc = player->GetNPC();
        if (!npc) return false;
        // ActorBase::IsFemale() reads the actor's sex; returns true for female, false for male.
        return npc->IsFemale();
    }

    std::string ResolveVoiceTypeForMode(int mode)
    {
        switch (static_cast<VoiceMode>(mode)) {
        case VoiceMode::FemaleEvenToned: return "GenericFemaleEvenToned";
        case VoiceMode::MaleEvenToned: return "GenericMaleEvenToned";
        case VoiceMode::PlayerVoiceFemale:
            // v1.2.4: PlayerVoiceFemale01/Male01 contained wrong/male lines; use GenericFemaleEvenToned instead.
            return "GenericFemaleEvenToned";
        case VoiceMode::PlayerVoiceMale:
            // v1.2.4: PlayerVoiceMale01 contained wrong lines; use GenericMaleEvenToned instead.
            return "GenericMaleEvenToned";
        case VoiceMode::Auto: return IsPlayerFemale() ? "GenericFemaleEvenToned" : "GenericMaleEvenToned";
        case VoiceMode::RandomSupported: {
            static const std::vector<std::string> all = {
                "GenericFemaleEvenToned", "GenericMaleEvenToned"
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

    bool CategoryMatches(const std::string& category, Trigger trigger)
    {
        const auto c = ToLower(category);
        switch (trigger) {
        case kCombat: return c == "combat";
        case kHit: return c == "hit";
        case kVehicle: return c == "vehicle";
        case kOxygen: return c == "oxygen";
        case kHazard: return c == "cold" || c == "heat";
        case kLoot: return c == "loot";
        case kThrow: return c == "throw" || c == "throwable" || c == "grenade";
        case kPower: return c == "power" || c == "starborn";
        default:  // menus take only the conversational categories
            return c != "combat" && c != "hit" && c != "vehicle" && c != "oxygen" && c != "cold" && c != "heat" &&
                   c != "loot" && c != "throw" && c != "throwable" && c != "grenade" && c != "power" && c != "starborn";
        }
    }

    bool MenuCategoryAllowed(const std::string& menu, const std::string& category)
    {
        const auto c = ToLower(category);
        if (menu == "DataMenu") {
            // Tab inventory: strictly "Just a second" category only.
            return c == "just a second";
        }
        // Barter/Dialogue: farewell categories only.
        return c == "thanks" || c == "thank you" || c == "see you" || c == "take care" || c == "goodbye";
    }

    std::optional<VoiceRow> PickLine(const std::string& voiceType, Trigger trigger)
    {
        std::scoped_lock lock(g_state.mtx);
        const auto it = g_state.byVoiceType.find(ToLower(voiceType));
        if (it == g_state.byVoiceType.end()) return std::nullopt;
        std::vector<std::size_t> matches;
        for (const auto idx : it->second) {
            if (CategoryMatches(g_state.rows[idx].category, trigger)) matches.push_back(idx);
        }
        if (trigger == kMenu) {
            // Menu triggers pull only from the categories allowed for the menu.
            matches.erase(std::remove_if(matches.begin(), matches.end(),
                [&](std::size_t i) { return !MenuCategoryAllowed(g_state.menuFilter, g_state.rows[i].category); }),
                matches.end());
        }
        if (matches.empty()) return std::nullopt;
        std::uniform_int_distribution<std::size_t> dist(0, matches.size() - 1);
        return g_state.rows[matches[dist(g_state.rng)]];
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
    static std::vector<std::string> WemPathCandidates(const std::string& wemPath)
    {
        std::vector<std::string> out;
        auto add = [&](std::string s) {
            if (s.empty()) return;
            s = ba2::Normalize(s);
            if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(std::move(s));
        };

        add(wemPath);

        // Basename only.
        const auto norm = ba2::Normalize(wemPath);
        const auto slash = norm.find_last_of('/');
        const std::string base = (slash == std::string::npos) ? norm : norm.substr(slash + 1);
        add(base);

        // Starfield - WwiseSounds*.ba2 stores streamed WEMs by numeric Wwise Id.
        // CSV may carry SoundBanksInfo shortnames like
        //   sfx/voc/player/female/voc_player_f_onhit_09_10c4c929.wem
        // where the trailing token can be a hex/numeric id. Try <token>.wem.
        const auto dot = base.find_last_of('.');
        const std::string stem = (dot == std::string::npos) ? base : base.substr(0, dot);
        const auto us = stem.find_last_of('_');
        if (us != std::string::npos && us + 1 < stem.size()) {
            const std::string tail = stem.substr(us + 1);
            bool hex = !tail.empty();
            for (char c : tail) {
                const bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                if (!isHex) { hex = false; break; }
            }
            if (hex) {
                add(tail + ".wem");
                try {
                    const auto val = std::stoul(tail, nullptr, 16);
                    add(std::to_string(val) + ".wem");
                } catch (...) {}
            }
        }

        bool numeric = !stem.empty();
        for (char c : stem) { if (c < '0' || c > '9') { numeric = false; break; } }
        if (numeric) add(stem + ".wem");

        return out;
    }

    std::optional<std::vector<std::uint8_t>> LoadWemBytes(const std::string& wemPath)
    {
        const auto dataDir = g_state.dataDir;  // written once, before the worker starts
        const auto candidates = WemPathCandidates(wemPath);

        // 1) Loose file in Data/ (useful for dev/testing).
        for (const auto& cand : candidates) {
            const auto loose = dataDir / std::filesystem::path(cand);
            if (std::filesystem::exists(loose)) {
                return ReadFileBytes(loose);
            }
        }

        // 2) Voice and WwiseSounds BA2 archives of the base game and Shattered Space.
        // Patch archives override the others. WwiseSounds archives contain SFX/VOC player
        // vocalization WEMs (Oxygen, Hit, etc.) referenced by numeric {soundId}.wem names.
        static std::unordered_map<std::string, ba2::Archive> cache;
        static const std::vector<std::string> archives = [&] {
            std::vector<std::string> found;
            std::error_code ec;
            for (std::filesystem::directory_iterator it(dataDir, ec), end; !ec && it != end; it.increment(ec)) {
                const auto u8 = it->path().filename().u8string();
                const std::string file(u8.begin(), u8.end());
                const auto lower = ToLower(file);
                if (lower.ends_with(".ba2") &&
                    (lower.starts_with("starfield - ") || lower.starts_with("shatteredspace - ")) &&
                    (lower.find("voices") != std::string::npos ||
                     lower.find("wwisesound") != std::string::npos)) {
                    found.push_back(file);
                }
            }
            std::stable_sort(found.begin(), found.end(), [](const std::string& l, const std::string& r) {
                const bool lp = ToLower(l).find("patch") != std::string::npos;
                const bool rp = ToLower(r).find("patch") != std::string::npos;
                return lp != rp ? lp : l < r;
            });
            return found;
        }();
        for (const auto& name : archives) {
            auto it = cache.find(name);
            if (it == cache.end()) {
                it = cache.emplace(name, ba2::Archive{}).first;
                if (!it->second.Open(dataDir / name)) {
                    REX::WARN("{}: could not index '{}' (missing, or not a BTDX v2 GNRL archive).", kPluginName, name);
                }
            }
            for (const auto& cand : candidates) {
                if (auto bytes = it->second.Read(cand)) {
                    return bytes;
                }
            }
            // Final fallback: suffix match (handles numeric-id storage layouts).
            for (const auto& cand : candidates) {
                if (auto bytes = it->second.ReadBySuffix(cand)) {
                    return bytes;
                }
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

    // Shipped event with an External_Source slot, in a bank that is already loaded.
    constexpr const char* kFallbackEventName = "Dialogue_6_Combat";  // 0x5DE4F1F3

    // Ship intercom event for Vehicle (pilot seat / ground vehicle) playback.
    // att=None (non-attenuated, 2D) in Starfield_VOC bank; plays clearly in cockpit.
    constexpr std::uint32_t kShipIntercomEventId = 751680765;  // Dialogue_7_ShipIntercom_Local_With_Player_NoOcc

    // Codec from the .wem's RIFF 'fmt ' tag: 0xFFFE = Wwise PCM, otherwise Wwise Vorbis.
    RE::BGSAudio::AkCodecID DeriveWemCodec(const std::vector<std::uint8_t>& wem)
    {
        for (std::size_t i = 12; i + 10 <= wem.size();) {
            std::uint32_t chunkSize = 0;
            std::memcpy(&chunkSize, wem.data() + i + 4, sizeof(chunkSize));
            if (std::memcmp(wem.data() + i, "fmt ", 4) == 0) {
                std::uint16_t tag = 0;
                std::memcpy(&tag, wem.data() + i + 8, sizeof(tag));
                return tag == 0xFFFE ? RE::BGSAudio::AkCodecID::kPCM : RE::BGSAudio::AkCodecID::kVorbis;
            }
            i += 8 + static_cast<std::size_t>(chunkSize) + (chunkSize & 1);
        }
        return RE::BGSAudio::AkCodecID::kVorbis;
    }

    // --- Runtime volume (percent) via Wwise internal bus-volume message ---
    // PDO-style (Address Library / REL IDs). We send AK_MSG_BUS_VOLUME to the
    // engine queue for our target game object. Percent -> linear multiplier.
    constexpr REL::ID kAkQueueID{ 874897 };
    constexpr REL::ID kAkReserveID{ 150737 };
    constexpr std::uint32_t kAkMsgBusVolume = 0x14;
    constexpr std::uint32_t kAkMsgBusVolumeSize = 0x18;
    constexpr std::size_t kAkQueueWriters = 0xA4;

    using AkReserve_t = std::uint8_t* (*)(void*, std::uint32_t, std::uint32_t);
    static AkReserve_t g_akReserve = nullptr;
    static void** g_akQueue = nullptr;
    static bool g_voiceVolumeReady = false;

    void PrepareVoiceVolume()
    {
        try {
            g_akQueue = reinterpret_cast<void**>(REL::Relocation<std::uintptr_t>{ kAkQueueID }.address());
            g_akReserve = reinterpret_cast<AkReserve_t>(REL::Relocation<std::uintptr_t>{ kAkReserveID }.address());
            g_voiceVolumeReady = (g_akQueue != nullptr && g_akReserve != nullptr);
            REX::INFO("{}: volume bus ready={}", kPluginName, g_voiceVolumeReady);
        } catch (...) {
            g_voiceVolumeReady = false;
            REX::WARN("{}: volume bus init failed; volume slider will not affect runtime playback.", kPluginName);
        }
    }

    bool SendBusVolume(std::uint64_t a_object, float a_gain)
    {
        if (!g_voiceVolumeReady || !g_akQueue || !g_akReserve) return false;
        auto* queue = static_cast<std::uint8_t*>(*g_akQueue);
        if (!queue) return false;
        auto* message = g_akReserve(queue, kAkMsgBusVolume, kAkMsgBusVolumeSize);
        if (!message) return false;
        const std::uint64_t everyListener = ~0ull;
        std::memcpy(message + 0x4, &a_object, sizeof(a_object));
        std::memcpy(message + 0xC, &everyListener, sizeof(everyListener));
        std::memcpy(message + 0x14, &a_gain, sizeof(a_gain));
        _InterlockedDecrement(reinterpret_cast<long volatile*>(queue + kAkQueueWriters));
        return true;
    }

    void ApplyVolumeScale(std::uint64_t gameObject = RE::BGSAudio::AkSoundEngine::kPlayerGameObject)
    {
        int volumePercent = g_state.settings.volumePercent;
        {
            std::scoped_lock lock(g_state.mtx);
            if (g_state.globVolumeGlobal) volumePercent = ReadGlobalInt(g_state.globVolumeGlobal, g_state.settings.volumePercent);
        }
        volumePercent = std::clamp(volumePercent, 0, 200);
        const float multiplier = static_cast<float>(volumePercent) / 100.0f;
        const bool sent = SendBusVolume(gameObject, multiplier);
        REX::INFO("{}: volume applied percent={} multiplier={:.2f} gameObject={} sent={}", kPluginName, volumePercent, multiplier, gameObject, sent);
    }

    // Post a Wwise external source on a specific game object.
    // For Vehicle (cockpit/ground) playback, gameObject=0 (AK_INVALID_GAME_OBJECT)
    // yields non-positional 2D audio that is not attenuated by the cockpit camera.
    void PostWwiseExternal(std::vector<std::uint8_t> wemBytes, const std::string& wemNameForLog, std::uint64_t gameObject = RE::BGSAudio::AkSoundEngine::kPlayerGameObject, std::uint32_t overrideEventId = 0)
    {
        Settings s;
        {
            std::scoped_lock lock(g_state.mtx);
            s = g_state.settings;
        }

        // A "WEvent_X" editor ID is the game's form; the Wwise event inside the bank is named "X".
        std::string eventName = s.wwiseEventName;
        if (eventName.starts_with("WEvent_")) {
            eventName.erase(0, 7);
        }

        std::uint32_t eventId = overrideEventId;
        if (eventId == 0) {
            eventId = s.wwiseEventIdHex;
        }
        if (eventId == 0 && !eventName.empty()) {
            eventId = RE::BGSAudio::AkSoundEngine::GetIDFromString(eventName.c_str());
        }
        const std::uint32_t fallbackId = RE::BGSAudio::AkSoundEngine::GetIDFromString(kFallbackEventName);

        auto buffer = std::make_unique<std::vector<std::uint8_t>>(std::move(wemBytes));
        const auto size = buffer->size();
        const auto codec = static_cast<std::uint32_t>(DeriveWemCodec(*buffer));

        RE::BGSAudio::AkExternalSourceInfo ext{};
        ext.iExternalSrcCookie = RE::BGSAudio::kExternalSourceCookie;  // hash of "External_Source"
        ext.idCodec = codec;
        ext.szFile = nullptr;
        ext.pInMemory = buffer->data();
        ext.uiMemorySize = static_cast<std::uint32_t>(size);
        ext.idFile = 0;

        // Resolve effective game object: 0 means kPlayerGameObject unless an
        // override eventId is set (Vehicle uses 0 = AK_INVALID_GAME_OBJECT for 2D).
        auto effectiveGameObject = gameObject;
        if (effectiveGameObject == 0 && overrideEventId == 0) {
            effectiveGameObject = RE::BGSAudio::AkSoundEngine::kPlayerGameObject;
        }

        // Apply the volume setting (SSF_VolumeGlobal -> multiplier) before posting.
        ApplyVolumeScale(effectiveGameObject);

        // Try the configured event first, then the fallback.
        for (const auto id : { eventId, fallbackId }) {
            if (id == 0) {
                continue;
            }
            const auto playingId = RE::BGSAudio::AkSoundEngine::PostEvent(
                id,
                effectiveGameObject,
                kAkEndOfEvent,
                reinterpret_cast<void*>(&OnWwiseEvent),
                buffer.get(),
                1,
                &ext,
                0);

            if (playingId != 0) {
                (void)buffer.release();  // freed by OnWwiseEvent
                REX::INFO("{}: playing '{}' (eventId=0x{:X}, playingId={}, codec={}, bytes={})",
                    kPluginName, wemNameForLog, id, playingId, codec, size);
                return;
            }
            REX::WARN("{}: PostEvent returned 0 (eventId=0x{:X}, wem='{}', codec={}, bytes={}).",
                kPluginName, id, wemNameForLog, codec, size);
            if (id == fallbackId) {
                break;
            }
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
                    PostWwiseExternal(std::move(*bytes), row.wemPath, row.gameObject, row.eventId);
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

    // Game thread only.
    void TrySpeak(Trigger trigger, std::string_view source,
                  std::uint32_t overrideEventId = 0, std::uint64_t overrideGameObject = 0)
    {
        Settings s;
        int mode = 0;
        int chance = 0;
        int cooldown = 0;
        bool enabled = false;
        bool masterEnabled = true;
        {
            std::scoped_lock lock(g_state.mtx);
            s = g_state.settings;
            // Globals override the INI (the quest script copies Gameplay Options into them).
            masterEnabled = ReadGlobalInt(g_state.globMasterEnabled, 1) != 0;
            mode = ReadGlobalInt(g_state.globVoiceMode, s.voiceMode);
            chance = std::clamp(ReadGlobalInt(g_state.globSpeakChance, s.speakChance), 0, 100);
            if (trigger == kMenu) {
                enabled = true;
                cooldown = ReadGlobalInt(g_state.globCooldown, s.cooldownSeconds);
            } else {
                enabled = ReadGlobalInt(g_state.globEnabled[trigger], s.triggerEnabled[trigger] ? 1 : 0) != 0;
                cooldown = ReadGlobalInt(g_state.globTriggerCooldown[trigger], s.triggerCooldown[trigger]);
            }
        }
        if (!s.enabled || !masterEnabled || !enabled || mode <= 0) {
            REX::WARN("{}: TrySpeak blocked trigger={} (enabled={}, masterEnabled={}, mode={})",
                kPluginName, kTriggers[trigger].name, s.enabled, masterEnabled, mode);
            return;
        }

        const auto voiceType = ResolveVoiceTypeForMode(mode);
        if (voiceType.empty()) return;

        {
            std::scoped_lock lock(g_state.mtx);
            const auto now = std::chrono::steady_clock::now();
            const auto last = g_state.lastPlay[trigger];
            if (last.time_since_epoch().count() != 0 && now - last < std::chrono::seconds(cooldown)) return;
            // Event lines also keep a short gap from whatever played last.
            const auto latest = *std::max_element(g_state.lastPlay.begin(), g_state.lastPlay.end());
            if (trigger != kMenu && latest.time_since_epoch().count() != 0 && now - latest < std::chrono::seconds(3)) return;
            std::uniform_int_distribution<int> d(1, 100);
            if (d(g_state.rng) > chance) return;
        }

        REX::INFO("{}: TrySpeak trigger={} source={} masterEnabled={} mode={} chance={} enabled={} cooldown={} voiceType='{}'",
            kPluginName, kTriggers[trigger].name, source,
            masterEnabled, mode, chance, enabled, cooldown, voiceType);

        auto row = PickLine(voiceType, trigger);
        if (!row && (trigger == kHit || trigger == kThrow || trigger == kPower)) {
            // No dedicated lines in voice_index.csv yet: reuse the warning/combat pool.
            row = PickLine(voiceType, kCombat);
        }
        if (!row) {
            std::scoped_lock lock(g_state.mtx);
            g_state.lastPlay[trigger] = std::chrono::steady_clock::now();
            return;
        }

        // Apply per-trigger Wwise overrides (e.g. Vehicle -> ship intercom on game object 0).
        if (overrideEventId != 0) row->eventId = overrideEventId;
        if (overrideGameObject != 0) row->gameObject = overrideGameObject;

        REX::INFO("{}: trigger {} ({}) voiceType='{}' line='{}' wem='{}' eventId={} gameObject={}",
            kPluginName, kTriggers[trigger].name, source, voiceType, row->dialogue, row->wemPath,
            row->eventId, row->gameObject);
        {
            std::scoped_lock lock(g_state.mtx);
            g_state.lastPlay[trigger] = std::chrono::steady_clock::now();
            if (g_state.settings.lipSyncVendors && trigger == kMenu && (source == "BarterMenu" || source == "DialogueMenu") && g_state.globLipSyncRequest) {
                g_state.globLipSyncRequest->value = g_state.globLipSyncRequest->value + 1.0f;
            }
        }
        GetWorker().Submit(std::move(*row));
    }

    struct PlayerSample
    {
        bool  combat{ false };
        bool  piloting{ false };
        float health{ 0 };
        float healthFraction{ 1 };
        float oxygenFraction{ 1 };
        float envDamage{ 0 };
    };

    std::atomic<bool> g_resetMonitor{ true };

    // Runs on the game thread through SFSE's permanent task.
    static bool LooksLikeGroundVehicle(const RE::TESObjectREFR* ref)
    {
        if (!ref) return false;
        auto check = [](std::string_view sv) {
            std::string s(sv);
            for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s.find("rev8") != std::string::npos ||
                   s.find("rev-8") != std::string::npos ||
                   s.find("buggy") != std::string::npos ||
                   s.find("deimog") != std::string::npos ||
                   s.find("moonjumper") != std::string::npos ||
                   s.find("rover") != std::string::npos ||
                   s.find("vehicle") != std::string::npos;
        };
        if (const char* edid = ref->GetFormEditorID(); edid && check(edid)) return true;
        const auto base = ref->GetBaseObject();
        if (const auto* baseObj = base.get()) {
            if (const char* edid = baseObj->GetFormEditorID(); edid && check(edid)) return true;
        }
        return false;
    }

    static void ScheduleVehicleTrigger(const char* reason)
    {
        static std::chrono::steady_clock::time_point lastSchedule{};
        const auto now = std::chrono::steady_clock::now();
        std::scoped_lock lock(g_state.mtx);
        if (lastSchedule.time_since_epoch().count() != 0 && now - lastSchedule < std::chrono::seconds(5)) {
            REX::INFO("{}: Vehicle trigger suppressed (duplicate within 5s, reason={})", kPluginName, reason);
            return;
        }
        lastSchedule = now;
        g_state.pendingVehicleDelay = true;
        g_state.pendingVehicleFire = now + std::chrono::milliseconds(3200);
        REX::INFO("{}: Vehicle trigger scheduled ({})", kPluginName, reason);
    }

    void MonitorPlayer()
    {
        static std::chrono::steady_clock::time_point next{};
        static PlayerSample previous{};
        static bool hazardWasChanging = false;

        const auto now = std::chrono::steady_clock::now();
        if (now < next) return;
        next = now + std::chrono::milliseconds(500);

        // Fire pending delayed triggers (menu close -> 1000 ms; vehicle seat -> 1500 ms).
        {
            bool fireMenu = false;
            bool fireVehicle = false;
            std::string menuName;
            {
                std::scoped_lock lock(g_state.mtx);
                if (g_state.pendingMenuDelay && now >= g_state.pendingMenuFire) {
                    g_state.pendingMenuDelay = false;
                    fireMenu = true;
                    menuName = g_state.pendingMenuName;
                }
                if (g_state.pendingVehicleDelay && now >= g_state.pendingVehicleFire) {
                    g_state.pendingVehicleDelay = false;
                    fireVehicle = true;
                }
            }
            if (fireMenu) {
                TrySpeak(kMenu, menuName);
            }
            if (fireVehicle) {
                REX::INFO("{}: Firing delayed Vehicle trigger (pilot seat, ship intercom, 2D game object 0)", kPluginName);
                // Vehicle: play ship intercom line on game object 0 (2D, non-attenuated).
                TrySpeak(kVehicle, "pilot seat", kShipIntercomEventId, 0);
            }
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* values = RE::ActorValue::GetSingleton();
        if (!player || !player->parentCell || !values || !values->health || !values->oxygen ||
            !values->carbonDioxide || !values->envDamage) {
            g_resetMonitor = true;
            return;
        }

        PlayerSample current;
        current.combat = player->IsInCombat();
        // Vehicle detection: covers ship cockpit pilot seats AND ground vehicles
        // (REV-8, Moonjumper) which may be spaceship actors or furniture seats.
        auto* ship = player->GetSpaceship(true);
        if (!ship) {
            ship = player->GetSpaceship(false);  // fallback: may include ground vehicles
        }
        bool isPilot = false;
        if (ship) {
            auto* pilot = ship->GetSpaceshipPilot();
            isPilot = pilot && pilot == static_cast<RE::Actor*>(player);
            // Do not log non-pilot ship occupancy here: this runs every monitor tick and floods logs.
        }
        current.piloting = isPilot;
        current.health = player->GetActorValue(*values->health);
        const float maxHealth = player->GetPermanentActorValue(*values->health);
        current.healthFraction = maxHealth > 0 ? current.health / maxHealth : 1.0f;
        const float maxOxygen = player->GetPermanentActorValue(*values->oxygen);
        const float oxygen = player->GetActorValue(*values->oxygen);
        const float carbon = player->GetActorValue(*values->carbonDioxide);
        current.oxygenFraction = maxOxygen > 0 ? (oxygen - carbon) / maxOxygen : 1.0f;
        current.envDamage = player->GetActorValue(*values->envDamage);

        static int sampleCount = 0;
        bool verbose = false;
        {
            std::scoped_lock lock(g_state.mtx);
            verbose = g_state.settings.logVerbose;
        }
        if (verbose && ++sampleCount % 10 == 0) {
            REX::INFO("{}: health={:.0f}/{:.0f} oxygen={:.0f} co2={:.0f} max={:.0f} envDamage={:.1f} combat={} piloting={}",
                kPluginName, current.health, maxHealth, oxygen, carbon, maxOxygen, current.envDamage, current.combat, current.piloting);
        }

        // The first sample after a load only sets the baseline.
        if (g_resetMonitor.exchange(false)) {
            previous = current;
            hazardWasChanging = false;
            {
                std::scoped_lock lock(g_state.mtx);
                // Re-baseline event counters so a loaded save never fires on its stored count.
                g_state.lastThrowCounter = -1;
                g_state.lastPowerCounter = -1;
            }
            return;
        }

        const bool hazardChanging = std::fabs(current.envDamage - previous.envDamage) > 0.5f;
        if (current.health < previous.health - 0.5f && current.health > 0) {
            TrySpeak(kHit, "damage");
        } else if (current.oxygenFraction < 0.25f && previous.oxygenFraction >= 0.25f) {
            TrySpeak(kOxygen, "low oxygen");
        } else if (current.piloting && !previous.piloting) {
            REX::INFO("{}: Vehicle entry detected - piloting=true, scheduling ship intercom line in 3200ms", kPluginName);
            ScheduleVehicleTrigger("ship pilot seat");
        } else if (!current.piloting && previous.piloting) {
            REX::INFO("{}: Vehicle exit detected - piloting=false", kPluginName);
        } else if (hazardChanging && !hazardWasChanging) {
            TrySpeak(kHazard, "environment");
        }
        // Loot reactions: Papyrus increments SSF_Glob_LootTriggerCounter on
        // OnItemAdded (container/corpse loot) and stores the base item FormID
        // in SSF_Glob_LastLootFormID. Only rare/epic/legendary items trigger a line.
        {
            int lootCounter = -1;
            RE::TESFormID lootFormID = 0;
            {
                std::scoped_lock lock(g_state.mtx);
                if (g_state.globLootCounter) lootCounter = ReadGlobalInt(g_state.globLootCounter, -1);
                if (g_state.globLastLootFormID) {
                    const auto rawId = std::lround(g_state.globLastLootFormID->GetValue());
                    if (rawId > 0) lootFormID = static_cast<RE::TESFormID>(rawId);
                }
            }
            if (lootCounter > g_state.lastLootCounter) {
                g_state.lastLootCounter = lootCounter;
                if (lootCounter > 0 && lootFormID != 0) {
                    auto* form = RE::TESForm::LookupByID(lootFormID);
                    if (!form) {
                        REX::INFO("{}: Loot ignored: form {:08X} lookup failed", kPluginName, lootFormID);
                    } else if (!form->IsWeapon() && !form->IsArmor()) {
                        REX::DEBUG("{}: Loot ignored: form {:08X} not weapon/armor", kPluginName, lootFormID);
                    } else if (FormHasRarityKeyword(form)) {
                        TrySpeak(kLoot, "rare loot");
                    } else {
                        REX::DEBUG("{}: Loot ignored: form {:08X} weapon/armor not rare/epic/legendary", kPluginName, lootFormID);
                    }
                }
            }
        }

        // Throw reactions: Papyrus OnItemRemoved increments SSF_ThrowTriggerCounter
        // and stores the removed base item FormID + transfer reason. Only throwable
        // WEAP forms (grenades, mines) trigger; drops of everything else are ignored.
        {
            int throwCounter = -1;
            RE::TESFormID throwFormID = 0;
            int throwReason = -1;
            {
                std::scoped_lock lock(g_state.mtx);
                if (g_state.globThrowCounter) throwCounter = ReadGlobalInt(g_state.globThrowCounter, -1);
                if (g_state.globLastThrowFormID) {
                    const auto rawId = std::lround(g_state.globLastThrowFormID->GetValue());
                    if (rawId > 0) throwFormID = static_cast<RE::TESFormID>(rawId);
                }
                if (g_state.globLastThrowReason) throwReason = ReadGlobalInt(g_state.globLastThrowReason, -1);
            }
            if (throwCounter > g_state.lastThrowCounter) {
                const bool baseline = g_state.lastThrowCounter < 0;
                g_state.lastThrowCounter = throwCounter;
                if (!baseline && throwCounter > 0) {
                    auto* form = throwFormID != 0 ? RE::TESForm::LookupByID(throwFormID) : nullptr;
                    if (!form) {
                        REX::INFO("{}: Throw counter advanced but form {:08X} lookup failed (reason={})", kPluginName, throwFormID, throwReason);
                    } else if (LooksLikeThrowable(form)) {
                        REX::INFO("{}: Throwable detected: form {:08X} '{}' reason={}", kPluginName, throwFormID, form->GetFormEditorID() ? form->GetFormEditorID() : "", throwReason);
                        TrySpeak(kThrow, "throwable");
                    } else if (verbose) {
                        REX::INFO("{}: Throw counter ignored non-throwable form {:08X} '{}' (reason={})", kPluginName, throwFormID, form->GetFormEditorID() ? form->GetFormEditorID() : "", throwReason);
                    }
                }
            }
        }

        // Starborn power reactions: Papyrus OnSpellCast increments SSF_PowerTriggerCounter
        // and stores the cast spell FormID. Only Artifact_Power / ArtifactPower* spells
        // (Supernova, Anti-Gravity Field, ...) trigger; other spells are ignored.
        {
            int powerCounter = -1;
            RE::TESFormID powerFormID = 0;
            {
                std::scoped_lock lock(g_state.mtx);
                if (!g_state.globPowerCounter) g_state.globPowerCounter = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobPowerCounter);
                if (!g_state.globLastPowerFormID) g_state.globLastPowerFormID = RE::TESGlobal::LookupByEditorID<RE::TESGlobal>(kGlobLastPowerFormID);
                if (g_state.globPowerCounter) powerCounter = ReadGlobalInt(g_state.globPowerCounter, -1);
                if (g_state.globLastPowerFormID) {
                    const auto rawId = std::lround(g_state.globLastPowerFormID->GetValue());
                    if (rawId > 0) powerFormID = static_cast<RE::TESFormID>(rawId);
                }
            }
            if (powerCounter > g_state.lastPowerCounter) {
                const bool baseline = g_state.lastPowerCounter < 0;
                g_state.lastPowerCounter = powerCounter;
                if (!baseline && powerCounter > 0) {
                    auto* form = powerFormID != 0 ? RE::TESForm::LookupByID(powerFormID) : nullptr;
                    if (!form) {
                        REX::INFO("{}: Power counter advanced but form {:08X} lookup failed", kPluginName, powerFormID);
                    } else if (LooksLikeStarbornPower(form)) {
                        REX::INFO("{}: Starborn power detected: form {:08X} '{}'", kPluginName, powerFormID, form->GetFormEditorID() ? form->GetFormEditorID() : "");
                        TrySpeak(kPower, "starborn power");
                    } else if (verbose) {
                        REX::INFO("{}: Power counter ignored non-power spell {:08X} '{}'", kPluginName, powerFormID, form->GetFormEditorID() ? form->GetFormEditorID() : "");
                    }
                }
            }
        }

        // Poll the SSF_CombatTriggerCounter TESGlobal (incremented by the
        // Papyrus quest when the player enters combat) to trigger the
        // Combat line. This is the routed path for combat starts.
        {
            int counter = -1;
            {
                std::scoped_lock lock(g_state.mtx);
                if (g_state.globCombatCounter) counter = ReadGlobalInt(g_state.globCombatCounter, -1);
            }
            if (counter > g_state.lastCombatCounter) {
                g_state.lastCombatCounter = counter;
                if (counter > 0) {
                    TrySpeak(kCombat, "combat started");
                }
            }
        }

        // REV-8 / ground vehicle boarding: Papyrus increments SSF_VehicleTriggerCounter on sit.
        // Only real vehicle/pilot-seat sits should trigger. Generic benches/chairs are ignored.
        static std::chrono::steady_clock::time_point vehicleConfirmUntil{};
        static bool vehicleConfirmPending = false;
        {
            int vcounter = -1;
            {
                std::scoped_lock lock(g_state.mtx);
                if (g_state.globVehicleCounter) vcounter = ReadGlobalInt(g_state.globVehicleCounter, -1);
            }
            if (vcounter > g_state.lastVehicleCounter) {
                g_state.lastVehicleCounter = vcounter;
                if (vcounter > 0) {
                    if (current.piloting) {
                        ScheduleVehicleTrigger("Papyrus OnSit (ship pilot seat)");
                    } else {
                        vehicleConfirmPending = true;
                        vehicleConfirmUntil = now + std::chrono::seconds(2);
                        REX::INFO("{}: Vehicle sit counter received; waiting for vehicle confirmation (pilot/camera)", kPluginName);
                    }
                }
            }
        }

        // Backup: detect REV-8 / vehicle camera state transition.
        {
            static bool wasInVehicleCamera = false;
            bool inVehicleCamera = false;
            if (auto* cam = RE::PlayerCamera::GetSingleton()) {
                inVehicleCamera = cam->QCameraEquals(RE::CameraState::kVehicle);
            }
            if (inVehicleCamera && !wasInVehicleCamera) {
                ScheduleVehicleTrigger("PlayerCamera kVehicle");
                vehicleConfirmPending = false;
            }
            // If Papyrus reported a sit, confirm only when we actually enter a vehicle context.
            if (vehicleConfirmPending) {
                if (current.piloting || inVehicleCamera) {
                    ScheduleVehicleTrigger(current.piloting ? "Papyrus OnSit confirmed (ship pilot)" : "Papyrus OnSit confirmed (vehicle camera)");
                    vehicleConfirmPending = false;
                } else if (now >= vehicleConfirmUntil) {
                    REX::INFO("{}: Ignoring OnSit vehicle counter (not a vehicle/pilot seat)", kPluginName);
                    vehicleConfirmPending = false;
                }
            }
            wasInVehicleCamera = inVehicleCamera;
        }

        // Clear log toggle (Gameplay Option): truncate log and reset flag.
        {
            static bool lastClear = false;
            RE::TESGlobal* clearGlob = nullptr;
            {
                std::scoped_lock lock(g_state.mtx);
                clearGlob = g_state.globClearLog;
            }
            const bool clearNow = clearGlob && clearGlob->value > 0.5f;
            if (clearNow && !lastClear) {
                try {
                    const char* userProfile = std::getenv("USERPROFILE");
                    if (userProfile && *userProfile) {
                        const auto docs = std::filesystem::path(userProfile) / "Documents" / "My Games" / "Starfield" / "SFSE" / "Logs" / "SaySomethingStarfield.log";
                        std::error_code ec;
                        std::filesystem::create_directories(docs.parent_path(), ec);
                        std::ofstream out(docs, std::ios::trunc);
                        if (out.is_open()) {
                            out << "Log cleared by user via Gameplay Options." << std::endl;
                            out.close();
                        }
                    }
                } catch (...) {}
                REX::INFO("{}: Log cleared by user via Gameplay Options.", kPluginName);
                if (clearGlob) clearGlob->value = 0.0f;
            }
            lastClear = clearNow;
        }

        // Test voice toggle (Gameplay Option): play one line for current voice mode.
        {
            static auto lastTestAt = std::chrono::steady_clock::time_point{};
            RE::TESGlobal* testGlob = nullptr;
            int mode = 0;
            {
                std::scoped_lock lock(g_state.mtx);
                testGlob = g_state.globTestVoice;
                mode = ReadGlobalInt(g_state.globVoiceMode, g_state.settings.voiceMode);
            }
            const bool testNow = testGlob && testGlob->value > 0.5f;
            const auto now = std::chrono::steady_clock::now();
            if (testNow && (lastTestAt.time_since_epoch().count() == 0 || now - lastTestAt >= std::chrono::seconds(2))) {
                if (mode <= 0) mode = 6; // allow test even when mode is Off
                const auto voiceType = ResolveVoiceTypeForMode(mode);
                auto row = PickLine(voiceType, kMenu);
                if (!row) row = PickLine(voiceType, kCombat);
                if (!row) row = PickLine(voiceType, kLoot);
                if (row) {
                    REX::INFO("{}: Test voice: mode={} voiceType='{}' wem='{}' line='{}'", kPluginName, mode, voiceType, row->wemPath, row->dialogue);
                    GetWorker().Submit(std::move(*row));
                } else {
                    REX::WARN("{}: Test voice: no line found for voiceType='{}' (mode={})", kPluginName, voiceType, mode);
                }
                lastTestAt = now;
                if (testGlob) testGlob->value = 0.0f;
            } else if (testNow) {
                // consume repeated value to avoid stuck state
                if (testGlob) testGlob->value = 0.0f;
            }
        }

        // v1.2.6: Do NOT poll player->IsInCombat() for sustained combat (sticky/unreliable in SF 1.16.244).
        // Combat triggers are driven by Papyrus OnCombatStateChanged -> SSF_CombatTriggerCounter only (no REL::ID(0) event sinks).
        previous = current;
        hazardWasChanging = hazardChanging;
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
            const auto menu = std::string_view(a_event.menuName.c_str());
            if (menu == "LoadingMenu") {
                g_resetMonitor = true;
            }
            // Log menu open/close for supported menus so we can verify
            // BarterMenu (trade) and DataMenu (inventory) fire just like v1.1.6.
            bool isSupportedMenu = (menu == "DataMenu" || menu == "BarterMenu" || menu == "DialogueMenu");
            if (isSupportedMenu) {
                std::scoped_lock lock(g_state.mtx);
                REX::INFO("{}: MenuOpenCloseEvent menu={} opening={} globalsCached={} masterEnabled={}",
                    kPluginName, menu, a_event.opening ? 1 : 0,
                    g_state.globalsCached ? 1 : 0,
                    g_state.globMasterEnabled ? ReadGlobalInt(g_state.globMasterEnabled, -1) : -1);
            }
            // DataMenu triggers only on open; Barter/Dialogue trigger only on close
            // (after a 1000 ms delay) and only with their allowed categories.
            if (menu == "DataMenu") {
                if (a_event.opening) {
                    bool needsCache = false;
                    {
                        std::scoped_lock lock(g_state.mtx);
                        needsCache = !g_state.globalsCached;
                    }
                    if (needsCache) {
                        CacheGlobals();
                    }
                    {
                        std::scoped_lock lock(g_state.mtx);
                        g_state.menuFilter = "DataMenu";
                    }
                    TrySpeak(kMenu, menu);
                }
            } else if ((menu == "BarterMenu" || menu == "DialogueMenu") && !a_event.opening) {
                // Closing: schedule the trigger 1000 ms later.
                {
                    std::scoped_lock lock(g_state.mtx);
                    g_state.menuFilter = std::string(menu);
                    g_state.pendingMenuDelay = true;
                    g_state.pendingMenuName = std::string(menu);
                    g_state.pendingMenuFire = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
                }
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
            PrepareVoiceVolume();
            {
                std::scoped_lock lock(g_state.mtx);
                REX::INFO("{}: test globals: clearLog={} testVoice={}",
            kPluginName, (void*)g_state.globClearLog, (void*)g_state.globTestVoice);
        REX::INFO("{}: globals after cache: enabled={}, voiceMode={}, chance={}, cooldown={}, volumeGlobal={}",
                    kPluginName,
                    g_state.globMasterEnabled ? ReadGlobalInt(g_state.globMasterEnabled, -1) : -1,
                    g_state.globVoiceMode ? ReadGlobalInt(g_state.globVoiceMode, -1) : -1,
                    g_state.globSpeakChance ? ReadGlobalInt(g_state.globSpeakChance, -1) : -1,
                    g_state.globCooldown ? ReadGlobalInt(g_state.globCooldown, -1) : -1,
                    g_state.globVolumeGlobal ? ReadGlobalInt(g_state.globVolumeGlobal, -1) : -1);
            }

            if (auto* ui = RE::UI::GetSingleton()) {
                // UI inherits multiple BSTEventSource bases; qualify to avoid ambiguity.
                ui->RE::BSTEventSource<RE::MenuOpenCloseEvent>::RegisterSink(MenuOpenCloseHandler::GetSingleton());
                REX::INFO("{}: registered MenuOpenCloseEvent sink (BarterMenu/DialogueMenu/DataMenu).", kPluginName);
            } else {
                REX::WARN("{}: UI singleton not available; cannot register menu sink.", kPluginName);
            }
            // v1.2.6: TESActivateEvent/TESCombatEvent GetEventSource() use REL::ID(0) on SF 1.16.244.0 -> crash.
            // Combat is triggered via Papyrus OnCombatStateChanged -> SSF_CombatTriggerCounter.
            // Vehicle is triggered via Papyrus OnSit counter + PlayerCamera kVehicle state.
            if (const auto* tasks = SFSE::GetTaskInterface()) {
                tasks->AddPermanentTask(MonitorPlayer);
            } else {
                REX::WARN("{}: task interface unavailable; only menu triggers will work.", kPluginName);
            }
            break;
        default:
            break;
        }
    }
}

// Version-independent SFSE metadata: signature-based independence with no
// Address Library dependency and no game-struct use (same model as the
// proven SFMemoryThreadPoolTuning plugin), so the DLL also loads safely in
// Creation Kit. No runtime REL::ID lookups: combat/vehicle triggers are routed
// through Papyrus events instead.
SFSE_PLUGIN_VERSION = []() noexcept {
    SFSE::PluginVersionData v{};
    v.PluginVersion({ 1, 5, 9, 0 });
    v.PluginName(kPluginName);
    v.AuthorName("Sonic1SVK");
    v.UsesSigScanning(true);
    v.UsesAddressLibrary(true);
    v.IsLayoutDependent(true);
    return v;
}();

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






