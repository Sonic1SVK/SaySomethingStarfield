# SaySomethingStarfield

Small Starfield (SFSE) mod that makes the player character react with short vanilla voice lines during gameplay.

## What it does

- Plays short vanilla voice lines on gameplay/menu events.
- Supports multiple player voice modes (including auto/random selection).
- Uses Gameplay Options in-game (with INI fallback for local/debug use).
- Includes optional vendor/dialogue lip-flap (Cassiopeia Papyrus Extender morph pulse).

This is a reaction/bark mod, not a full voice-over system.

## Triggers

- **Menu/vendor:** `BarterMenu`, `DialogueMenu`, `DataMenu`
- **Combat:** combat state / hit reactions
- **Travel/state:** pilot seat, low oxygen, hazard (hazard is off by default)
- **Loot:** rare/epic/legendary weapon or armor pickup
- **Throwables:** grenade/mine throw
- **Starborn powers:** Starborn power use (`Artifact_Power`)

Cooldowns/chances are configurable.

## In-game settings (Gameplay Options)

Main options:
- Enable/disable
- Voice mode
- Chance
- Cooldown
- Volume (%)
- Per-trigger toggles/cooldowns (combat/hit/vehicle/oxygen/hazard/loot/throw/power)
- **Test voice** (temporary debug toggle): plays one line for the current voice mode

Notes:
- Test voice is a temporary debug helper. Use **OFF -> ON** in-game (after loading a save) to trigger it.
- Gameplay Options are synced by Papyrus to TESGlobal values; the C++ plugin reads those globals.

## Installation (manual / MO2)

Copy the package contents into the game `Data` layout (or install as MO2 mod):

```text
Data/SaySomethingStarfield.esm
Data/SFSE/Plugins/SaySomethingStarfield.dll
Data/SFSE/Plugins/SaySomethingStarfield.ini
Data/SFSE/Plugins/SaySomethingStarfield/voice_index.csv
Data/Scripts/SSF_OptionsQuestScript.pex
```

## How it works

### 1. Builder (`builder/`)
C#/.NET 10 BuildKit tool that generates `SaySomethingStarfield.esm` from `voice_index.csv`.

It creates:
- Gameplay Options (GPOF)
- TESGlobal mirrors
- Quest + script properties (`SSF_OptionsQuestScript`)
- Sound Descriptors / sound records used by the mod

The builder uses a stable ID lock: `builder/SaySomethingStarfield.ids.lock.json`.

### 2. Papyrus (`papyrus/`)
`SSF_OptionsQuestScript.psc`:
- syncs Gameplay Option values to TESGlobals
- forwards safe gameplay events (vehicle seat, item removed, spell cast) into globals/counters for the plugin
- handles vendor lip-flap timer/morph pulse via Cassiopeia (`SetMorphValue`) when requested by plugin

Compile the `.psc` and commit the `.pex` when changing script logic.

### 3. SFSE plugin (`plugin/`)
C++23 SFSE plugin (xmake + CommonLibSF):
- reads globals/INI settings
- detects supported menu/gameplay triggers
- selects a line from `voice_index.csv`
- reads `.wem` bytes from Starfield voice BA2s (`Starfield - Voices01/02.ba2`, `VoicesPatch.ba2`)
- plays audio through Wwise external-source event (`PostEvent`)

## Voice data (`voice_index.csv`)

`voice_index.csv` is the source of truth for available lines.

Columns:
- `VoiceType` (e.g. `GenericFemaleEvenToned`, `NPCFSarahMorgan`)
- `FormID`
- `Dialogue`
- `WEMPath` (game-relative path, e.g. `sound/voice/starfield.esm/.../xxxxxxxx.wem`)
- `Category` (`Menu`, `Combat`, `Hit`, `Vehicle`, `Oxygen`, `Cold`, `Heat`, `Loot`, `Throw`, `Power`)

When adding/changing lines:
1. find a suitable line (StarfieldVoiceTool is useful for searching/exporting)
2. update `voice_index.csv`
3. rebuild ESM/package (CI does this automatically)
4. if builder record layout changes, update/commit the lock file

Tip: StarfieldVoiceTool CLI can search by plugin/voice type/text and export WAVs for listening before mapping.

## Build

### GitHub Actions (recommended)
Workflow: `.github/workflows/build.yml`
- builds ESM (`dotnet`)
- compiles Papyrus (`PapyrusCompiler`)
- builds DLL (`xmake` + CommonLibSF)
- packages release zip

### Local ESM build
```powershell
dotnet run --project .\builder\SaySomethingBuilder.csproj -c Release -- .\out
```

### Local plugin build (requires MSVC + xmake + CommonLibSF setup)
```powershell
git clone --recurse-submodules https://github.com/libxse/commonlibsf.git plugin\external\commonlibsf
cd plugin
xmake f -p windows -a x64 -m release -y
xmake -y
```

## Important technical notes

- **Volume control:** percent slider is applied at runtime through a Wwise bus-volume queue message (Address Library-dependent runtime addresses). This is the only current runtime Address Library/REL-ID dependent part.
- **Lip sync:** current vendor lip movement is a Cassiopeia morph-flap MVP (not true FaceFX phoneme lip sync). Works only in `DialogueMenu`/`BarterMenu` context.
- **No CK-face-synced NPC playback:** lines are played as player/external barks.
- **Compatibility:** built for Starfield SFSE/CommonLibSF setup used by this repo; always test against your actual game version.

## Debugging

- Plugin log: `Documents\My Games\Starfield\SFSE\Logs\SaySomethingStarfield.log`
- Useful log lines: `volume bus ready=...`, `volume applied ...`, `Test voice: ...`, `playing ...`

## License

See `LICENSE`.
