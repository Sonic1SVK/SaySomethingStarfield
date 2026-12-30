# SaySomethingStarfield

A small Starfield mod that plays short vanilla voice lines when supported menus open.

## What it includes

- **ESM builder** (`builder/`, C# / .NET 10, `Taosecurity.Starfield.BuildKit`)
  - Reads `voice_index.csv`.
  - Generates `SaySomethingStarfield.esm`.
  - Creates native Gameplay Options:
    - `SSF_VoiceMode` (Off / Female Even-Toned / Male Even-Toned / Player Voice Female / Player Voice Male / Random Supported)
    - `SSF_SpeakChance` (0-100%)
    - `SSF_CooldownSeconds` (0-60)
  - Creates TESGlobal mirrors:
    - `SSF_Glob_VoiceMode`, `SSF_Glob_SpeakChance`, `SSF_Glob_Cooldown`
  - Creates SoundMarker (SOUN) records mapped to the 4 requested voice types and the selected `voice_index.csv` rows.
  - Creates a start-game-enabled quest (`SSF_OptionsQuest`) with the Papyrus sync script properties.

- **Papyrus quest script** (`papyrus/SSF_OptionsQuestScript.psc`)
  - Listens for `OnGameplayOptionChanged` and `OnPlayerLoadGame`.
  - Copies `GameplayOption.GetValue()` into the TESGlobal mirrors (clean native pattern, no C++ struct offset guessing).
  - Forwards safe gameplay events (combat, sit/vehicle, loot, throwable use and spell cast) as TESGlobal counters and FormIDs so the C++ plugin needs no version-specific event addresses.

- **SFSE plugin** (`plugin/`, C++23, xmake, CommonLibSF)
  - Registers a `RE::MenuOpenCloseEvent` sink.
  - Triggers on `BarterMenu`, `DialogueMenu`, `DataMenu` opens.
  - Reads TESGlobal values (Gameplay Options synced by Papyrus) with INI fallback.
  - Checks player sex via `PlayerCharacter::GetSingleton()->GetNPC()->IsFemale()` (available for voice/mode logic).
  - Loads the matching WEM from `voice_index.csv` and reads bytes from `Starfield - Voices01/02.ba2` and `VoicesPatch` (BTDX v2 GNRL, stored or zlib), on a background thread.
  - Plays via `RE::BGSAudio::AkSoundEngine::PostEvent` using an external-source payload (`AkExternalSourceInfo`, Wwise Vorbis).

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
- Voice playback uses Wwise external source. The Wwise event name/ID is configurable in `SaySomethingStarfield.ini` because the exact event with an external-source slot can vary by setup.
- `voice_index.csv` was generated from Starfield BA2/ESM voice data (no `.wem` extraction required).

## Version 1.5.0

- Grenade / mine reactions: throwing a throwable plays a short warning line. Detected through the Papyrus `OnItemRemoved` event; only throwable WEAP records (keywords `InventoryCategoryWeaponThrowable` / `WeaponTypeThrown` / `WeaponTypeMine` or a matching EditorID) trigger, so drops and other item removals are ignored.
- Starborn power reactions: casting a power such as Supernova plays a short combat/warning line. Detected through the Papyrus `OnSpellCast` event; only `Artifact_Power` / `ArtifactPower*` spells trigger, so ordinary spells are ignored.
- New Gameplay Options: `Say Something: Grenade / mine lines` (default on, 10 s cooldown) and `Say Something: Starborn power lines` (default on, 20 s cooldown), plus matching `Throw*` / `Power*` INI fallbacks.
- Dedicated `Throw`/`Throwable`/`Grenade` and `Power`/`Starborn` categories are supported in `voice_index.csv`; if absent, the plugin falls back to the existing `Combat` warning lines.

## Version 1.4.2

- Plugin metadata is now fully version-independent: signature-based address independence with no Address Library dependency and no game-struct use, so the SFSE plugin loads safely in Creation Kit as well (same mechanism as SFMemoryThreadPoolTuning). No runtime `REL::ID` lookups are performed; combat/vehicle triggers go through Papyrus events.

## Version 1.4.1

- Version-independent SFSE plugin metadata via Address Library V2 + 1.14.70 layout (requires the matching Address Library `versionlib-*.bin`).

## Version 1.4.0

- Loot reactions: looting a Rare, Epic or Legendary item from a container or corpse plays a short celebration line.
- Gameplay Options: `Say Something: Loot reactions` (default on) and `Say Something: Loot lines cooldown` (5-120 seconds, default 25).
- Needs `voice_index.csv` rows in the category `Loot`.

## Version 1.1.0

- `VoiceMode` adds **Auto (match player gender)**, the new default.
- Combat, hurt, pilot seat and low oxygen lines, each with its own toggle and cooldown. Hazard lines are experimental and off by default.
- Situations are detected by checking the player twice a second. Rovers and mechs are not detected.
- The new triggers need `voice_index.csv` rows in the categories `Combat`, `Hit`, `Vehicle`, `Oxygen`, `Cold` and `Heat`.
- After editing the `.psc`, recompile and commit `SSF_OptionsQuestScript.pex`.
