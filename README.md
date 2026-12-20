# Visual Pinball

[![latest release](https://img.shields.io/github/v/release/nhustak/vpinball)](https://github.com/nhustak/vpinball/releases/latest)
[![Fork Release](https://github.com/nhustak/vpinball/actions/workflows/fork-release.yml/badge.svg)](https://github.com/nhustak/vpinball/actions/workflows/fork-release.yml)

*An open source pinball table editor and simulator.*

This project was started by Randy Davis, open sourced in 2010 and continued by the Visual Pinball development team. This is the official repository.

## Fork Changes (nhustak/vpinball)

This is Nick Hustak's fork of Visual Pinball. The changes below were made on top of upstream to get reliable local Windows BGFX builds and clean GitHub Releases.

### Download & Install (Windows x64 BGFX)

Download the latest release from [GitHub Releases](https://github.com/nhustak/vpinball/releases/latest):

- **Windows Installer (`VPinballX-BGFX-<version>-win-x64-Setup.exe`)** — recommended for most users. Installs `VPinballX_BGFX64.exe` along with its runtime DLLs, `plugins/`, `assets/`, `scripts/`, and `docs/`. Defaults to a per-user install (no admin/UAC required) with an option to install for all users, creates Start Menu and optional Desktop shortcuts, preserves existing user configs (`VPinballX.ini`) and tables on upgrade, and registers a standard Windows Add/Remove Programs uninstaller.
- **Portable ZIP (`VPinballX-BGFX-<version>-win-x64-portable.zip`)** — self-contained archive. Extract anywhere and run `VPinballX_BGFX64.exe` directly.
- **`SHA256SUMS.txt`** — SHA-256 checksums for verifying the downloads.

#### Cutting a new release

Releases are built and published by the **Fork Release** workflow (`.github/workflows/fork-release.yml`) on Windows x64 (`Release_BGFX`):

1. **Tag push:** create and push a `v*` tag:

   ```bash
   git tag v10.9.0-nh.1
   git push origin v10.9.0-nh.1
   ```

2. **Manual UI trigger:** open **Actions → Fork Release → Run workflow**, enter a version/tag (e.g. `v10.9.0-nh.1`), optionally check **prerelease**, or uncheck **create_release** for a dry-run artifact build without publishing a GitHub Release.

To package a local Windows build into the same portable `.zip`, Inno Setup installer `.exe`, and `SHA256SUMS.txt`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File make\package_win_bgfx.ps1 -Version 10.9.0-nh.1
```

### Parallel BGFX shader build race fix (`src/shaders/bgfx/shaders.cmake`)

**What:** BGFX shader generation now takes a per-group `file(LOCK ...)` guard, writes to unique per-process temporary output files, and renames them into place atomically.

**Why:** With parallel MSBuild builds (`/m`), several projects (vpx, vpx-standalone, vpx-test) generate the same shaders at the same time. They could collide on shader file renames or clobber generated headers such as `bgfx_basic.h`, which caused intermittent build failures.

### Visual Studio solution generator cleanup (`make/create_vs_solution.bat`)

**What:** Removed the stale `plugin-pinup-events.vcxproj` copy/patch entries, and added an optional Visual Studio version argument (`2019`, `2022` or `2026`), e.g. `make\create_vs_solution.bat 2026`. The interactive prompt is kept when no argument is given.

**Why:** `plugin-pinup-events.vcxproj` no longer exists in the tree, so the old entries were dead code. The version argument lets scripts regenerate the solution without waiting for keyboard input.

### Repeatable Windows BGFX build script (`make/build_win_bgfx.ps1`)

**What:** A PowerShell helper that checks for the prebuilt third-party libraries and `shaderc.exe`, generates the Visual Studio solution when needed, and builds `vpx.vcxproj` (`Release_BGFX|x64` by default) with `/m /nr:false`. `-RegenerateSolution` regenerates the solution before building.

**Why:**
- Building `vpx.vcxproj` directly with `/nr:false` keeps MSBuild worker nodes from lingering after the build and avoids building or launching the test projects (`vpx-test`) during a build.
- `vswhere` discovery of MSBuild and CMake now searches all installs (`-all`) and looks for the MSBuild/CMake components, instead of taking `-latest`. With `-latest -products *`, `vswhere` could return another VS-based product such as SQL Server Management Studio 22 instead of Visual Studio, so the bundled CMake was not found and the shader build failed.

Usage (from the repository root):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File make\build_win_bgfx.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File make\build_win_bgfx.ps1 -RegenerateSolution
```

The Release BGFX x64 binary is written to `.build\bin\vpx\Release_BGFX-x64\VPinballX_BGFX64.exe`.

## Fork Features & Improvements

- **AI Table Telemetry & Scripted Test Playback** — Structured JSONL session recording (`-RecordTelemetry <path.jsonl>`, `-TelemetryHz <1-120>`, `-TelemetrySummary <path.json>`) with line-by-line flushing, playfield element catalogs, sampled ball/flipper frames, hit/error events, and automatic `stuck_ball` / `out_of_bounds` anomaly detection, paired with deterministic JSON input & QA probe playback (`-TestScript <path.json>`) supporting virtual controls (`credit`, `start`, `plunger`, flippers, magna saves, nudges), `spawn_ball` test shots, `destroy_balls`, and `screenshot` actions.

## Features

- Simulates pinball table physics and renders the table via [bgfx](https://bkaradzic.github.io/bgfx/overview.html) (Vulkan, Metal, DirectX 11/12, OpenGL/ES, WebGPU) (legacy DirectX 9 and OpenGL builds are working, but deprecated)
- Editor to (re-)create any kind of pinball table: old Windows UI editor, or new realtime live editor within the rendered viewport itself (via imgui)
- Built-in frontend to browse and launch tables (table wheel, medias, filters, jukebox mode, themes) for cabinet, desktop, touch and VR setups
- Table logic (and game rules) can be controlled via Visual Basic Script
- Over 1100 real/unique pinball machines from ~100 manufacturers, plus over 700 original creations were rebuilt/designed using the Visual Pinball X editor (over 3500 if one counts all released tables, incl. MODs and different variants), and even more when including its predecessor versions (Visual Pinball 9.X)
- Emulation of real pinball machines via [PinMAME](https://github.com/vpinball/pinmame) is possible via Visual Basic Script (Visual PinMAME), or via the libPinMAME-API/plugin
- Supports configurable camera views (e.g. to allow for correct display in virtual pinball cabinets)
- Support for Tablet/Touch input, Joypads, or specialized pinball controllers
- Support for Stereo3D output
- Support for Head tracking via the BAM plugin
- Support for VR/XR HMD rendering (including [PUP](https://www.nailbuster.com/wikipinup), [B2S](https://github.com/vpinball/b2s-backglass) backglass and DMD output support)
- Support for WCG/HDR rendering (for now only via the BGFX (D3D11/12) build)
- Multithreaded engine that decouples rendering from gameplay for low and stable input latency (incl. Variable Refresh Rate display support)
- Support for Windows (x64/x86 and experimental arm64), Linux (x64/arm, incl. RaspberryPi and RK3588), macOS, iOS/iPadOS, Android, Meta Quest and web browsers (WebAssembly) (the iOS and Android builds are also available via the respective app stores for free)
- Plugin system to drive/fuel all kinds of displays (DMD, backglass, etc), add custom/dynamically-changed content (PUP, Serum, FlexDMD, etc), direct output framework (DOF), alternative sound packages (altSound), sensors, and much more

## Download

All releases are available on the [releases page](https://github.com/vpinball/vpinball/releases).

## Documentation

Guides and references are listed in the [documentation index](docs/README.md).

An [unofficial wiki](https://github.com/dekay/vpinball-wiki) is currently being developed. Community contributions, suggestions, and help are welcome to improve the resource for all users.

## How to build

Build instructions are available in the [make directory README](make/README.md).

## Participate

Read through our [contribution](CONTRIBUTING.md) rules carefully before opening PRs, please.
