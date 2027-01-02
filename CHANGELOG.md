# Changelog

Changes made in this fork (Visual Pinball X, Windows x64 BGFX builds). Upstream changes are not listed: each upstream merge is a single "Updated to upstream vpinball" line. Release downloads are on the [GitHub Releases page](https://github.com/nhustak/vpinball/releases).

The release workflow (`.github/workflows/fork-release.yml`) uses the section of the version being released as its release notes, so add a section here before cutting a release.

## [v10.9.0-nh.54] - 2027-01-02
- Updated to upstream vpinball 10.9.0 RC6 (9212b2d).

## [v10.9.0-nh.53] - 2027-01-01

### Fixed
- **Aliens (Original 2020) PUP pack is installed and audited correctly.** The Aliens PUP archive keeps screens.pup only inside alienspupver/PuP-Pack_Options/<option>/, not at the pack root. The importer recognised a PUP pack by screens.pup and took the folder holding it as the pack, so it installed only one option's three .pup files as pupvideos/Option4-2screenDMDonBG, without the videos, and the audit then reported "PUP pack not installed" because pupvideos/alienspupver did not exist. Later imports of the same download were skipped as already imported. Now a screens.pup inside PuP-Pack_Options belongs to the folder above PuP-Pack_Options, so the whole pack is installed as pupvideos/<pack folder>. Wrapper folders and case differences are handled, and the pack is installed under the name the table script uses (cPuPPack) when that differs from the archive folder name.
- **No false "Missing ROM alienspupver" for Aliens.** The table script starts PinMAME with cGameName = "alienspupver", which is a PinMAME alias for the real ROM set sorcr_l1 (the pack instructions say to add alienspupver,sorcr_l1 to VPMAlias.txt). The audit looked for alienspupver.zip and marked the table broken although sorcr_l1.zip is installed. When the ROM the script asks for is missing and it is the same name as the script's PUP pack (cPuPPack), the audit now reads VPMAlias.txt next to each ROM folder and accepts the alias target when that ROM is installed. If the alias file does not contain the entry (as on the cabinet), it accepts a ROM set that the script itself names with Controller.Games("<rom>") when that set is installed. The note says which ROM was found and that the requested name is the alias / PUP pack name. If neither is installed, the table is still reported as missing its ROM. The audit does not write VPMAlias.txt.
- **PUP pack check uses the pack name from the script.** The audit looks for pupvideos/<cPuPPack> when the script sets cPuPPack, otherwise pupvideos/<ROM name> as before, in the table's pupvideos folder and in the configured PUP / PinUP folders.
- **Repair of packs imported into the wrong folder.** At Table Browser startup, and after an import, a table whose script sets cPuPPack is checked. If pupvideos/<pack> is missing or holds only .pup files, the pack is restored from the downloaded archive (the one being imported, the download recorded in the table's .source.json, or an archive left in the table folder): the pack contents are copied into pupvideos/<pack>, and when the pack has no screens.pup at its root, the .pup files of the option that was installed before (or of the only option) are copied to the pack root. If the archive is gone, the .pup files of the misplaced Option* folder are copied under the pack name and the log says the videos could not be restored. Existing files are never overwritten and nothing is deleted; each repair is written to vpinball.log. A pack installed in a configured PUP videos folder is repaired there.
- Unit tests: reading cPuPPack (including commented lines), the Aliens archive layout with the pack root above PuP-Pack_Options, wrapper folders and case differences, options at the archive root, packs with screens.pup at the root unchanged, the alias in VPMAlias.txt, the Games("sorcr_l1") fallback, a missing alias target still broken, a normal ROM table unchanged, the PUP check under the cPuPPack name and in a configured global folder, restoring the misplaced option folder from the archive with option 4 promoted, a second run doing nothing and not overwriting, the archive missing, tables without cPuPPack, a correctly installed pack, a configured PUP videos folder, and a fresh install with several options.

## [v10.9.0-nh.52] - 2026-12-31

### Added
- **Broken folder in Collections.** The Collections home now has a Broken folder listing every table the health audit marks broken: unignored errors such as a missing ROM, a missing script, a damaged table file, or a folder that has a backglass or ROM but no .vpx. Broken tables are kept out of every other collection (Favorites, Recently / Most Played, New Downloads, All Tables, the table folders and their groups such as TV, By Manufacturer / Decade / Era, Utility) and out of the classic wheel, including its jukebox / attract mode, and the counts follow. The "needs attention" list now only holds tables with warnings. A table comes back to its normal place on its own once it is fixed (the next audit passes) or its issues are ignored. The Broken folder is always shown, even when empty ("No broken tables"), and sits just before the Utility collection. The details panel shows why a table is broken, as before. The Table Browser still lists broken tables with their badge. Nothing is moved on disk.
- **Setting "Broken Tables Folder"** (Frontend settings, Frontend/BrokenTablesFolder), on by default. Turn it off to keep broken tables in every collection, as before.
- The Broken folder uses the cached background audit results, so nothing slow runs on the main thread. It works with the keyboard, the cabinet buttons and the mouse like the other folders.
- Unit tests: Broken membership (missing ROM, broken utility table, incomplete folder), exclusion from every other collection and the counts, warnings not counted as broken, a broken table's folder not becoming an empty group, the empty Broken folder, the setting off, ignoring one issue / all issues / unignoring, and a fixed table coming back.

## [v10.9.0-nh.51] - 2026-12-31

### Fixed
- **Keys and cabinet buttons work when VPX is started from the Stream Deck launcher.** The Stream Deck "Open" button starts VPinballX_BGFX64.exe from StreamDeck.exe, which runs in the background (--runinbk). Windows only lets a new window come to the foreground when the program that started it is in the foreground, so VPX opened without keyboard focus. Keyboard input goes to the window in front, and SDL also drops joystick / cabinet controller input while VPX is in the background, so nothing responded until VPX was clicked. Starting it from the desktop shortcut worked because Explorer is in front when it starts VPX. Now, after its window is shown, VPX checks whether it is really the foreground window. If not, it claims the foreground and keyboard focus (attaches to the foreground thread's input, raises the window, SetForegroundWindow, SetFocus, and a brief topmost toggle), and retries on a schedule for about 6 seconds. This applies to the frontend and to a table started directly.
- **Obvious notice when VPX doesn't have keyboard focus.** While the collection screen is shown and no VPX window is in front, a large solid red panel in the middle of the screen says "VPX doesn't have keyboard focus" and "Click this window to use the keys and cabinet buttons". It goes away as soon as VPX is in front again. It is not shown while VPX is still claiming the foreground at startup, while one of VPX's own windows (such as the update prompt) is in front, or while the window is minimized.
- **Startup logging for diagnosis.** vpinball.log now records the command line, the working directory, which process owns the foreground window at startup, and each focus attempt with its result.
- The Stream Deck action, the desktop shortcut and VPX settings are unchanged. The Stream Deck button and the shortcut start the same exe with no arguments, and every start loads the same VPinballX.ini. Neither VPX nor Stream Deck runs elevated.
- Unit tests: the retry schedule and its limits, stopping at the first success, giving up after the last attempt, a repeated Begin, a clock going backwards, when the notice is shown or hidden (not on the frontend, startup still in progress, VPX in front, hidden or minimized window, delay), and the notice and log wording.

## [v10.9.0-nh.50] - 2026-12-31

### Fixed
- **Big Trouble in Little China (Original 2022) shows as installed in the Table Browser again.** The Table Browser decides whether a catalog game is installed from the names of the installed table files. Since nh.42 the startup merge keeps the 1.7 table in the folder "Big Trouble in Little China (Original 2022)", as "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx". Before the merge, that folder held only the backglass, so it counted as an incomplete table folder and was matched by its folder name, which gave the amber INCOMPLETE badge. Once the .vpx was moved in, the folder was no longer incomplete, and the only name left was the file name "Big Trouble 1.7-DOF-nFozzy-Scorbit", which doesn't start with "Big Trouble in Little China". So the game showed no INSTALLED badge and wasn't tracked as installed, even though the table, backglass and PUP pack are all in the folder. Now an installed table is also matched by the name of the folder it is in, and by the VPS game id recorded in its source file (.source.json) when it has one. The folder name keeps the years apart: the 2022 folder matches only the 2022 game, not the 2020 or 2026 one. A table lying directly in the tables folder doesn't take that folder's name. Nothing on disk or in the settings is changed.
- Unit tests: the Big Trouble layout on the NAS after the merge (file name, folder name, source file with the VPS id), the folder name alone without a source file, the VPS id alone when neither name carries the title, the 2020 and 2026 games not matched by the 2022 folder, a table directly in the tables folder, a broken or missing source file, and the old behaviour that missed it.
## [v10.9.0-nh.49] - 2026-12-31

### Added
- **Table Browser: "Hide originals" filter.** A toggle next to the other quick filters hides fan-made original tables and keeps recreations of real machines. It uses the Virtual Pinball Spreadsheet metadata (manufacturer or type "Original", or the game's original flag), never the table's name. It combines with the search, VPX only, Hide installed, Downloads and the Installed / Incomplete / Not installed filters. Works with the keyboard, the cabinet buttons and the mouse, flashes when pressed and shows the new state and the number of games right away. Off by default, and kept while VPX runs like the other quick filters. "Find in Table Browser" clears it, as it does the other filters, so the requested table is shown.

## [v10.9.0-nh.48] - 2026-12-31

### Added
- **Resizable image area in the Table Browser.** A drag bar with a visible grip sits right under the VPS images in the details pane. Drag it down to make the images much taller, or up to make them smaller; the mouse shows a resize cursor over it. The images grow with the area and keep their proportions, and when they no longer fit side by side they wrap onto more rows. Once an image is drawn larger than the small thumbnail texture, the full-resolution art is loaded so it stays sharp. Double-clicking the bar puts the images back to their original size.
- **The bar between the game list and the details pane is a drag bar too**, so the details pane (and the images in it) can be made wider. Double-clicking it restores the default split.
- **Keyboard and cabinet:** both bars are in the focus order. With a bar focused, Left / Right or the flippers resize it one step at a time, and Enter / Start resets it; Up / Down or the MagnaSaves move the focus off the bar. Every change shows a message in the browser's status band (for example "Bigger images: image area height 140 (was 120)"), and a press at the limit says so.
- The sizes are saved in VPinballX.ini under [TableBrowser] as ImageHeight (60 to 1600, default 120) and PaneListShare (percent, 0 = default split).
- Unit tests: size clamping, limits, the keyboard / cabinet steps, the pane split on landscape and rotated portrait screens, the image strip layout and aspect fit, and the texture size chosen when enlarged.
## [v10.9.0-nh.47] - 2026-12-31

### Changed
- **The "Update available" prompt is now a large panel in the middle of the screen.** Before, it was a small window with normal-size text in the top-right corner. It doesn't take focus when it appears, so it could end up behind the frontend window. While it was up it still took every key and cabinet button, which made keys look broken. Now it's a centered, solid panel with a dimmed backdrop over everything else, sized from the shorter side of the screen so it reads the same from cabinet distance on a desktop and on the rotated (sideways) cabinet playfield. It's forced on top and focused every frame, and a line on it says that other controls are paused until you answer.
- **Buttons: Update now, Details, Skip this version, Later**, stacked and full width. Flippers and arrows move the focus, Start, Launch Ball, Enter and Space select, and a MagnaSave, Esc or Exit means Later. A mouse click selects, and hovering only draws a faint outline, never the selection. The focused button is bright blue with a thick white frame and > < markers. Later and Skip show a confirmation notice, and Update now and Details open their own screens. A key seen twice in one frame (by the input manager and the UI) moves the focus only once.
- The prompt takes input only in a frame where it's drawn on top. When settings, the editor, the Table Browser or the install screen is open, it isn't drawn and takes nothing. Answering it gives input back right away. The log records when it's shown (version, screen size, rotation) and how it was answered (button, and whether by keyboard, cabinet button or mouse). The update check itself and its timing are unchanged.
- Unit tests: the panel is centered and fully on screen on landscape, 4K, portrait, rotated 90/180/270, small, very wide and very tall windows. The center of the glass is the panel center for every rotation, the rotated cabinet gets the same size as a 1080p desktop, and very short windows shrink the panel instead of clipping it. Also: the cabinet and keyboard mapping, wrapping, a MagnaSave or Esc meaning Later, one step for a doubled key, a mouse click selecting while hover never does, the prompt owning input only while drawn, every press routed to it while it's up and handed back right after, the release of the answering press not leaking, and the labels and log lines.

## [v10.9.0-nh.46] - 2026-12-31

### Fixed
- **Get it (G) does one thing again: it opens the download pages of the tracked table, and pressing it again reopens exactly the same pages.** The first Get it opens the pages of the missing pieces, and they are stored with the tracking in downloads.json. Every later press, from the Table Browser or from the Collections Table Information screen, reopens those stored pages, also after the pieces were downloaded. Before, each press worked out the pages again and overwrote the stored ones. So once the ROM and backglass of Comet (Williams 1985) were imported, G had nothing left to open, and the pages it first opened were lost. Only you change the stored pages, by picking another version, by Stop tracking and then Get it again, or by Get it + extras adding the optional packs. A tracking that already lost its pages (like Comet's) reopens what its first press opened, the download pages of every required piece that has a link, and keeps them from then on. For Comet that's the ROM comet_l5 page (VPForums) and the full DMD backglass page (VPUniverse).
- **No fallback on G.** The nh.45 behaviour of opening the game's VPS page and suggesting another version is gone. When the tracked version has no download link and nothing is stored, G opens nothing and shows one red notice: "VPS has no download link for this version (...) - nothing opened". The Open on VPS button is unchanged and stays a separate button.
- **The default table version pick is back to how it was before nh.45.** Top builders come first, originals before MODs, then versions with a link.
- Kept from nh.45: the pressed flash, the solid green or red notices, the logging, the explanations on greyed buttons, and Get it, Get it + extras and Stop tracking on the Collections Table Information screen. They use the same code as the Table Browser.
- Unit tests: the first press opens the missing pages, and repeat presses reopen exactly the same pages, the same from both screens. Stored pages are reopened as they are. A tracking that lost its pages gets back the ones its first press opened. When there's no link, nothing is opened and the one notice has no VPS page or other version in it. Stored pages change only through explicit presses (Get it + extras, Stop tracking then Get it). Also: a browser that doesn't start, complete tables, the default version pick unchanged, and the Table Information buttons.

## [v10.9.0-nh.45] - 2026-12-31

### Fixed
- **Get it in the Table Browser always says what it did.** For Comet (Williams 1985), the tracked table version is v1.2a by Bord / Rothbauerw, and VPS lists no download link for it. So Get it had nothing to open, and the only sign was a line in the status area at the bottom that repeated "Missing: Table". Pressing G or clicking looked like nothing happened. Now:
  - When a missing required piece has no download link, Get it opens the game's VPS page, which lists every version, and says so. It also names a version that has a link ("v2.3 by UnclePaulie, Bord, Rothbauerw has one: pick it under Versions, then Get it").
  - The table version picked by default is now one with a working download link. Before, a top builder's version without a link came first, so Get it couldn't open it.
  - Every Get it press says what happened: which download pages were opened, "already tracking it, page reopened", that the table is complete, or that the browser didn't start.
- **Get it from the Collections Table Information screen.** An incomplete table (for example, a folder with only the backglass and ROM) and a tracked table now have **Get it**, **Get it + extras** (when a missing optional pack has a download link) and **Stop tracking** next to **Check Downloads / Import now**. You no longer have to go back to the Table Browser to open the downloads again. These buttons use the same code as the Table Browser: the tracked version, else the best one with a download link. They work with the keyboard, the cabinet buttons (Enter / Start on the focused button) and the mouse (click). Each press flashes the button and shows a solid notice saying which pages opened or why nothing opened. When nothing is tracked yet, the table is matched to its VPS game by its VPS entry, its source file, the tracked table installed in its folder, or its folder name. Launching a table whose .vpx is missing now points to Get it.
- **Obvious feedback for every press in the Table Browser.** A pressed button (click, keyboard shortcut or cabinet button) flashes. The answer to the press is shown white on a solid green or red band at the top of the status area, and it's also written to vpinball.log. A click on a greyed button says why it's greyed. Get it + extras, for example, says "no optional pack is missing" or "the missing optional pieces have no download link on VPS", and its tooltip says the same. Stop tracking, Open on VPS, Open source page, Get 7-Zip, Dismiss and the Open shortcut on the selected game (VPS page) now all say what they did. Opening a link allows the browser to come to the front over VPX, and a browser that doesn't start is reported. Collections' Audit Table "Open folder" now confirms too.
- Unit tests: the Table Information Get it buttons (shown only for incomplete or tracked tables, their order, never for groups, pressed by click and by Enter / Start, gone when the table needs nothing), the shared Get it press (every missing page opened, Comet opening its VPS page and naming v2.3, a browser that does not start, Get it + extras), which version Get it works on, the Comet case (versions ranked by working link first, a broken link counting as none, the suggested version and its label, missing pieces without a link), every Get it message (pages opened, reopened while tracked, auto-import off, no link with the VPS page opened, browser not started, complete, Get it + extras with nothing / only link-less optional pieces missing), why Get it + extras is greyed, and the length of the pressed flash.

## [v10.9.0-nh.44] - 2026-12-31

### Fixed
- **Check Downloads / Import now lists every download, so you can import any file for a table by hand.** Before, the list only showed downloads whose name had the table's full name, ROM name or abbreviation in it. So for Big Trouble in Little China, "BigTrouble-PupV1.06.zip" and "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx" never showed up and couldn't be picked. Now the files that look like the table come first, matched by full name or by title start / initials since you picked the table, and the ones that match well are ticked. Then come all the other tables, backglasses, ROMs and PUP / alt sound / alt color pack archives (.vpx, .directb2s, .zip, .7z, .rar) in Downloads, newest first and never ticked. Text files, half-finished downloads and empty files are left out. The dialog shows which Downloads folder it searched (Windows' real Downloads folder, also when it has been moved, unless a Downloads folder is set in the Table Browser settings). In Collections the list now scrolls with the cursor, so every file and Import selected / Cancel can be reached with the keyboard and the cabinet buttons. The Table Browser's list also scrolls with keyboard and cabinet moves but never jumps back when you scroll it with the mouse.
- **A download assigned to a game in the Table Browser goes into the folder that game is already installed in.** "Assign to table" picks a game from the VPS catalog, and that pick didn't say where the game was installed. So the files went into a folder named after the game, and a new folder was made when the existing one had another name. The installed folder is now looked up by VPS game id, so the files go into the existing folder of that game and year. A pack goes into its `pupvideos` and a ROM into its ROM folder. A game that isn't installed yet still uses (or adopts) the folder named after the game. Nothing is ever overwritten: a different file with the same name is saved as "name (2)" and the same file is skipped. The notice and vpinball.log ("manual import of ... into ...") say which folder the files go into.
- Unit tests: Check Downloads with the Big Trouble downloads on Pinball (the 1.7 table and the PUP pack matched, all other archives / backglasses / ROMs listed after them and not ticked, text / partial / empty files left out, newest first, already imported files not ticked, empty folder). Also the installed-folder lookup (by game id, a known folder kept, no id, not installed, no duplicate alias), and manual imports: a PUP pack into the existing folder's pupvideos, a table into a differently named installed folder, a game not installed yet into its backglass-only folder, nothing overwritten, and a ROM into the table's ROM folder.

## [v10.9.0-nh.43] - 2026-12-31

### Fixed
- **Leaving a table no longer freezes VPX for ~30 seconds, and the Esc presses made meanwhile no longer quit VPX.** Tables installed by the Table Browser / Downloads import (since nh.21) keep their ROM in `<table folder>\pinmame\roms` on the table share, so PinMAME also used that network folder for its own files. On exit PinMAME saves its settings (`cfg\*.cfg`) a few bytes at a time, each write a round trip to the NAS: about 10 KB took ~28 s (Austin Powers, Airwolf), with the table frozen on screen. Tables using the local Visual PinMAME folder (South Park, Star Wars ESB, ...) were never affected. When the PinMAME folder is on a network share (UNC path or mapped network drive), its settings and high score files are now kept locally in `%APPDATA%\VPinballX\10.9\pinmame\cfg` and `\hi` (copied once from the share); ROMs and NVRAM stay with the table. A folder set in Visual PinMAME's own settings is never overridden.
- **"Returning to menu..." shows the instant you leave a table.** Esc (or Exit) in a table now draws a centered "Returning to menu..." panel first; the table is closed once it is on screen (held at most 250 ms). More Esc presses while it shows are ignored.
- **Presses made during a table switch never carry over.** Keyboard, mouse and cabinet button presses made while a table is left or started (and in the 250 ms after) are dropped, and only one Exit / Esc acts per frame. Quitting VPX from the top of the menu needs a fresh Esc once the menu has been shown for 0.6 s. Before, the 14 Esc presses queued during the freeze reached the menu in one frame and quit VPX.
- **Table exits log where the time goes.** Each table switch logs one INFO line with the time of every step (UI close, render thread lock, table session end, settings, renderer, outputs, textures, table session start), the table session end logs its own steps (plugins game end, script exit event, script and controllers stop, settings save, used textures, sounds, render resources), PinMAME logs how long it took to stop, and a switch over 2 s or a PinMAME stop over 1 s is logged as a warning naming the slowest step / the folder written to.
- Unit tests: the "Returning to menu..." overlay (presented before the switch, bounded hold, repeated presses counted, clock going backwards), the input gate (presses during and after a frozen switch, the 14 queued Esc presses of the cabinet log, polled devices within the settle time, late delivery of old presses, at most one Exit / Esc per frame, fresh press needed to quit from the top level), the step timer (summary, slowest step, fast steps), UNC / long / device / local path detection, cfg / high score redirection rules, and seeding the local folder from the share (local files win, folders skipped, missing share).

## [v10.9.0-nh.42] - 2026-12-31

### Fixed
- **Downloads go into the table they belong to, even when the file name doesn't spell out the whole title.** A download was matched to the table you used Get it on only when its file name contained the full game name, so "Big Trouble 1.7-DOF-nFozzy-Scorbit.vpx" (the DOF / nFozzy / Scorbit table file of Big Trouble in Little China (Original 2022)) got a folder of its own next to the 2022 folder that only had the backglass, and the "BigTrouble-PupV1.06.zip" PUP pack was skipped ("use Get it on its table first"). For tables being fetched with Get it, a file name that starts with the first words of the title ("Big Trouble", "BigTrouble") or is its initials ("BTILC") now matches too, when nothing matches the full name. A year in the file name must be the table's year, and when two releases of a title are both being fetched, the picked VPS table entry decides (its features, authors and page name, such as DOF / nFozzy / Scorbit, and its version), so "BTILC_2026_Original_1.0.1.vpx" stays the 2026 table. A tie is left for you to assign in the Downloads list. The table file then goes into the existing folder and the backglass is renamed after it so B2S finds it, and a PUP pack goes into that folder's `pupvideos`. The same rule applies to adopting an incomplete folder and to the downloads found on startup.
- **A table that was already split is merged back once, on startup.** A table file that the downloads watcher imported into a folder of its own without a match (its source file records no VPS game) is moved into the incomplete folder of the same table: the one holding only its backglass and / or ROM, matched by full name, or by title start / initials when that table is being fetched with Get it. Nothing is ever overwritten: if a name is already taken, nothing moves. The backglass is renamed after the table file, the source file records the VPS game and table entry, the download tracking and the New Downloads history follow the table, the emptied folder is removed, and every step is written to vpinball.log. A folder with other files, sub folders or its own backglass, a table added by hand, and two tables claiming the same folder are left alone. This merges "Big Trouble 1.7-DOF-nFozzy-Scorbit" into "Big Trouble in Little China (Original 2022)". The 2026 table (BTILC_2026_Original_1.0.1) stays on its own.

### Added
- **Ignore audit issues you can't fix.** The Audit Table dialog (and the classic wheel's Table Audit page) now has "Ignore this issue: ..." for each broken or warning issue and "Ignore all issues for this table". A new **Ignore Issues** button in the Collections details panel opens the audit at those rows. An ignored issue no longer counts anywhere: not in the BROKEN / ! badges, the "tables need attention" collection and count, or the "This table looks broken" launch prompt. Each issue is ignored by its table and its kind and detail (for example "backglass missing: Leprechaun King (Orbital 2020).directb2s"), so a new, different problem with the same table still shows. The details panel and the dialog say how many issues are ignored. **Show Ignored Audit Issues** (Frontend settings, or the toggle in the dialog) lists them with "Unignore: ..." and "Unignore all issues for this table". Everything works with the keyboard, the cabinet buttons and the mouse. Ignored issues are saved in VPinballX.ini (`Frontend/AuditIgnored`, keyed by the table's file name, so they survive moving the table and apply on every PC sharing the table folders).
- Leprechaun King (Orbital 2020), the bundled demo table, has no ROM problem since nh.40. What it still shows is a real warning: its script uses a B2S backglass but no .directb2s ships with it. It plays fine; use Ignore this issue to hide it.
- Unit tests: the title start / initials match (joined words, initials, years of other releases, the title's own numbers, short titles, articles, VPS hints and version tie breaks, ties left ambiguous, untracked catalog games never matched this way, full names still winning, names inside archives), the importer placing the 1.7 table and the PUP pack into the 2022 folder and the 2026 table into its own folder, the split folder merge (Enterprise and Pinball tracking, untracked tables, sidecar and folder checks, two claimants, full name merges without tracking, moves, backglass rename, sidecar ids, never overwriting, a folder already merged by the other PC, the import history rewrite), and ignored issues (keys, the ini format, per issue and per table rules, unignore, status recomputed, launch prompt and badge, dialog rows, the background cache handing out filtered reports).

## [v10.9.0-nh.41] - 2026-12-31

### Added
- **Clear INSTALLED / INCOMPLETE badges in the Table Browser.** The small white folder icon is replaced by a solid green "INSTALLED" pill (and a faint green row tint) on every catalog entry that is in your library, and an amber "INCOMPLETE" pill when the table folder is there (backglass / ROM imported) but its .vpx is missing. The badges are text, not color alone, have WCAG AA contrast and scale with the font for 4K and cabinet screens. They use the year-correct library match, so only the right year of a title (for example Big Trouble in Little China 2026 vs 2022) shows as installed. The details pane shows the same badge.
- **Installed / Incomplete / Not installed quick filters in the Table Browser**, next to VPX only, Hide installed and Downloads. One is active at a time (pressing the active one shows everything again); they use the same installed state as the badges, work with the keyboard and cabinet controls (they are in the flipper / Tab focus order) and the mouse, and are kept while VPX runs like the other filters.
- **"Keep Selection Centered (keyboard/cabinet)" setting** (Frontend settings, on by default): moving the selection with the keyboard or cabinet buttons keeps it centered in the Table Browser list; off, the list scrolls just enough to show it.

### Changed
- **Hovering never changes the selection.** In the Collections home and its dialogs the mouse only outlines what is under the pointer; a click selects, a double-click opens or plays.
- **Double-click opens collections, groups and folders.** A single click on any tile (collection, group / folder, smart group, Utility, search result, table) selects it in place; a double-click does exactly what Enter does: opens a collection or group, plays a table. In Move to Group a click selects the group and a double-click moves the table there.
- **The mouse never moves the view.** Clicking, double-clicking, the wheel and dragging the scrollbar leave the Table Browser list and the Collections grids exactly where you put them; clicking selects in place. The wheel scrolls only the view (it no longer moves the selection). The view follows the selection again as soon as a key or cabinet button is pressed.
- **Status messages are no longer drawn as floating text.** Non-actionable status (download detected / imported / already up to date, rescans, update checks, art fetched, action confirmations such as "Added to Favorites") goes to vpinball.log only. Downloads in progress show as a small solid chip at the right end of the Collections hint bar. Anything that needs you (a failed action, a download that could not be imported, a failed update install, a table that did not load) is a solid panel sized for the display, shown once (repeats within a minute are dropped) and dismissed with Enter / Start / Launch Ball / Exit / Esc, a click on OK or a right-click. Every remaining toast has a solid background.

### Fixed
- **The Table Browser list no longer snaps back to the selection.** After scrolling with the mouse wheel the list jumped back to the selected table (a library rescan or catalog refresh re-centered it), and clicking a row jumped it to the middle. Scrolling to the selection now happens once per key / cabinet move, never for the mouse or a background refresh.
- **Double-clicking a collection tile did nothing.** Clicking the frontend window made ImGui's window move handle the active item, which the input gate treated as "another control owns the input", so the clicks were dropped until a key was pressed.
- A name that cannot be used in the name entry dialog is shown inside the dialog instead of a toast behind it.
- Unit tests: hovering and resting never select (sweeps across every tile and button), the hover outline hidden by keys until the pointer moves, a click on content that changed under the pointer, single click selects and double-click opens a collection once (with the quick third click swallowed), wheel scrolling moves only the view, the no snap back regression (a wheel-scrolled view with the selection off screen stays put across frames and background refreshes, then follows again after a key), the installed state mapping (another year's entry, path not known yet, incomplete folder, removed from disk), badge labels and contrast, the three install filters (each entry passes exactly one), notice routing for every kind, panel de-duplication and the queue bound, opaque surfaces and contrast, and the status chip staying inside the hint bar on 1080p / 4K / 8K.

## [v10.9.0-nh.40] - 2026-12-31

### Fixed
- **EM and original tables no longer show as BROKEN for a "missing ROM".** The table health audit treated any script that mentions `Controller` or sets `.GameName` as a PinMAME table, so EM and original tables that only use a B2S backglass controller and set `cGameName` for B2S / DOF / high scores (Space Odyssey (Williams 1976), RoidBeltRacers, Big Trouble 1.7-DOF-nFozzy-Scorbit, BTILC 2026, and the bundled Leprechaun King demo table with its embedded copy of controller.vbs) were flagged as missing a ROM that doesn't exist. A table now needs a ROM only when code that actually runs (the top level, event handlers such as `Table1_Init` and the routines they call) drives PinMAME: a `LoadVPM` / `LoadVPMALT` or `vpmInit` call, `CreateObject("VPinMAME.Controller")` or `LoadController("VPM")`. Unused loaders in an embedded controller.vbs don't count. Real PinMAME tables still report a missing ROM.
- **The missing ROM hint points at the right folder.** The hint suggested Visual PinMAME's registry folder, which on a PC with an older VPX install is that install's folder. It now suggests the ROMs folder set in VPX, else the PinMAME plugin folder, else the table's own `pinmame\roms` folder (PinMAME looks there first, and it works on every PC that shares the table folders). The registry folders are still searched.
- **The details panel says why a table needs attention.** For a broken or warning table, the reason (for example "Broken: missing ROM scrpn_l1" or "Broken: table file (.vpx) missing: ...") and the fix hint now show at the top of the Collections details panel, under the art, instead of at the bottom where they were cut off by the buttons.
- **A table file fills the folder that only had its backglass / ROM.** When a downloaded .vpx (or an archive holding one) has no folder of its own yet, it now goes into the existing incomplete folder of the same table (a folder with only the backglass and / or ROM) instead of a new folder. The match uses the folder name like a browser pick, with years checked, so "Black Knight 2000" goes to `Black Knight 2000 (Williams 1989)`, not `Black Knight (Williams 1980)`, and the 2026 Big Trouble in Little China doesn't land in the 2022 folder. Complete folders are never touched.
- Unit tests: PinMAME detection in code that runs (embedded controller.vbs, EM / original B2S tables, real PinMAME tables, event handlers, routines called directly or by name, unused helpers, `Exit Sub`, Property routines, comments, optional PinMAME behind a flag), audits of EM / original / PinMAME tables with no ROMs and with the ROM in an old install's folder, the suggested ROM folder, UNC table paths on a network share, complete and incomplete folders, the attention lines, and incomplete folder adoption (Black Knight vs Black Knight 2000, archives, other years of a title, complete folders, picks, lone backglasses).

## [v10.9.0-nh.39] - 2026-12-31

### Added
- **Mouse support in the Collections home.** Moving the mouse shows the cursor and highlights the tile under it; a tile takes the focus once the pointer rests on it (sweeping across tiles on the way to the details panel keeps the selection). A click opens a collection or selects a table, a double-click plays the table, and a click on a details panel button (Play, Favorite, Table Actions, Open Source Page, Check for Newer Version, Audit Table, Check Downloads, Move to Group, ...) presses it. The mouse wheel scrolls the grid / list by rows (or steps through the details buttons when over them). A right-click or the mouse back button goes back one level (details panel, quick filter, parent collection); it never quits VPX, which stays on Exit / Esc.
- The dialogs work with the mouse too: Audit Table actions, Check Downloads (tick files, Import selected, Cancel), Move to Group, delete / utility confirmations (Cancel / Confirm), messages (OK), the name entry and quick filter letter pickers, and the "This table looks broken" launch prompt (Cancel / Start anyway). Hovering focuses a row or button, a click runs it, the wheel scrolls lists, a right-click cancels. Clicks behind an open dialog are ignored.
- The mouse and the keyboard / cabinet controls share one focus: a key or button press owns the focus until the mouse moves again, so a resting pointer never pulls the selection back. Hit testing uses exactly what was drawn on screen, so it is right on DPI-scaled, rotated and offset windows (for example a 3840x2160 window on a 7680x2160 desktop).
- No mouse input reaches a launched table: clicks and double-clicks act on release, the cursor is hidden again when a table starts in play mode (edit modes keep it), and while a table loads, plays or VPX is exiting the frontend ignores the mouse until every button is released.

### Fixed
- The Audit Table dialog no longer has an empty dialog panel and a second dark overlay drawn over it.
- Unit tests: window-to-UI mapping for every rotation, offset windows on a larger desktop and DPI scaling, hit testing on the real layout (1080p, 4K, 8K, 32:9, portrait, list view) with clipping and the dialog blocker, hover dwell and no hover from a resting pointer, keyboard / mouse focus sharing, click on release, double-click timing and distance, the swallowed second click after opening a collection, right-click / back button mapping that never quits, wheel scrolling of the grid and lists, Block requiring a release, the navigator's mouse actions, and launch with every button up and nothing acting while a table loads.

## [v10.9.0-nh.38] - 2026-12-31

### Changed
- **Faster release builds.** The per-build version stamp (revision, SHA and release tag) is now read through a small `BuildVersion` source file instead of a header that nearly every file includes, and the build machine keeps unchanged third-party headers' timestamps, so a release only recompiles that file and relinks. The version shown in About, the log, crash.txt, the exe's file properties and the update check is unchanged.

## [v10.9.0-nh.37] - 2026-12-31

### Fixed
- **Esc / Exit on the frontend quits on the first press, with feedback.** On the Collections home, the first Exit or Esc at the top level only armed a quit and showed a small "Press Exit again to quit" toast for 3 seconds, so the press looked ignored and it took two or three presses to leave VPX. A single Exit / Esc (keyboard or the cabinet Exit button) at the top level now quits at once. A centered "Exiting VPX..." panel appears immediately on the active display, on top of everything and sized for 8K and 32:9 screens, and stays on screen while VPX closes. Inside a collection, in the details panel or with a quick filter, Esc still steps back one level first, as the on-screen hints say. Backspace never quits.
- The close is applied once the "Exiting VPX..." panel has been shown (2 frames and at least 120 ms, never more than 500 ms). A table install in progress still asks first. Extra presses while exiting change nothing.
- vpinball.log now records each Exit / Esc on the Collections home (left the details panel, cleared the filter, went up a collection, or quitting) and the time from the exit request to the close.
- Unit tests: the exit feedback timing (frame and time minimums, the hold limit, repeated presses, cancel, clock going backwards, the log line) and the single-press quit at the top level after the filter, collection and details panel steps, with the keyboard and the cabinet controls.

## [v10.9.0-nh.36] - 2026-12-31
- Updated to upstream vpinball 36d0ac1.

### Fixed
- **"The file ... could not be opened" toasts on the Collections home.** Table folders that hold only a backglass (incomplete downloads such as `Big Trouble in Little China (Original 2022)`, `Black Knight (Williams 1980)` and `Goldeneye (Sega 1996)`) have no table file to fingerprint, so their extracted backglass images were all cached under the same id (`file_unknown_b2s_...`). Extracting one deleted the others, and the home screen then tried to open the deleted images and reported each one as an error with its full path. Such tables now get their own id from their folder path, extractions never delete files under the old shared id, and the leftover `file_unknown_*` images are cleaned out once. A cached image that disappears is extracted again once, and an image that still fails falls back to the next artwork or the generated tile.
- **Missing or broken artwork never pops an error.** Loading an image for the frontend no longer shows a message: a file that cannot be opened is written to vpinball.log once and the next art is used. Art whose decode failed is no longer retried forever as "loading".
- **Readable toasts.** Messages shown in the frontend and the player wrap to a readable width, use a font sized for the display (1080p, 4K and portrait cabinet screens), stay inside the screen, show file names instead of full paths and show a repeated message only once. Background errors about files in the art and image caches go to vpinball.log only. The full text of every message is still in the log.
- **Empty collections show a proper tile.** The frontend font now includes the icons, so Recently Played, Most Played, Utility and other empty collections show their own icon with a short caption ("Nothing played yet") instead of a "?".
- Unit tests: path detection and hiding, log-only cache errors, de-duplication, wrapping (long paths, UTF-8, line limits), font size and on-screen placement on 1080p / 4K / portrait displays, separate ids and surviving extractions for backglass-only folders, the cleanup of the old shared files, concurrent extraction of the same image, and the empty collection captions and icons.

## [v10.9.0-nh.35] - 2026-12-31

### Fixed
- **Same-name tables kept apart by year.** A table folder whose name includes the year, such as `Big Trouble in Little China (Original 2022)` with only the backglass, was treated as installed for every VPS entry with that title. The 2026 Big Trouble in Little China then showed as broken even though it was never downloaded. The library match now requires a year, and a manufacturer when one is written, to agree with the VPS entry. A version such as `1.7` is not treated as a year. On startup, a saved download whose installed folder is another year of the same title is cleared, so an older downloads.json heals itself.

## [v10.9.0-nh.34] - 2026-12-31

### Fixed
- **Crash when opening Settings > Frontend Settings** (for example to change the Home Screen Style from Wheel to Collections). Since nh.31 the menu froze for a moment and VPX closed. The new "Warn Before Starting a Broken Table" item was built with the wrong kind of callback, so the menu read that on/off setting as a list of choices and crashed while building the page. It is now built as an on/off item.
- Safety net for the settings menus: an item whose setting has a different type than the menu expects, or that is not registered, now shows as "<name> (unavailable)" and is written to vpinball.log, instead of crashing VPX. The call that caused this crash no longer compiles.
- On a crash, `crash.txt` is written before the memory dump. The dump can take a while on a big session and VPX looks frozen in the meantime, so the report is there even when the dump never finishes.
- Unit tests: the mismatched getter/setter pair is rejected at compile time, the correct on/off, choice, number and text items still work, and items whose setting has the wrong type or is not registered (choice on an on/off setting, on/off on a choice setting, integer, decimal and text on an on/off setting) become inactive placeholders that never change a setting.

## [v10.9.0-nh.33] - 2026-12-30

### Added
- **Utility tables.** Calibration, physics test and demo tables can be kept but hidden. A folder named `Utility` (case insensitive, configurable as **Utility Folder Name**) directly under a table folder marks its tables as utility tables, as does the hidden `Frontend/UtilityTables` list of file names.
  - **Show Utility Tables** (Settings > Frontend Settings > Home screen, off by default): when off, utility tables are left out of All Tables, Favorites, Recently / Most Played, New Downloads, the smart groups, the folder groups, the classic wheel and the "needs attention" count. They stay reachable in a single **Utility** collection placed last on the Collections home.
  - **Mark as Utility** / **Unmark as Utility** in the Collections detail panel moves the table with its companion files into or out of its table folder's Utility folder (through the organizer, with shared-asset protection and rollback). Works with the keyboard and the cabinet controls.
  - MCP `list_tables` leaves hidden utility tables out unless `include_utility` is true and reports `utility` per table; `audit_tables` skips them when auditing everything.
- Unit tests: classification, filtering in every collection, the Utility collection last, the settings toggle, and mark / unmark moves.

## [v10.9.0-nh.32] - 2026-12-30

### Added
- **Remote Control (MCP)**: a built-in [Model Context Protocol](https://modelcontextprotocol.io) server, so an AI assistant on the cabinet PC can check and fix things directly instead of someone driving the rotated screen with a mouse. See [docs/mcp.md](docs/mcp.md).
  - Endpoint `http://127.0.0.1:47800/mcp` (MCP Streamable HTTP). Only programs on this PC can connect unless **Allow LAN** is on, and then clients need the bearer token shown on the settings page.
  - Settings > **Remote Control (MCP)**: Enabled (on by default), Port, Allow LAN, with the server status, the endpoint and the token. Changes apply without a restart. Works with the keyboard and the cabinet controls.
  - stdio bridge for clients that only start a command: `VPinballX_BGFX64.exe -McpBridge` (no window, forwards to the running VPX).
  - 21 tools: get_status, list_tables, audit_tables, list_downloads, check_downloads_for_table, import_download, assign_download, rescan_downloads, search_vps, get_vps_entry, launch_table, exit_table, open_frontend_screen, get_log, get_errors, get_settings, set_setting, move_table, rename_table, delete_table, get_screenshot.
  - Safety: set_setting only changes allow-listed sections and refuses input mappings unless asked explicitly; the remote control settings themselves are never changed remotely. delete_table only uses the Recycle Bin and needs `confirm: true`. Every call is logged to vpinball.log with secrets redacted. UI work runs on the main thread a few milliseconds per frame, so clients never stall rendering or input.
- Unit tests: JSON-RPC framing and errors, initialize and version negotiation, argument validation, every tool, the settings allow list, rename with companions and rollback, PNG screenshots, HTTP parsing and limits, localhost / LAN / token / Origin checks, a real loopback server with concurrent clients, the stdio bridge, and the main-thread queue.

## [v10.9.0-nh.31] - 2026-12-30

### Added
- **Artwork on the Collections home.** Table tiles (grid and list), group / collection tiles and the detail panel now show artwork whenever some is available. Sources, best first:
  - Local frontend media: the VPX frontend's own `medias` folder (`(Wheel) name.png`, `(Backglass) ...`, `(Playfield) ...`), images next to the table (`<table>.png` / `.jpg`, `<table>-wheel.png`, `roidwheel.png`, ...), and PinUP Popper / PinballY media folders (POPMedia `<emulator>`/Wheel, BackGlass, PlayField, "Wheel Images", "Backglass Images", "Table Images"). Extra folders can be listed in the `Frontend/CollectionsMediaFolders` setting.
  - The backglass image embedded in the table's `.directb2s` file, extracted once into the cache.
  - VPS screenshots already in the Table Browser's image cache (`vps/img`), matched through the table's source record or the VPS name match.
  - The screenshot stored inside the `.vpx` (`TableInfo/Screenshot`), when the table has one.
  - Otherwise a generated tile with the table name, manufacturer and year in a color for its era.
- Group and collection tiles show a mosaic of up to four of their tables' art (2x2 for four tables).
- New settings under Settings > Frontend Settings > Home screen: **Collections Artwork** (Auto / Wheel / Backglass / Playfield) picks which kind of art the tiles prefer, and **Download Missing VPS Artwork** (off by default) downloads VPS screenshots in the background for tables that have no artwork yet.
- Art is looked up and extracted on a background thread, decoded asynchronously at tile size and kept in the frontend's bounded least-recently-used texture cache, so browsing never waits on the disk. While art loads, the generated tile is shown. Cached extractions are keyed by the table's VPS id (or a content fingerprint), so they survive moving or renaming a table.
- **Table health audit.** A table is checked when the selection rests on it (in the background, cached), and problems are visible before it is launched.
  - Checks: the ROM the script asks for (`cGameName` / `GameName`, e.g. Babylon 5 needs `genie`) in the table's `pinmame\roms`, the configured ROMs folder and the VPinMAME folders; scripts the table loads (missing core scripts such as `core.vbs` / `controller.vbs` = broken, optional ones = warning); the `.directb2s` backglass when the table drives B2S (warning); alt sound / alt color / PUP packs mentioned by the script (note); the table file itself (missing, empty, truncated or a partial download = broken).
  - Collections home: a badge on table tiles and rows (OK / ! / BROKEN), an Audit section in the detail panel, and an **Audit Table** button that lists each finding with its fix and the actions Find in Table Browser, Open folder / Open ROMs folder, Get table file, Re-check and Close.
  - Classic wheel: an audit badge and the findings of the selected table; Table Actions > **Table Audit** lists the findings and actions.
  - Table Browser: a badge on installed tables and an Audit section in their details.
  - When a missing ROM is not offered with a download link anywhere in the VPS catalog: "ROM genie isn't hosted on the table sites; copy genie.zip into <roms folder>" with an **Open ROMs folder** button.
  - New setting Settings > Frontend Settings > **Warn Before Starting a Broken Table** (on by default): launching a broken table asks first, with Cancel focused.
  - **Incomplete table folders**: a table folder that holds a backglass and/or a ROM but no `.vpx` (e.g. `Black Knight 2000 (Williams 1989)` with only the `.directb2s` and `pinmame\roms\bk2k_l4.zip`) is now listed in the Collections home and the Table Browser as a broken table, with the finding "Table file (.vpx) missing: only the backglass/ROM were downloaded" and a **Get table file** action that opens the table's downloads in the Table Browser. Launching it explains what is missing instead of doing nothing.
  - **Check Downloads / Import now** on such a folder says "Already imported: ROM, backglass. Missing: table file (.vpx)" instead of just "already imported".
  - **Audit of all tables at startup**: when VPX starts, every table (including incomplete folders) is audited in the background, cached and without blocking, so the badges show on every tile and row as soon as the results come in. The top of the Collections home shows "3 tables need attention", and the first entry of the Collections home, "3 tables need attention", opens the list of those tables (keyboard and cabinet navigable).
  - **Backglass-only downloads**: when an import for a tracked table brings in no `.vpx` (e.g. a zip holding only the `.directb2s`, plus ROMs), the message says "Imported backglass; table file (.vpx) still needed" instead of "Imported X: 1 file". The tracked table stays open as "waiting for table file", and the Table Browser checklist highlights the Table row and its download link.
  - The Table Audit page of the classic wheel refreshes itself when the background audit finishes or after Re-check.
  - Everything works with the keyboard and the cabinet controls (flippers and MagnaSaves move, Start / Launch Ball selects, Exit / Esc closes).

## [v10.9.0-nh.30] - 2026-12-30

### Fixed
- **Download detection**: downloads that belong to a table are recognized more reliably.
  - A browser duplicate suffix is ignored: `bk2k_l4 (1).zip` is recognized as the ROM `bk2k_l4` and stored as `bk2k_l4.zip`, so PinMAME finds it.
  - ROM set names, abbreviations built from the initials and the numbers (`BK2K`, `BK2000` for Black Knight 2000), names without separators (`BlackKnight2000`), underscores and punctuation, and VPS file names all count.
  - When the archive name says nothing, the names inside the archive (.vpx, .directb2s, ROM sets) are checked.
  - When a shorter game name is part of a longer one (`Black Knight` vs `Black Knight 2000`), the more specific game wins. When several different games match equally well, nothing is imported automatically and the download is listed under Unrecognized downloads so it can be assigned.
  - At startup, older files in the Downloads folder (downloaded before tracking started) that clearly belong to a tracked table, such as its ROM, are imported too.

### Added
- **Check Downloads / Import now** on a table in the Table Browser (details pane) and on an installed table in the Collections home (detail panel). It lists the files in the Downloads folder that belong to that table, including loose matches and files already imported (not pre-ticked), with checkboxes. Import selected imports the ticked files into that table's folder. Works for tables that were never tracked.
- **Unrecognized downloads** in the Table Browser's Downloads list: recent .vpx, .zip, .7z, .rar and .directb2s files that were not matched to a tracked table, or that match several tables. **Assign to table...** searches VPS (type the name, or use the letter picker on a cabinet) and imports the file for the chosen table.
- **Rescan Downloads now** in the Table Browser top bar: re-checks every file in the Downloads folder, including older ones.
- All of these work with the keyboard and with the cabinet controls (flippers move, Start / Launch Ball tick or choose, Exit / Esc cancels).
- Unit tests: the Black Knight 2000 files (`bk2k_l4 (1).zip`, `bk2k_l4.zip`, `Black Knight 2000 FullDMD.zip`), aliases, ROM names, abbreviations, punctuation and numbers, archive peeking, ambiguous matches, the manual check list, unrecognized downloads, assign to table and manual ROM import.

## [v10.9.0-nh.29] - 2026-12-30

### Added
- **Collections home**, an alternative frontend home screen. Turn it on in Settings > Frontend Settings > Home screen > **Home Screen Style = Collections** (the classic wheel stays the default; switching takes effect right away, no restart).
  - Collections: Favorites, Recently Played, Most Played, New Downloads (tables the Table Browser imported in the last N days, Settings > Frontend Settings > Home screen > New Downloads Window, 14 days by default), All Tables, the table folders as nested groups, and the smart groups By Manufacturer, By Decade and By Era (EM, Solid State, DMD, Modern / LCD). Manufacturer, year and era come from the matching VPS entry, else from the table's own info.
  - Folder groups mirror the disk: a folder holding a table is that table, the folders above it are groups (nested, with a breadcrumb), loose tables in a table folder are tables too, and each configured table folder is a top level group. Offline folders (a NAS that is off) stay listed as offline and never block the screen: folders are listed in the background, rescanned when the screen opens and with Refresh.
  - Inside a collection: a grid of table art (wheel, else backglass, else playfield) or a list (F3 / List View), and a detail panel with the backglass and playfield, manufacturer, year, era, author, version, play count, last played, import date and the table's source.
  - **Quick filter**: typing filters the current view live on the name, manufacturer, year and author (every word must match). Backspace deletes a letter, Esc clears it. On the cabinet, pressing **both MagnaSaves** opens an on-screen letter picker: the flippers pick a letter, Start adds it, a MagnaSave deletes one, Launch Ball closes it keeping the filter, Exit clears the filter and closes it.
- **Manage tables and groups from the Collections home** (detail panel buttons):
  - **Delete Table** removes the table's own folder (or only the table's own files when the folder is shared with other tables). The confirmation lists exactly what will be removed and what is kept, and defaults to Cancel. ROMs, alt sound, alt color and PUP packs in shared or configured folders are never deleted; the ones in the table's own folder are removed with it and the dialog says they are used only by this table. Files go to the Recycle Bin; on network folders (no Recycle Bin) the dialog says the deletion is permanent.
  - **Move to Group** moves the table's whole folder. A loose table gets a folder of its own, its same-name files (.directb2s, .ini, .info, ...) and media move with it, and the shared pinmame / pupvideos folders are copied so nothing stops resolving (not copied when a global ROMs folder is set). An existing target gets a " (2)" name, moves to another drive or share are copied, verified, then removed, and a failed move is rolled back.
  - **New Group**, **Rename Group** (renames the folder) and **Delete Group** (only when empty; otherwise its content first moves up to the parent group, after confirmation). Names are typed on the keyboard or picked with the cabinet letter picker.
  - **Favorite**, **Table Actions**, **Open Folder** (Explorer), **Refresh** and **Table Browser**.
  - Favorites and play stats live in the table's .info file, so they survive moves and renames. Favorites, Recently Played, Most Played, New Downloads and the smart groups are virtual and never move files.
- **Table source (provenance)**: when the Table Browser's Get it imports a download, the table now gets a small `<table>.source.json` file next to it recording the source site (VPUniverse, VPForums, GitHub, Google Drive, MEGA, ...), the page link (and the download link when the VPS link is the file itself), the downloaded file name, the VPS game and file ids, authors, version and the import date, plus the same for each companion file (backglass, ROM, alt sound, alt color, PUP pack) imported for it. The file moves with the table.
  - The Collections detail panel shows a Source section with **Open Source Page** and **Check for Newer Version** (compares with the VPS catalog). The Table Browser detail view shows the source of installed tables, a newer version notice and an Open source page link.
  - Tables not downloaded through the browser are matched against VPS by name / file name and labeled "Matched via VPS"; otherwise "Unknown (added manually)".
- Collections home controls, with a focus outline and a hint bar always shown:
  - Keyboard: arrows move, Enter / Space open or play, Esc / Backspace go back (clear the filter first), PgUp / PgDn / Home / End, typing filters, F2 favorite, F3 grid / list, Tab / Shift+Tab switch between the items and the detail panel, F8 Table Browser.
  - Cabinet: flippers move, MagnaSaves jump a letter in alphabetical lists (a page elsewhere), Start / Launch Ball follow the Frontend Button Actions settings, holding Start toggles the favorite (staged flippers too when they have their own buttons), holding Launch Ball switches to the detail panel buttons, Exit goes back (at the top level a second Exit within 3 seconds quits), both MagnaSaves open the filter, both flippers open the settings.
  - The press that launches a table, opens a dialog or leaves the screen never reaches the table or the next screen (actions run on release, held buttons must be released first).
  - Layout adapts to landscape, portrait and 8K screens with opaque, clipped panels.
- Unit tests: the collections model (folder to group mapping, nesting, offline and duplicate roots, smart groups, VPS matching, New Downloads window), navigation and the full keyboard and cabinet control maps (every action reachable with either alone), the confirmation defaulting to Cancel, the quick filter and cabinet letter picker, the layout on landscape / portrait / 8K, the organizer (delete scope, shared asset protection, Recycle Bin vs permanent, moves with assets, collisions, cross-volume copy / verify / delete, rollback, group rules) and provenance (recorded on import with companion files, merges, survival across move and rename, VPS fallback, unknown case, newer version check).

## [v10.9.0-nh.28] - 2026-12-30
### Fixed
- **Stuck download text.** The "<table> - Missing: ..." toast came back every 10 seconds for as long as a tracked table stayed incomplete, so it could stay on screen forever. It now shows for 2 minutes after tracking starts or makes progress, then clears. A small status in the corner of the frontend (*Downloads (n) - F8*) shows what is still tracked. It takes no input and covers no list.
- **Quitting during an install.** Exit or Esc from the frontend, closing the window, a Stream Deck Esc or the tray Exit no longer quit VPX in the middle of a table install. A dialog shows *Installing <table>... n%* with **Wait** (the default: VPX quits by itself when the install is done), **Quit after this file** and **Force quit**. Exit or Esc in the dialog cancels the quit. It works with the keyboard (arrows, Tab, Enter, Esc), the cabinet buttons (flippers and MagnaSaves choose, Start and Launch Ball confirm, Exit cancels) and the mouse. Downloads that are only being watched never block a quit; they are saved for the next start.
- **Atomic installs.** Every file of an install is first written under a temporary name next to its final place (same folder, same drive), then all of them are renamed into place at the end, tables (.vpx) last. A journal records each install. If VPX quits or crashes mid-install, the next start either finishes the install (when all files were complete) or removes the temporary files and installs the download again. An interrupted install never leaves a half-copied table that looks installed.

### Added
- **Download tracking survives a restart.** Tracked tables (VPS ids, ROM names, missing pieces, the pages opened, start time) and interrupted installs are saved to downloads.json in the VPS cache folder. On startup VPX resumes tracking, imports the downloads that finished while it was closed (files in the Downloads folder newer than the tracking start), treats .crdownload / .part files as still downloading, and shows a one-line summary. Tracking expires after 3 days without progress. A corrupt state file is set aside (downloads.json.corrupt) and VPX starts empty.
- **Downloads (n)** entry in the menus (Options & Settings and the frontend menu) and a *Downloads (n)* filter in the Table Browser that lists the tracked tables; *Stop tracking* cancels one, including across restarts.

## [v10.9.0-nh.27] - 2026-12-30
### Fixed
- **Backglass covering the playfield.** A backglass (or DMD / topper) window set to fullscreen on the playfield screen, sized like it, or pointing at a disconnected screen (which falls back to the playfield screen) hid the game and the menu drawn over it. Esc then moved through menus you could not see and showed a black screen until enough presses quit VPX. At startup such a placement now moves to the output's own cabinet screen, or the output is turned off with a one-line message when the cabinet has no screen for it. It is never placed over the playfield.
- **Output windows no longer take the keys.** A click on the backglass window (or the window manager activating it) used to take the focus away from the playfield, so the game paused and Esc and the menu keys stopped reaching VPX. Keys received by an output window are now handled as playfield keys, and the focus goes straight back to the playfield. If an output window covers most of the playfield, the playfield (and its menu) is brought back above it.

### Added
- **Cabinet-aware output placement** (Display settings > Backglass / ScoreView / Topper > Placement). VPX detects the role of each screen: the playfield screen, the backglass screen (the largest other regular screen), the DMD (the smallest one, or a strip-shaped 4:1 panel) and the topper. The page lists them.
  - **Snap presets:** *Backglass screen* (fullscreen on the output's own screen, fitted to the content's aspect ratio, such as the .directb2s image), *Top of playfield* (embedded at the far end of the playfield, following its rotation, at most 20% of its length), *Fill screen* and *Off*. The playfield screen is never used.
  - **Place visually:** move and resize the output live. Flippers or arrow keys move it, the MagnaSaves switch between move and resize and the axis (Tab on the keyboard), Shift or Launch Ball give coarse steps, Credit snaps to the next preset, Start saves and Exit cancels and restores the previous placement. The mouse can still drag it.

## [v10.9.0-nh.26] - 2026-12-30
- Updated to upstream vpinball 10.9.0 RC5+ (3e34d0d5).

### Fixed
- **Table Browser** content no longer overlaps (seen on a portrait cabinet screen):
  - The Get it tracking notification ("<table> - Missing: ...") was drawn on top of the checklist. While the browser is open, toasts are no longer drawn over it. The tracking status shows inline at the bottom of the browser instead, as do the browser's own messages. The tracking toast is back as soon as the browser closes, during gameplay and in the frontend, and other toasts keep their remaining time until then.
  - Checklist rows ran into each other and into their Open buttons. Each row now has its own columns (state icon, wrapped text, Open button), and rows grow with their text. When the details pane is too narrow, the button goes under the text. Table versions use the same layout, with the buttons in their own column and the description wrapped beside them.
  - The game list and the details pane are opaque, separately clipped panes, so neither shows through or draws into the other. Long game names end with "..." inside the list.
  - On narrow (portrait) screens, the list is stacked above the details. Top bar buttons, the Get it buttons and the hint bar wrap to the next line instead of running off the screen. This works at any DPI, from rotated playfield screens up to 8K.
  - Tooltips only show after the mouse is used, so a mouse cursor left over a button no longer covers the list while browsing with the keyboard or the cabinet buttons.
- Unit tests for the pane split, the row columns and row heights of multi-line items on every screen size, DPI and rotation, plus the button flow, the ellipsis and the toast rules while the browser is open.

## [v10.9.0-nh.25] - 2026-12-30

### Fixed
- Removed a compiler warning (C4834) in input routing: the UI gate result is now explicitly ignored while a UI layer captures input. No behavior change.

## [v10.9.0-nh.24] - 2026-12-30
- Updated to upstream vpinball 10.9.0 RC5+ (8fe515ec).

### Changed
- **Table Browser** is now a dedicated full-screen view instead of a settings menu page. In the settings menu a flipper switched the settings tab and popped out of the browser, and Start could land on a settings item. While the browser is open it owns every key and cabinet button: nothing reaches the settings, the frontend or the table (a running game is paused). It opens with **F8**, the **Table Browser (VPS)** menu entries or the frontend button action, and **Esc**, **Exit**, **Menu** (F12) or **F8** close it and return to where it was opened (the same settings page, the frontend or the game).
- **Table Browser keyboard and cabinet controls**, with the focused control always outlined and a hint bar at the bottom:
  - Keyboard: arrows move (Left / Right across the top bar, Right / Enter into a game's details, Left back to the list), Tab / Shift+Tab switch between the top bar, the list and the details, Enter / Space select, Esc / Backspace go back, PgUp / PgDn / Home / End scroll, `/` or Ctrl+F search (any other letter starts a search), G Get it, X Get it + extras, O open the focused link, C check the focused version, T stop tracking, R refresh.
  - Cabinet: the flippers walk every control (holding scrolls), Start / Launch Ball select, Exit goes back, the MagnaSaves jump to the previous / next letter in the list (page in the details), Start on the search box opens an on-screen letter picker, holding Start toggles VPX only and holding Launch Ball toggles Hide installed (staged flippers too when they have their own buttons).
  - Nothing is mouse-only anymore: screenshot thumbnails open an enlarged preview, every version row, checklist Open, backglass and ROM link, Get 7-Zip and Dismiss can be focused and run.
  - **Table Browser Settings** stays a page of the settings menu. The browser's Settings button asks for confirmation before leaving for it.
- **Input routing:** exactly one layer owns input at any time (update install screen, Table Browser, update prompt, settings / menus, frontend, game, top first). A button press and its release go to the layer that owned the press, so the press that opens or closes a layer is consumed by that change and never reaches the layer below. Leaks found and fixed:
  - A flipper in the browser changed the settings tab, and Start opened Table Browser Settings.
  - F8 in settings navigated away from the page being edited. It now opens the browser and returns to the same page.
  - A button pressed in the browser and released after closing it reached the frontend, where buttons launch on release.
  - Esc in the browser search box also closed the browser when Esc is the Exit key.
  - The frontend kept handling mouse wheel, attract-mode and table-audio input under the browser.
- The **Update available** prompt can be answered with the cabinet buttons: flippers / MagnaSaves move, Start / Launch Ball press, Exit means Later. Before, only the keyboard worked, and the cabinet buttons were blocked while it was shown.

### Added
- **Auto-install updates on startup** (`[Updates] AutoInstallOnStartup`, Settings > Updates, off by default). At startup, before a table is loaded, a newer non-prerelease fork release (nh.N build number included in the comparison) is downloaded and installed right away with the blocking update install screen, then VPX relaunches into it.
  - It is skipped quietly, and VPX starts normally, when offline, on GitHub errors or rate limits, when the check takes more than 10 seconds, or when a menu or the Table Browser is opened meanwhile.
  - Never with `-Play`: a table started from the command line (or the editor) starts right away, and the update is offered the next time VPX starts into the frontend.
  - Loop guard: a version that failed to install twice (VPX still on the old version afterwards) is not retried automatically, and a notification says so.
- Unit tests:
  - The Table Browser control map in every context, the focus model, and reachability of every control with the keyboard alone and with the cabinet buttons alone.
  - A flipper regression test: a flipper never leaves the browser.
  - Jump by letter, the letter picker and Start / Launch Ball hold.
  - An action x layer-state routing matrix with open / close transitions and held keys.
  - The update prompt cabinet map.
  - Every auto-install skip path, the 10 second timeout and the loop guard.

## [v10.9.0-nh.23] - 2026-12-30
### Added
- **.rar archives** are now unpacked by the Downloads auto-import (table archives, PUP / alt sound / alt color packs), with the same routing, path traversal ("zip-slip") protection and duplicate handling as `.zip` / `.7z`.
  - RAR 1.5-4.x and RAR5 archives are read by a built-in subset of libarchive (BSD-2-Clause, clean-room RAR readers; no unrar code).
  - Archives the built-in reader can't unpack (solid RAR4, multi-volume sets) are handed to an installed 7-Zip: the new **7-Zip Path** setting (`[TableBrowser] SevenZipPath`, an exe or its folder), else the 7-Zip registry entry, Program Files, then the PATH. 7-Zip unpacks into a temporary folder, its output is validated (links and special files skipped) and routed like any archive, then the temporary folder is removed.
  - Without 7-Zip the browser shows "Install 7-Zip to unpack .rar files" with a **Get 7-Zip** button opening https://www.7-zip.org/ (also on the Table Browser Settings page, with the 7-Zip found).
  - Password protected and damaged archives fail with a clear message (password protected archives are never handed to 7-Zip), and archive entries above 8 Gi` are left for manual extraction.
- **Open Table Browser** input action, **F8** by default (free in the default mappings), mappable to a cabinet button in Input Settings: opens the in-game UI straight on the Table Browser, during play and on the frontend.
- **Frontend Button Actions** (Frontend Settings): Start, Launch Ball, Left / Right MagnaSave and Staged Left / Right Flipper each get their own action on the frontend table select screen: Launch table, Open table actions, Open menu, Jump by letter (previous letter for Start and the left buttons, next for the right ones and Launch Ball), Open Table Browser or Nothing.
  - Defaults: Start, Launch Ball and the staged flippers launch the table, the MagnaSaves jump by letter. An existing MagnaSave Table Action setting carries over to both MagnaSaves.
  - Space acts as Start and Enter as Launch Ball; the bottom hint bar follows the configured actions. The table actions stay one press away with the menu button (F12) or the Table Actions menu item.
- Unit tests for RAR4 / RAR5 / solid archives with nested folders, path traversal entries, encrypted, damaged and truncated archives, entry size limits, the 7-Zip discovery order, command line quoting, result handling and fallback, and for the button action defaults, migration, dispatcher and double launch protection.

### Changed
- **Table Browser (VPS)** is the first item of the in-game menu and of the frontend menu (before Table Actions).
- Frontend: a table launched by a button starts when the button is released, so one press can't launch twice or reach the loaded table as a Start / Launch Ball / flipper / MagnaSave press.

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
- Auto-updater: a blocking full-screen install screen appears as soon as **Install** is chosen (stage text, spinner, download progress in M` and percent, checksum verification, installer launch), rotation-aware for cabinet screens.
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
