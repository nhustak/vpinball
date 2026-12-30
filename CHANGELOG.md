# Changelog

Changes made in this fork (Visual Pinball X, Windows x64 BGFX builds). Upstream changes are not listed: each upstream merge is a single "Updated to upstream vpinball" line. Release downloads are on the [GitHub Releases page](https://github.com/nhustak/vpinball/releases).

The release workflow (`.github/workflows/fork-release.yml`) uses the section of the version being released as its release notes, so add a section here before cutting a release.

## [v10.9.0-nh.22] - 2026-12-30
- Updated to upstream vpinball 10.9.0 RC5+ (f860b25b).

### Added
- **Table Browser - Get it:** one button gets everything a table needs. Each table version shows a checklist built from its VPS entries: the table, its ROM (matched to the table where VPS links them), the backglass (the full-DMD / most recent one first), and the optional PUP pack, alt sound, alt color, sound, wheel and media packs, each marked required or optional.
  - Installed pieces are detected on disk: the ROM in the roms folder, a `.directb2s` next to the table, PUP packs in the PUP videos folder, alt sound / alt color folders (including the folders configured in the PinMAME, AltSound, Serum and PUP plugins). Pieces shipped inside the table download ("incl. B2S / ROM / PuP") are marked as included.
  - **Get it** (or right flipper / Enter) opens the download page of every missing required piece, **Get it + extras** also opens the missing optional packs, and each item has its own **Open** button. The table is then tracked: the Downloads auto-import checks the items off as they arrive, a persistent "Missing: ROM xyz" notification stays up until the table is complete, then a "ready to play" notification is shown.
  - Packs are routed automatically: PUP packs to `pupvideos/<pack>` (next to the table, or the configured PUP folder), alt sound to `pinmame/altsound/<rom>`, alt color (Serum / Pin2DMD) to `pinmame/altcolor/<rom>`, next to an already installed table when there is one.
- **Backglass naming:** downloaded backglasses are imported as `<table name>.directb2s` next to the `.vpx` (renamed to match the table file so B2S picks them up).
- **Screenshots:** the game details show the VPS images of the table version, the game and its backglass, downloaded in the background and cached in the catalog cache folder (`img`), with a placeholder while loading and no error when an image is missing or offline.
- **.7z archives** are now unpacked by the auto-import (table archives, PUP / alt sound / alt color packs) with the public domain LZMA SDK decoder (LZMA, LZMA2, PPMd, BCJ filters). `.rar` archives still need manual extraction (a notification says so).
- **Table Browser Settings:** PUP Packs Folder (empty: `pupvideos` next to each table) and Show Screenshots.
- Unit tests for the checklist building, ROM / backglass / pack selection, installed-piece detection, completeness, pack detection and routing, backglass renaming, screenshot cache keys and paths, and 7z extraction (LZMA, LZMA2 and PPMd archives).

### Fixed
- Table Browser: ROM set names are read from the VPS ROM entries' version field, so ROM zips of picked games are recognized again.

## [v10.9.0-nh.21] - 2026-12-30
- Updated to upstream vpinball 10.9.0 RC5+ (f75db2f4).

### Added
- **Table Browser (VPS):** an in-app browser for the [Virtual Pinball Spreadsheet](https://virtual-pinball-spreadsheet.web.app/) catalog, opened from the Home / Frontend menu (**Table Browser (VPS)**).
  - Search by name, manufacturer or year, a **VPX only** filter (on by default) and a **Hide installed** filter.
  - Each game lists its table versions with the top builders first (VPW, then Apophis, then Tomate, then everyone else by most recent update; MODs after the originals, broken links last), plus its backglass (B2S) and ROM links.
  - Games already in the table library are flagged (**IN LIBRARY**).
  - **Download** opens the version's VPUniverse / VPForums page in the default browser (those sites require a login). Cabinet buttons work too: flippers move through the list, right flipper / Enter opens the best version.
  - The catalog (`db/vpsdb.json` from the vps-db repository) is cached in the preferences folder, refreshed only when its `lastUpdated.json` stamp changes (checked at most every 6 hours, or with **Refresh**), and works offline from the cache.
- **Downloads auto-import:** finished downloads in the Downloads folder are imported automatically, with progress and result notifications.
  - `.zip` table archives are unpacked: `.vpx`, `.directb2s`, `.ini` and `.vbs` files go into a table folder named after the game picked in the browser; ROM zips go to the PinMAME roms folder (by default `pinmame/roms` next to the table, the VPX layout). Loose `.vpx` / `.directb2s` downloads and ROM set zips of picked games are imported too.
  - Archive paths are checked against path traversal ("zip-slip"), files are written atomically, and existing files are never overwritten (identical files are skipped, changed ones are kept side by side as `name (2).ext`).
  - `.rar` / `.7z` archives are detected but not extracted yet (manual extraction).
- **Table Browser Settings** page: Auto-Import Downloads (on/off), Downloads Folder, Import Table Folder, ROMs Folder and Catalog Cache Folder (`[TableBrowser]` section of `VPinballX.ini`; empty values use the defaults).
- Unit tests for the catalog parsing, ranking, filtering, library matching, cache freshness, download classification, routing, zip-slip protection and duplicate handling.

### Changed
- Release notes are now taken from this changelog instead of GitHub's auto-generated commit/PR list.

## [v10.9.0-nh.20] - 2026-12-29
- Updated to upstream vpinball 3c0fa80d.

## [v10.9.0-nh.19] - 2026-12-28
- Updated to upstream vpinball 8e216d8c.

## [v10.9.0-nh.18] - 2026-12-27
### Added
- Auto-updater: a blocking full-screen install screen appears as soon as **Install** is chosen (stage text, spinner, download progress in MB and percent, checksum verification, installer launch), rotation-aware for cabinet screens.
- All buttons are locked while the update downloads, verifies and launches, duplicate install requests are ignored, and failures show a **Retry / Close** screen.

## [v10.9.0-nh.17] - 2026-12-27
- Updated to upstream vpinball 095a1844.

## [v10.9.0-nh.16] - 2026-12-26
- Updated to upstream vpinball e1e5aeae.

## [v10.9.0-nh.15] - 2026-12-25
- Updated to upstream vpinball 60138bc7.

## [v10.9.0-nh.14] - 2026-12-23
- Updated to upstream vpinball 001ea6b4.
### Fixed
- Release builds: third-party dependency downloads now fail on HTTP errors, verify archives and retry, instead of continuing with a bad download.

## [v10.9.0-nh.13] - 2026-12-21
### Added
- In-Game UI: **Ctrl+S** saves the current settings page, with unsaved / saved indicators.
- Live button chatter detection: a button that keeps firing on its own (stuck or bouncing switch) is muted automatically so it no longer steals UI focus.

## [v10.9.0-nh.12] - 2026-12-21
- Updated to upstream vpinball 53174468.

## [v10.9.0-nh.11] - 2026-12-20
### Fixed
- Press-to-jump focus on the input device mapping pages no longer bounces the scroll position back.

## [v10.9.0-nh.10] - 2026-12-20
### Added
- Press-to-jump: pressing a cabinet button on an input device mapping page focuses its mapping row.
### Fixed
- Closed the five paths through which In-Game UI and Live Editor input leaked into gameplay.

## v10.9.0-nh.9
- Not released (version number skipped).

## [v10.9.0-nh.8] - 2026-12-20
### Added
- In-Game UI: **Tab** / **Shift+Tab** switch the top category tabs.

## [v10.9.0-nh.7] - 2026-12-20
### Fixed
- The low-level Windows key hook is only active during foreground gameplay, so the Windows key works normally in menus and other apps.

## [v10.9.0-nh.6] - 2026-12-20
### Added
- Table telemetry recording, scripted test playback and anomaly detection for automated table testing.
- Full keyboard navigation for the Startup Wizard, Frontend and Settings.
- Single-instance startup: launching VPX again focuses the running window.
- The fork release version is shown on shortcuts, the executable properties, the taskbar, a tray icon and in the in-app UI.
- **Table Folders**: a multi-folder table library manager with local and network (UNC) folders.
### Fixed
- Tray icon build fix (wide `IDI_APPLICATION` resource).

## [v10.9.0-nh.5] - 2026-12-20
### Added
- Auto-updater: checks GitHub Releases for new fork versions, with an **Updates** page in the In-Game UI (check, install, skip a version, install mode).
- Windows packages bundle the MSVC x64 runtime DLLs.
### Changed
- README reduced to fork-specific content.

## [v10.9.0-nh.4] - 2026-12-20
### Added
- Unattended smoke-test command line flags (`-Unattended`, `-SmokeTest`, `-Screenshot`) and table error logging.
- Input settings quick filter.
### Changed
- Input settings: tighter rows, filler subtitle removed.

## [v10.9.0-nh.3] - 2026-12-20
### Added
- Failure logging: errors go to a dedicated `errors.log`, error notifications are mirrored to the log, and a **Recent Failures** viewer is available in the app.
- Window screen and position are saved automatically across monitors; configurable Frontend display.

## [v10.9.0-nh.2] - 2026-12-20
### Added
- Cabinet usability: flipper navigation on the table select screen, staged flippers / MagnaSave launch the selected table, both flippers open the settings, multi-binding of inputs, and a more opaque settings screen.
### Fixed
- Installer: numeric `VersionInfoProductVersion`.

## [v10.9.0-nh.1] - 2026-12-19
- Based on upstream vpinball 10.9.0 (7c3934a2).
### Added
- Quick-select windowed resolution presets in Display Settings and the Startup Wizard.
- Drag-and-drop display layout preview in Display Settings and the Startup Wizard.
- GitHub Releases workflow producing a Windows x64 BGFX installer, portable zip and SHA-256 checksums.
- Repeatable Windows BGFX build script (`make/build_win_bgfx.ps1`).
### Fixed
- Parallel BGFX shader build race; Visual Studio solution generator cleanup.
