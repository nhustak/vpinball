# Visual Pinball (Unofficial Fork)

[![latest release](https://img.shields.io/github/v/release/nhustak/vpinball)](https://github.com/nhustak/vpinball/releases/latest)
[![Fork Release](https://img.shields.io/github/actions/workflow/status/nhustak/vpinball/fork-release.yml?label=Fork%20Release)](https://github.com/nhustak/vpinball/actions/workflows/fork-release.yml)

*An open source pinball table editor and simulator.*

> **Note:** This is an unofficial fork of Visual Pinball (`nhustak/vpinball`), **not** the official repository. Visual Pinball was started by Randy Davis, open sourced in 2010, and is continued by the Visual Pinball development team at the official upstream repository: **[vpinball/vpinball](https://github.com/vpinball/vpinball)**.
>
> **Development Approach:** This fork is developed almost exclusively with AI, guided by 35 years of software engineering experience and deep proficiency in AI-assisted development. Because the upstream Visual Pinball team's policies around AI-assisted contributions make upstreaming impractical, the fixes and enhancements built here are maintained independently in this fork rather than submitted upstream.
>
> **Upstream Sync:** We actively monitor [vpinball/vpinball](https://github.com/vpinball/vpinball) and will consistently merge upstream fixes and improvements into this fork.

## Fork Features & Improvements

- **Remote Control (MCP):** a built-in [Model Context Protocol](https://modelcontextprotocol.io) server (localhost only by default, `http://127.0.0.1:47800/mcp`, plus a stdio bridge `VPinballX_BGFX64.exe -McpBridge`) lets an AI assistant on the cabinet PC list and audit tables, import downloads, search VPS, read logs and errors, change allow-listed settings, move, rename or delete tables, launch tables and take screenshots. See [docs/mcp.md](docs/mcp.md).
- **Full Keyboard Navigation for Setup & Settings:** 100% mouse-free cabinet configuration using Arrow keys, `Tab`/`Shift+Tab`, `Enter`/`Space`, `Escape`/`Backspace`, and `Ctrl+S` (`Cmd+S` on macOS) to save across the Startup Wizard, Frontend, and all Settings pages — with automatic initial focus, high-contrast focus rings, horizontal tab/footer button stepping, unsaved-changes / saved-confirmation visual indicators, and non-trapping Quick Filter search (`/` or `Ctrl+F`, exit via `Down`, `Enter`, or `Escape`).
- **Drag-and-Drop Multi-Monitor Window Positioning & Persistence:** Drag playfield, backglass, and DMD windows freely across monitors and automatically remember each window's monitor, position, and size across launches, plus an interactive drag-and-drop display layout preview and configurable **Frontend Display** setting under **Settings → Frontend Settings**.
- **Table Browser & Downloads Auto-Import:** **Table Browser (VPS)**, the first item of the Home / Frontend menu (or **F8**, the mappable *Open Table Browser* input action), opens a dedicated full-screen view that adapts to portrait cabinet screens and any DPI, fully usable with the keyboard alone or the cabinet buttons alone (flippers move, Start / Launch Ball select, Exit goes back, MagnaSaves jump by letter, an on-screen letter picker searches), that searches the [Virtual Pinball Spreadsheet](https://virtual-pinball-spreadsheet.web.app/) catalog (cached, works offline) with a VPX-only filter, top builders (VPW, Apophis, Tomate) ranked first, installed tables flagged and VPS screenshots; **Get it** shows a checklist of everything a table needs (table, ROM, backglass, PUP pack, alt sound / color), opens the missing download pages in your browser and shows a short "missing" notification (the tracked tables stay listed under *Downloads (n)*), while finished `.zip` / `.7z` / `.rar` / `.vpx` / `.directb2s` downloads are unpacked automatically (`.rar` with a built-in libarchive subset, falling back to an installed 7-Zip for solid RAR4 / multi-volume archives) into your table folder (ROMs into `pinmame/roms`, backglasses renamed to the table, packs into `pupvideos`, `pinmame/altsound` and `pinmame/altcolor`), configurable under **Table Browser Settings**. Download tracking survives a restart: downloads that finish while VPX is closed are imported on the next start, a small *Downloads (n)* status and menu entry show what is still tracked, and installs are atomic (staged, then renamed into place). A quit during an install asks first (*Wait*, *Quit after this file*, *Force quit*) instead of leaving a half-copied table.
- **Input routing:** exactly one layer owns the keys and cabinet buttons at a time (Table Browser, then settings / menus, then the frontend, then the game), and the press that opens or closes a layer never reaches the one below.
- **Auto-install updates on startup** (Settings > Updates, off by default): installs a newer release before a table is loaded and relaunches into it; skipped when offline, on GitHub errors or after 10 seconds, never with `-Play`, and a version that fails twice is not retried.
- **Frontend Button Actions:** under **Frontend Settings**, Start, Launch Ball, the MagnaSaves and the staged flippers each choose what they do on the table select screen: launch the table, open the table actions, open the menu, jump by letter, open the Table Browser, or nothing.
- **Multi-Folder Table Library Manager:** Dedicated **Table Folders** manager under **Settings → Table Folders** (also linked from **Settings → Frontend Settings** and embedded in the **Startup Wizard**) for managing multiple local and network (UNC) table directories (`\\server\share\...`) with asynchronous accessible/offline status checks, OS folder browsing, manual path entry, reordering, removal, full keyboard navigation, and automatic library rescans.
- **Streamlined Input Settings & Press-to-Jump Button Mapping:** Cleaner mapping rows without repetitive filler subtitles, tighter horizontal spacing with alternating row striping on wide/ultrawide/8K displays, a **Quick Filter** search bar for actions and inputs, and **Press-to-Jump** on device mapping pages — pressing any physical button on a controller or encoder immediately focuses, scrolls to, and briefly highlights that button's row (ignoring pre-held buttons, analog axis jitter, and keyboard navigation keys), with a live held-button readout and automatic chatter detection/suppression so a noisy or stuck switch pauses auto-jump for itself without disrupting other buttons.
- **Dedicated Error Log & Recent Failures Viewer:** Rolling `errors.log` with `[Table: <name>]` context, mirrored notification errors, and an in-app **Recent Failures** viewer under **Settings → Logging Settings**.
- **Unattended CLI Smoke Testing & Screenshots:** `-Unattended` (`-NoDialogs`), `-SmokeTest <seconds>`, and `-Screenshot "<out.png>"` flags for automated table testing without blocking modal dialogs or first-run overlays.
- **AI Table Telemetry & Scripted Test Playback** — Structured JSONL session recording (`-RecordTelemetry <path.jsonl>`, `-TelemetryHz <1-120>`, `-TelemetrySummary <path.json>`) with line-by-line flushing, playfield element catalogs, sampled ball/flipper frames, hit/error events, and automatic `stuck_ball` / `out_of_bounds` anomaly detection, paired with deterministic JSON input & QA probe playback (`-TestScript <path.json>`) supporting virtual controls (`credit`, `start`, `plunger`, flippers, magna saves, nudges), `spawn_ball` test shots, `destroy_balls`, and `screenshot` actions.
- **Single-Instance Enforcement:** Prevents duplicate copies of Visual Pinball X from running simultaneously by focusing and restoring the existing VPX window on re-launch, with `-AllowMultipleInstances` opt-in for isolated testing.
- **Foreground-Only Windows Key Hook:** Restricts VPX's `WH_KEYBOARD_LL` Windows key suppression to active foreground table gameplay so `Win` keys are never stolen when another application is in the foreground, in the frontend browser, or while the in-game UI is open.
- **Leak-Free In-Game UI & Live Editor Input Gating:** Keeps gameplay input gated through the entire ~0.5 s menu close animation, drops unmatched releases of buttons that closed the menu or were bound during capture, emits clean synthetic releases for buttons held when the UI opens, suppresses plugin action broadcasts while gated, blocks controller/cabinet presses in the Live Editor, ignores `Pause` while the menu is active, and suspends plunger/nudge sensors during the loading screen.
- **Easy Version Visibility:** Displays the exact fork release version (`VP_FORK_RELEASE_TAG` or local `dev` revision/SHA) on Desktop/Start Menu shortcut tooltips, Windows `.exe` file properties, taskbar window titles, a lightweight Windows system tray icon with right-click version/copy/focus/exit menu, and a subtle in-app header badge.
- **Windows x64 BGFX Installer & Portable Releases:** Self-contained `Setup.exe` (per-user by default with all-users option, preserves existing configs and tables on upgrade) and portable `.zip` packages with bundled MSVC x64 runtime DLLs and `SHA256SUMS.txt` published on [GitHub Releases](https://github.com/nhustak/vpinball/releases/latest) — ready to run on clean Windows machines without installing Visual Studio or a separate VC++ Redistributable.

See [CHANGELOG.md](CHANGELOG.md) for the changes in each release.

## Download & Install (Windows x64 BGFX)

Download the latest fork release from [GitHub Releases](https://github.com/nhustak/vpinball/releases/latest):

- **Windows Installer (`VPinballX-BGFX-<version>-win-x64-Setup.exe`)** — recommended for most users. Installs `VPinballX_BGFX64.exe` along with its runtime DLLs, `plugins/`, `assets/`, `scripts/`, and `docs/`. Defaults to a per-user install (no admin/UAC required) with an option to install for all users, creates Start Menu and optional Desktop shortcuts, preserves existing user configs (`VPinballX.ini`) and tables on upgrade, and registers a standard Windows Add/Remove Programs uninstaller.
- **Portable ZIP (`VPinballX-BGFX-<version>-win-x64-portable.zip`)** — self-contained archive. Extract anywhere and run `VPinballX_BGFX64.exe` directly.
- **`SHA256SUMS.txt`** — SHA-256 checksums for verifying the downloads.

Official upstream releases are available on the [upstream releases page](https://github.com/vpinball/vpinball/releases).

## Build & Packaging Changes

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

### Parallel BGFX shader build race fix (`src/shaders/bgfx/shaders.cmake`)

**What:** BGFX shader generation now takes a per-group `file(LOCK ...)` guard, writes to unique per-process temporary output files, and renames them into place atomically.

**Why:** With parallel MSBuild builds (`/m`), several projects (`vpx`, `vpx-standalone`, `vpx-test`) generate the same shaders at the same time. They could collide on shader file renames or clobber generated headers such as `bgfx_basic.h`, which caused intermittent build failures.

### Visual Studio solution generator cleanup (`make/create_vs_solution.bat`)

**What:** Removed the stale `plugin-pinup-events.vcxproj` copy/patch entries, and added an optional Visual Studio version argument (`2019`, `2022` or `2026`), e.g. `make\create_vs_solution.bat 2026`. The interactive prompt is kept when no argument is given.

**Why:** `plugin-pinup-events.vcxproj` no longer exists in the tree, so the old entries were dead code. The version argument lets scripts regenerate the solution without waiting for keyboard input.

### Cutting a new release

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
