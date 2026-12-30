# SaySomethingStarfield

A small Starfield mod that plays short vanilla voice lines in reaction to gameplay events.

## What it includes

- **ESM builder** (`builder/`, C# / .NET 10, `Taosecurity.Starfield.BuildKit`)
  - Reads `voice_index.csv`.
  - Generates `SaySomethingStarfield.esm`.
  - Creates native Gameplay Options (voice mode, chance, cooldowns, per-trigger toggles).
  - Creates TESGlobal mirrors and a start-game-enabled quest (`SSF_OptionsQuest`) with the Papyrus sync script properties.
  - Creates SoundMarker (SOUN) records mapped to the supported voice types and selected `voice_index.csv` rows.

- **Papyrus quest script** (`papyrus/SSF_OptionsQuestScript.psc`)
  - Listens for `OnGameplayOptionChanged` and `OnPlayerLoadGame`.
  - Copies `GameplayOption.GetValue()` into the TESGlobal mirrors (clean native pattern, no C++ struct offset guessing).
  - Forwards safe gameplay events (combat, sit/vehicle, loot, throwable use and spell cast) as TESGlobal counters and FormIDs so the C++ plugin needs no version-specific event addresses.

- **SFSE plugin** (`plugin/`, C++23, xmake, CommonLibSF)
  - Reads TESGlobal values (Gameplay Options synced by Papyrus) with INI fallback.
  - Triggers on supported menus and gameplay situations.
  - Loads the matching WEM from `voice_index.csv` and reads bytes from `Starfield - Voices01/02.ba2` and `VoicesPatch`.
  - Plays via `RE::BGSAudio::AkSoundEngine::PostEvent` using an external-source payload (Wwise external source).

## Triggers

- Menu reactions: `BarterMenu` / `DialogueMenu` / `DataMenu`.
- Combat / hit / vehicle / oxygen / hazard (hazard off by default).
- Loot reactions (rare/epic/legendary).
- Grenade / mine throw (throwable WEAP detection).
- Starborn power use (Supernova / other `Artifact_Power` spells).

## Repository layout

```text
SaySomethingStarfield/
  builder/                  # C# .NET 10 ESM builder (BuildKit)
  papyrus/                  # Papyrus source + compiled PEX
  plugin/                   # C++23 SFSE plugin (xmake + CommonLibSF)
  voice_index.csv           # Voice line index (input for builder / runtime)
  .github/workflows/build.yml
```

## Build (GitHub Actions)

The workflow builds on `windows-latest`:
- builds `SaySomethingStarfield.esm` with `dotnet`
- builds `SaySomethingStarfield.dll` with `xmake` + MSVC (CommonLibSF)
- packages `SaySomethingStarfield.zip` with:

```text
Data/SaySomethingStarfield.esm
Data/SFSE/Plugins/SaySomethingStarfield.dll
Data/SFSE/Plugins/SaySomethingStarfield.ini
Data/SFSE/Plugins/SaySomethingStarfield/voice_index.csv
Data/Scripts/SSF_OptionsQuestScript.pex
```

## Local builder run (if .NET 10 SDK is installed)

```powershell
dotnet run --project .\builder\SaySomethingBuilder.csproj -c Release -- .\out
```

## Local plugin build (if xmake + MSVC are installed)

```powershell
git clone --recurse-submodules https://github.com/libxse/commonlibsf.git plugin\external\commonlibsf
cd plugin
xmake f -p windows -a x64 -m release -y
xmake -y
```

## Notes

- The plugin uses the **safe** Gameplay Option sync pattern (GPOF -> Papyrus -> TESGlobal -> C++ reads TESGlobal). No raw BGSGameplayOption struct offset guessing.
- Voice playback uses Wwise external source. The Wwise event name/ID is configurable in `SaySomethingStarfield.ini`.
- `voice_index.csv` is the source of truth for available lines. If you change it, rebuild the ESM/package (GitHub Actions does this).
- The plugin uses signature-based address independence with no Address Library dependency and no game-struct use; no runtime `REL::ID` lookups are performed.

## Version 1.5.2

- Fix: master **Enabled** switch now reads `SSF_Glob_Enabled` (Gameplay Option mirror) instead of the wrong global name.
- Fix: loot trigger now reacts only to **weapons/armor** with rare/epic/legendary rarity (avoids false positives like crafting resources).
- Fix: builder lock path is stable in CI (`builder/SaySomethingStarfield.ids.lock.json`) and CI fails if records are missing from the lock.
- Volume slider value is synced but runtime Wwise volume scaling is not implemented yet (pinned CommonLibSF does not expose `SetGameObjectOutputBusVolume`; PDO-style fix needs RE/Wwise internals).
- Plugin metadata/version cleanup.

## Version 1.5.1

- Vendor lip-flap MVP (optional): when a bark plays on vendor/dialogue interaction (`BarterMenu` / `DialogueMenu`), SSS requests a short mouth-flap animation through Cassiopeia Papyrus Extender (`SetMorphValue`). Soft dependency; if Cassiopeia is not installed, disable `LipSyncVendors` in INI.
- This is not true FaceFX phoneme lip sync.

## Version 1.5.0

- Grenade / mine reactions: throwing a throwable plays a short warning line. Detected through the Papyrus `OnItemRemoved` event; only throwable WEAP records (keywords `InventoryCategoryWeaponThrowable` / `WeaponTypeThrown` / `WeaponTypeMine` or matching EditorID) trigger.
- Starborn power reactions: casting a Starborn power (e.g. Supernova) plays a short reaction line. Detected through the Papyrus `OnSpellCast` event; only `Artifact_Power` / `ArtifactPower*` spells trigger.
- New Gameplay Options: `Say Something: Grenade / mine lines` (default on, 10 s cooldown) and `Say Something: Starborn power lines` (default on, 20 s cooldown), plus matching `Throw*` / `Power*` INI fallbacks.
- `voice_index.csv` now includes explicit `Throw` and `Power` categories (with fallback to `Combat` lines when no dedicated category row is found).
- Added Constellation-mapped reaction lines (Andreja, Sarah Morgan, Barrett, Sam Coe) mapped to player voice types for throw/power reactions.

## Version 1.4.2

- Plugin metadata is now fully version-independent: signature-based address independence with no Address Library dependency and no game-struct use, so the SFSE plugin loads safely in Creation Kit as well. No runtime `REL::ID` lookups are performed; combat/vehicle triggers go through Papyrus events.

## Version 1.4.1

- Version-independent SFSE plugin metadata via Address Library V2 + 1.14.70 layout (requires the matching Address Library `versionlib-*.bin`).

## Version 1.4.0

- Loot reactions: looting a Rare, Epic or Legendary item from a container or corpse plays a short celebration line.
- Gameplay Options: `Say Something: Loot reactions` (default on) and `Say Something: Loot lines cooldown` (5-120 seconds, default 25).

## Version 1.1.0

- `VoiceMode` adds **Auto (match player gender)**, the new default.
- Combat, hurt, pilot seat and low oxygen lines, each with its own toggle and cooldown. Hazard lines are experimental and off by default.
- Situations are detected by checking the player twice a second. Rovers and mechs are not detected.
- The new triggers need `voice_index.csv` rows in the categories `Combat`, `Hit`, `Vehicle`, `Oxygen`, `Cold` and `Heat`.
- After editing the `.psc`, recompile and commit `SSF_OptionsQuestScript.pex`.
