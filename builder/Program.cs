using System.Globalization;
using System.Text;
using BuildKit;
using Mutagen.Bethesda;
using Mutagen.Bethesda.Plugins;
using Mutagen.Bethesda.Starfield;
using Noggog;

static class Program
{
    private const string PluginName = "SaySomethingStarfield.esm";
    private const string ModAuthor = "SaySomethingStarfield";
    private const string ModDescription = "Say Something, Starfield: player-triggered short vanilla voice lines with Gameplay Options.";

    // The 4 voice types requested for this mod. (voice_index.csv may contain more rows; we map these.)
    private static readonly string[] SupportedVoiceTypes =
    [
        "GenericFemaleEvenToned",
        "PlayerVoiceFemale01",
        "GenericMaleEvenToned",
        "PlayerVoiceMale01",
    ];

    private sealed record VoiceRow(string Plugin, string Category, string VoiceType, string WemPath, string Dialogue);

    public static int Main(string[] args)
    {
        try
        {
            var builderDir = AppContext.BaseDirectory;
            var csvPath = Path.Combine(builderDir, "voice_index.csv");
            if (!File.Exists(csvPath))
            {
                // When running via `dotnet run --project builder/...` the CSV is next to the project.
                var projectDir = Path.GetFullPath(Path.Combine(builderDir, "..", "..", ".."));
                var alt = Path.Combine(projectDir, "voice_index.csv");
                if (File.Exists(alt)) csvPath = alt;
            }
            if (!File.Exists(csvPath))
                throw new FileNotFoundException($"voice_index.csv not found. Looked near: {builderDir}");

            var rows = ReadCsv(csvPath);
            var selected = rows.Where(r => SupportedVoiceTypes.Contains(r.VoiceType, StringComparer.OrdinalIgnoreCase)).ToList();
            Console.WriteLine($"Loaded {rows.Count} voice rows from {csvPath}");
            Console.WriteLine($"Selected {selected.Count} rows for {SupportedVoiceTypes.Length} supported voice types.");

            var byType = selected.GroupBy(r => r.VoiceType, StringComparer.OrdinalIgnoreCase)
                                 .ToDictionary(g => g.Key, g => g.ToList(), StringComparer.OrdinalIgnoreCase);
            foreach (var vt in SupportedVoiceTypes)
                Console.WriteLine($"  - {vt}: {(byType.TryGetValue(vt, out var l) ? l.Count : 0)} lines");

            var outDir = args.Length > 0 ? Path.GetFullPath(args[0]) : Path.Combine(Environment.CurrentDirectory, "out");
            Directory.CreateDirectory(outDir);

            // BuildKit's PluginWriter expects a GameData. For CI (no Starfield installed) we use an empty temp data dir
            // and disable gap checking. No masters are opened or required because this plugin has no master records.
            var emptyDataDir = Directory.CreateDirectory(Path.Combine(Path.GetTempPath(), "SaySomethingStarfield-empty-data")).FullName;
            using var game = new GameData(emptyDataDir);

            var mod = Plugin.New(PluginName, PluginStyle.Light, ModAuthor, ModDescription);

            // -----------------------------------------------------------------
            // TESGlobal mirrors (read natively by the SFSE plugin via TESGlobal).
            // The Papyrus quest script copies Gameplay Option values into these.
            // -----------------------------------------------------------------
            var globVoiceMode = mod.Globals.AddNew("SSF_Glob_VoiceMode");
            globVoiceMode.Data = 6f; // default: Auto (match player gender)
            var globChance = mod.Globals.AddNew("SSF_Glob_SpeakChance");
            globChance.Data = 100f;
            var globCooldown = mod.Globals.AddNew("SSF_Glob_Cooldown");
            globCooldown.Data = 5f;
            var globCombatCounter = mod.Globals.AddNew("SSF_CombatTriggerCounter");
            globCombatCounter.Data = 0f;
            var globVehicleCounter = mod.Globals.AddNew("SSF_VehicleTriggerCounter");
            globVehicleCounter.Data = 0f;
            var globVolumeGlobal = mod.Globals.AddNew("SSF_VolumeGlobal");
            globVolumeGlobal.Data = 120f; // default: 120%
            var globClearLog = mod.Globals.AddNew("SSF_Glob_ClearLog");
            globClearLog.Data = 0f;
            var globTestVoice = mod.Globals.AddNew("SSF_Glob_TestVoice");
            globTestVoice.Data = 0f;
            var globEnabled = mod.Globals.AddNew("SSF_Glob_Enabled");
            globEnabled.Data = 1f; // default: enabled
            var globEnableLoot = mod.Globals.AddNew("SSF_Glob_EnableLoot");
            globEnableLoot.Data = 1f; // default: loot reactions enabled
            var globLootCooldown = mod.Globals.AddNew("SSF_Glob_LootCooldown");
            globLootCooldown.Data = 25f;
            var globLastLootFormID = mod.Globals.AddNew("SSF_Glob_LastLootFormID");
            globLastLootFormID.Data = 0f;
            var globLootTriggerCounter = mod.Globals.AddNew("SSF_Glob_LootTriggerCounter");
            globLootTriggerCounter.Data = 0f;
            var globThrowTriggerCounter = mod.Globals.AddNew("SSF_ThrowTriggerCounter");
            globThrowTriggerCounter.Data = 0f;
            var globLastThrowFormID = mod.Globals.AddNew("SSF_Glob_LastThrowFormID");
            globLastThrowFormID.Data = 0f;
            var globLastThrowReason = mod.Globals.AddNew("SSF_Glob_LastThrowReason");
            globLastThrowReason.Data = 0f;
            var globPowerTriggerCounter = mod.Globals.AddNew("SSF_PowerTriggerCounter");
            globPowerTriggerCounter.Data = 0f;
            var globLastPowerFormID = mod.Globals.AddNew("SSF_Glob_LastPowerFormID");
            globLastPowerFormID.Data = 0f;
            var globLipSyncRequest = mod.Globals.AddNew("SSF_Glob_LipSyncRequest");
            globLipSyncRequest.Data = 0f;

            // -----------------------------------------------------------------
            // Gameplay Options (native Settings > Gameplay Options).
            // -----------------------------------------------------------------
            var optEnabled = GameplayOptions.Bool(
                mod,
                editorId: "SSF_Enabled",
                name: "Say Something: Enabled",
                description: "Master enable/disable for Say Something voice lines.",
                defaultOn: true);

            var optVoiceMode = GameplayOptions.Choice(
                mod,
                editorId: "SSF_VoiceMode",
                name: "Say Something: Voice",
                description: "Which voice line pool to use when Say Something triggers on a supported menu. OFF disables playback.",
                choices:
                [
                    ("OFF", "Do not play any voice line."),
                    ("FEMALE (EVEN TONED)", "Use GenericFemaleEvenToned vanilla lines."),
                    ("MALE (EVEN TONED)", "Use GenericMaleEvenToned vanilla lines."),
                    ("PLAYER VOICE FEMALE", "Use PlayerVoiceFemale01 vanilla lines."),
                    ("PLAYER VOICE MALE", "Use PlayerVoiceMale01 vanilla lines."),
                    ("RANDOM SUPPORTED", "Pick a random supported voice type for each trigger."),
                    ("AUTO (MATCH PLAYER GENDER)", "Even-toned female or male lines, following your character."),
                ],
                defaultIndex: 6);

            var optChance = GameplayOptions.Number(
                mod,
                editorId: "SSF_SpeakChance",
                name: "Say Something: Chance",
                description: "Percent chance to play a voice line when a supported menu opens.",
                min: 0, max: 100, step: 5, defaultValue: 100);

            var optCooldown = GameplayOptions.Number(
                mod,
                editorId: "SSF_CooldownSeconds",
                name: "Say Something: Cooldown",
                description: "Minimum seconds between spoken lines. 0 means no cooldown.",
                min: 0, max: 60, step: 1, defaultValue: 5);

            var optVolume = GameplayOptions.Number(
                mod,
                editorId: "SSF_Volume",
                name: "Say Something: Volume",
                description: "Playback volume in percent (10-200).",
                min: 10, max: 200, step: 10, defaultValue: 120);

            var optClearLog = GameplayOptions.Bool(
                mod,
                editorId: "SSF_ClearLog",
                name: "Say Something: Clear Log File",
                description: "Clears the plugin log file at:\nDocuments\\My Games\\Starfield\\SFSE\\Logs\\SaySomethingStarfield.log",
                defaultOn: false);

            // Per-trigger toggle and cooldown. Keep in step with kTriggers in the plugin.
            var groupOptions = new List<IGameplayOptionGetter> { optEnabled, optVoiceMode, optChance, optCooldown, optVolume };
            var triggerProps = new List<(string Name, FormKey Target)>();
            foreach (var (trigger, label, on, seconds) in new[]
                     {
                         ("Combat", "Combat lines", true, 30), ("Hit", "Hurt lines", true, 20),
                         ("Vehicle", "Pilot seat lines", true, 30), ("Oxygen", "Low oxygen lines", true, 45),
                         ("Hazard", "Hazard lines", false, 60),
                         ("Throw", "Grenade / mine lines", true, 10),
                         ("Power", "Starborn power lines", true, 20),
                     })
            {
                var enabledGlobal = mod.Globals.AddNew($"SSF_Glob_{trigger}Enabled");
                enabledGlobal.Data = on ? 1f : 0f;
                var cooldownGlobal = mod.Globals.AddNew($"SSF_Glob_{trigger}Cooldown");
                cooldownGlobal.Data = (float)seconds;
                var enabledOption = GameplayOptions.Bool(mod, $"SSF_{trigger}Enabled", $"Say Something: {label}",
                    $"Play a voice line for this situation: {label.ToLowerInvariant()}.", on);
                var cooldownOption = GameplayOptions.Number(mod, $"SSF_{trigger}Cooldown", $"Say Something: {label} cooldown",
                    "Minimum seconds between lines of this kind.", min: 0, max: 300, step: 5, defaultValue: seconds);
                groupOptions.Add(enabledOption);
                groupOptions.Add(cooldownOption);
                triggerProps.Add(($"SSF_{trigger}Enabled", enabledOption.FormKey));
                triggerProps.Add(($"SSF_{trigger}Cooldown", cooldownOption.FormKey));
                triggerProps.Add(($"SSF_Glob_{trigger}Enabled", enabledGlobal.FormKey));
                triggerProps.Add(($"SSF_Glob_{trigger}Cooldown", cooldownGlobal.FormKey));
            }

            var optEnableLoot = GameplayOptions.Bool(
                mod,
                editorId: "SSF_EnableLoot",
                name: "Say Something: Loot reactions",
                description: "Play a celebration voice line when looting Rare, Epic or Legendary items.",
                defaultOn: true);
            var optLootCooldown = GameplayOptions.Number(
                mod,
                editorId: "SSF_LootCooldown",
                name: "Say Something: Loot lines cooldown",
                description: "Minimum seconds between loot reaction lines.",
                min: 5, max: 120, step: 5, defaultValue: 25);
            groupOptions.Add(optEnableLoot);
            groupOptions.Add(optLootCooldown);
            triggerProps.Add(("SSF_EnableLoot", optEnableLoot.FormKey));
            triggerProps.Add(("SSF_Glob_EnableLoot", globEnableLoot.FormKey));
            triggerProps.Add(("SSF_LootCooldown", optLootCooldown.FormKey));
            triggerProps.Add(("SSF_Glob_LootCooldown", globLootCooldown.FormKey));
            triggerProps.Add(("SSF_Glob_LastLootFormID", globLastLootFormID.FormKey));
            triggerProps.Add(("SSF_Glob_LootTriggerCounter", globLootTriggerCounter.FormKey));



            var optTestVoice = GameplayOptions.Bool(
                mod,
                editorId: "SSF_TestVoice",
                name: "Say Something: Test voice",
                description: "Toggle ON to play one test voice line now (for volume/testing). Resets to OFF automatically.",
                defaultOn: false);
            groupOptions.Add(optClearLog);
            groupOptions.Add(optTestVoice);
            GameplayOptions.Group(mod, "SSF_OptionsGroup", "Say Something, Starfield", groupOptions);

            // -----------------------------------------------------------------
            // SoundMarker (SOUN) records mapped to voice_index.csv.
            // The user requested SoundMarker records for the 4 supported voice types.
            // We create one type-level marker per supported voice type, plus one marker
            // per indexed CSV line so the ESM contains an explicit record mapping.
            // Runtime playback uses Wwise external-source audio from the CSV/WEM paths.
            // -----------------------------------------------------------------
            foreach (var vt in SupportedVoiceTypes)
            {
                var edidSuffix = SanitizeEdid(vt);
                var rowsForType = byType.TryGetValue(vt, out var vtRows) ? vtRows : [];

                // Type-level SoundMarker (requested).
                var typeMarker = mod.SoundMarkers.AddNew($"SSF_Voice_{edidSuffix}");
                typeMarker.FormVersion = Plugin.CkFormVersion;

                // Per-line SoundMarker records mapped to voice_index.csv rows.
                var lineIndex = 0;
                foreach (var row in rowsForType)
                {
                    lineIndex++;
                    var wemId = Path.GetFileNameWithoutExtension(row.WemPath);
                    var lineEdid = $"SSF_Line_{edidSuffix}_{wemId}";
                    if (lineEdid.Length > 60) lineEdid = lineEdid[..60];
                    if (mod.SoundMarkers.Any(r => string.Equals(r.EditorID, lineEdid, StringComparison.OrdinalIgnoreCase)))
                        lineEdid = $"{lineEdid}_{lineIndex:000}";

                    var lineMarker = mod.SoundMarkers.AddNew(lineEdid);
                    lineMarker.FormVersion = Plugin.CkFormVersion;
                }

                Console.WriteLine($"  Created {1 + rowsForType.Count} SoundMarker records for {vt}.");
            }

            // -----------------------------------------------------------------
            // Quest + Papyrus script (syncs Gameplay Options -> TESGlobal mirrors).
            // The script is compiled separately (Papyrus/Caprica) and packaged as PEX.
            // -----------------------------------------------------------------
            // Quests.New writes the empty condition and alias lists a Creation Kit quest has.
            var quest = Quests.New(mod, "SSF_OptionsQuest");
            quest.Name = "Say Something Options Sync";
            quest.Data = new QuestData
            {
                Flags = Quest.Flag.StartGameEnabled | Quest.Flag.StartsEnabled | Quest.Flag.RunOnce,
                Priority = 60,
            };

            var adapter = new QuestAdapter { Version = 6, ObjectFormat = 2 };
            var script = new ScriptEntry { Name = "SSF_OptionsQuestScript" };
            script.Properties.Add(ObjectProp("SSF_Enabled", optEnabled.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_Enabled", globEnabled.FormKey));
            script.Properties.Add(ObjectProp("SSF_VoiceMode", optVoiceMode.FormKey));
            script.Properties.Add(ObjectProp("SSF_SpeakChance", optChance.FormKey));
            script.Properties.Add(ObjectProp("SSF_CooldownSeconds", optCooldown.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_VoiceMode", globVoiceMode.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_SpeakChance", globChance.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_Cooldown", globCooldown.FormKey));
            script.Properties.Add(ObjectProp("SSF_Volume", optVolume.FormKey));
            script.Properties.Add(ObjectProp("SSF_ClearLog", optClearLog.FormKey));
            script.Properties.Add(ObjectProp("SSF_VolumeGlobal", globVolumeGlobal.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_ClearLog", globClearLog.FormKey));
            script.Properties.Add(ObjectProp("SSF_TestVoice", optTestVoice.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_TestVoice", globTestVoice.FormKey));
            script.Properties.Add(ObjectProp("SSF_CombatTriggerCounter", globCombatCounter.FormKey));
            script.Properties.Add(ObjectProp("SSF_VehicleTriggerCounter", globVehicleCounter.FormKey));
            script.Properties.Add(ObjectProp("SSF_ThrowTriggerCounter", globThrowTriggerCounter.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_LastThrowFormID", globLastThrowFormID.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_LastThrowReason", globLastThrowReason.FormKey));
            script.Properties.Add(ObjectProp("SSF_PowerTriggerCounter", globPowerTriggerCounter.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_LastPowerFormID", globLastPowerFormID.FormKey));
            script.Properties.Add(ObjectProp("SSF_Glob_LipSyncRequest", globLipSyncRequest.FormKey));
            foreach (var (name, target) in triggerProps)
                script.Properties.Add(ObjectProp(name, target));
            adapter.Scripts.Add(script);
            quest.VirtualMachineAdapter = adapter;

            // -----------------------------------------------------------------
            // IdLock + write
            // -----------------------------------------------------------------
            var lockPath = Path.GetFullPath(Path.Combine("builder", "SaySomethingStarfield.ids.lock.json"));
            if (!File.Exists(lockPath))
            {
                // Back-compat for older local layouts.
                var alt = Path.Combine(AppContext.BaseDirectory, "SaySomethingStarfield.ids.lock.json");
                if (File.Exists(alt)) lockPath = alt;
            }
            var ids = IdLock.Apply(mod, lockPath);
            Console.WriteLine(ids);
            if (ids.Added > 0 && Environment.GetEnvironmentVariable("GITHUB_ACTIONS") == "true")
                throw new Exception($"{ids.Added} records are not in {lockPath}. Build once on your PC and commit that file.");

            var writeOptions = new WriteOptions
            {
                GapCheck = false, // no Starfield install / sf-mod-check required for CI
            };
            var esmPath = PluginWriter.Write(mod, outDir, game, writeOptions);
            Console.WriteLine($"Wrote: {esmPath}");

            // Copy the CSV next to the output for packaging convenience.
            var csvOut = Path.Combine(outDir, "voice_index.csv");
            File.Copy(csvPath, csvOut, overwrite: true);
            Console.WriteLine($"Copied: {csvOut}");

            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine("ERROR: " + ex);
            return 1;
        }
    }

    private static ScriptObjectProperty ObjectProp(string name, FormKey target)
    {
        var p = new ScriptObjectProperty { Name = name };
        p.Object.SetTo(target);
        return p;
    }

    private static string SanitizeEdid(string value)
    {
        var sb = new StringBuilder(value.Length);
        foreach (var ch in value)
            sb.Append(char.IsLetterOrDigit(ch) ? ch : '_');
        return sb.ToString();
    }

    private static List<VoiceRow> ReadCsv(string path)
    {
        var lines = File.ReadAllLines(path);
        if (lines.Length == 0) return [];
        var header = ParseCsvLine(lines[0]);
        int Col(string name) => header.FindIndex(h => string.Equals(h, name, StringComparison.OrdinalIgnoreCase));
        var iPlugin = Col("Plugin");
        var iCategory = Col("Category");
        var iVoiceType = Col("VoiceType");
        var iWemPath = Col("WemPath");
        var iDialogue = Col("Dialogue");
        if (iPlugin < 0 || iCategory < 0 || iVoiceType < 0 || iWemPath < 0 || iDialogue < 0)
            throw new InvalidDataException("voice_index.csv header must contain: Plugin,Category,VoiceType,WemPath,Dialogue");

        var list = new List<VoiceRow>(lines.Length - 1);
        for (int i = 1; i < lines.Length; i++)
        {
            var line = lines[i];
            if (string.IsNullOrWhiteSpace(line)) continue;
            var cols = ParseCsvLine(line);
            string Get(int idx) => idx >= 0 && idx < cols.Count ? cols[idx] : "";
            list.Add(new VoiceRow(Get(iPlugin), Get(iCategory), Get(iVoiceType), Get(iWemPath), Get(iDialogue)));
        }
        return list;
    }

    // Minimal CSV parser (handles quoted commas and doubled quotes) - sufficient for voice_index.csv.
    private static List<string> ParseCsvLine(string line)
    {
        var result = new List<string>();
        var sb = new StringBuilder();
        bool inQuotes = false;
        for (int i = 0; i < line.Length; i++)
        {
            char c = line[i];
            if (inQuotes)
            {
                if (c == '"')
                {
                    if (i + 1 < line.Length && line[i + 1] == '"') { sb.Append('"'); i++; }
                    else inQuotes = false;
                }
                else sb.Append(c);
            }
            else
            {
                if (c == ',') { result.Add(sb.ToString()); sb.Clear(); }
                else if (c == '"') inQuotes = true;
                else sb.Append(c);
            }
        }
        result.Add(sb.ToString());
        return result;
    }
}





