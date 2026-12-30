# AGENTS.md

## Project
- Repo: `SaySomethingStarfield` (Starfield SFSE voice-reaction mod).
- Main parts: `builder/` (C# .NET 10 / Mutagen BuildKit ESM builder), `plugin/` (C++23 SFSE plugin, xmake/CommonLibSF), `papyrus/` (`.psc` source + compiled `.pex`).

## Build / package
- CI builds on GitHub Actions (`.github/workflows/build.yml`): builds ESM, builds DLL, packages zip.
- Local ESM build (works on this machine):
  - `dotnet` runtime is installed, but SDK may be missing. Portable SDK used before:
  - `C:\Users\Jakub\AppData\Local\Temp\opencode\dotnet-sdk\dotnet.exe run --project .\builder\SaySomethingBuilder.csproj -c Release -- .\out_test`
- Builder lock file: `builder/SaySomethingStarfield.ids.lock.json` (keep stable; CI fails when new records are missing).
- Papyrus compiler (local): `C:\Program Files (x86)\Steam\steamapps\common\Starfield\Tools\Papyrus Compiler\PapyrusCompiler.exe`
  - Imports used before: `C:\Users\Jakub\AppData\Local\Temp\opencode\ssf-papyrus-import` (+ Cassiopeia source when needed).
- Plugin local build requires MSVC + xmake + CommonLibSF; VS Build Tools/xmake were partially installed on this machine but local DLL build may need environment setup.

## Useful Windows tools available
- Git: `C:\Program Files\Git\cmd\git.exe`
- GitHub CLI: `C:\Program Files\GitHub CLI\gh.exe`
- Python launcher: `C:\Users\Jakub\AppData\Local\Microsoft\WindowsApps\python.exe`
- .NET runtime: `C:\Program Files\dotnet\dotnet.exe` (SDK may be absent; portable SDK in temp)
- CMake: `C:\Program Files\CMake\bin\cmake.exe`
- ripgrep: `C:\Users\Jakub\.cache\opencode\bin\ripgrep\16.0.0-c9521cf41b313869\rg.exe`
- 7-Zip: `C:\Program Files\7-Zip\7z.exe`
- tar: `C:\WINDOWS\system32\tar.exe`
- Node/npm: `C:\Program Files\nodejs\node.exe`, `C:\Program Files\nodejs\npm.ps1`
- PowerShell: `C:\WINDOWS\System32\WindowsPowerShell\v1.0\powershell.exe`
- xmake (installed): `C:\Program Files\xmake\xmake.exe` (may not be in PATH in every shell)
- vgmstream-cli: `C:\Users\Jakub\Downloads\Starfield-BA2-Manager-Windows-x64 (8)\vgmstream-cli.exe`
- ffmpeg zip downloaded: `D:\ffmpeg.zip` (not extracted unless needed)

## Game/mod paths (local)
- MO2 mod install target: `C:\Modlists\GTS\mods\SaySomethingStarfield`
- Game logs: `C:\Users\Jakub\Documents\My Games\Starfield\SFSE\Logs\SaySomethingStarfield.log`
- Stock game data (MO2): `C:\Modlists\GTS\Stock Game\Data\`

## Notes
- Prefer CI for DLL builds unless local MSVC/xmake/CommonLibSF environment is confirmed.
- When changing `builder/Program.cs` records, rebuild builder and commit updated `builder/SaySomethingStarfield.ids.lock.json`.
- When changing `papyrus/SSF_OptionsQuestScript.psc`, recompile and commit `papyrus/SSF_OptionsQuestScript.pex`.
- Miniconda: C:\Users\Jakub\miniconda3 (conda envs available; no obvious mingw/gcc binaries found in quick scan)

## Voice lines (StarfieldVoiceTool)

Repo / local source: `D:\StarfieldVoiceTool` (Sonic1SVK fork). Use it to search vanilla/mod voice lines and map them into `voice_index.csv`.

### CLI (recommended for quick lookup)
From `D:\StarfieldVoiceTool` (needs .NET SDK; temp SDK: `C:\Users\Jakub\AppData\Local\Temp\opencode\dotnet-sdk\dotnet.exe`):

```powershell
# list/search voices in MO2 profile (resolves MO2 profile, plugins.txt, archives)
$env:DOTNET_ROOT='C:\Users\Jakub\AppData\Local\Temp\opencode\dotnet-sdk'
$env:PATH="$env:DOTNET_ROOT;$env:PATH"
dotnet run --project StarfieldVT.Export/StarfieldVT.Export.csproj -c Release -p:NuGetAudit=false -- `
  voices --list --game "C:\Modlists\GTS" --plugin Starfield.esm --search "supernova"

# export matching lines as WAV (for listening/checking)
dotnet run --project StarfieldVT.Export/StarfieldVT.Export.csproj -c Release -p:NuGetAudit=false -- `
  voices --out "D:\svt-export" --game "C:\Modlists\GTS" --plugin Starfield.esm --search "supernova"
```

Useful filters:
- `--plugin Starfield.esm` (or mod plugin name)
- `--voice-type NPCMSarahMorgan`
- `--search "text"` (same as GUI search)
- `--list` = dry run (no WAV export)

### GUI
- `D:\StarfieldVoiceTool\StarfieldVT` (build/run via dotnet) or latest built artifact from GitHub Actions.
- Set game path to MO2 profile/root (`C:\Modlists\GTS`) so it resolves plugins/load order.
- Use search box / plugin / voice type filters, then export selected lines.

### Mapping into SaySomething
- Pick stable, short, in-character lines (no quest-specific spoilers where possible).
- Add row to `voice_index.csv` with: `VoiceType,FormID,Dialogue,WEMPath,Category`.
- Categories used by runtime: `Menu`, `Combat`, `Hit`, `Vehicle`, `Oxygen`, `Cold`, `Heat`, `Loot`, `Throw`, `Power`.
- `WEMPath` must be game-relative path (e.g. `sound/voice/starfield.esm/.../xxxxxxxx.wem`).
- After CSV changes: rebuild ESM/package (builder reads `voice_index.csv`) and keep lock in sync.
