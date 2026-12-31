// license:GPLv3+

// Table health audit: ROM name extraction from real script snippets (Babylon 5 / Genie style), ROM path
// resolution across the folders PinMAME looks in, script dependency detection, the B2S backglass check,
// table file sanity, caching and invalidation, badge state, the not-hosted ROM message and the launch
// warning.

#include "utils/TableHealthAudit.h"

#include "doctest.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

using namespace VPX::TableHealth;
namespace fs = std::filesystem;

namespace
{

fs::path TempRoot(const std::string& name)
{
   const fs::path root = fs::temp_directory_path() / ("vpx-table-health-" + name + "-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
   fs::create_directories(root);
   return root;
}

void Write(const fs::path& p, const std::string& text)
{
   fs::create_directories(p.parent_path());
   std::ofstream out(p, std::ios::binary);
   out << text;
}

const fs::path kSampleVpx = fs::path(__FILE__).parent_path().parent_path().parent_path() / "docs" / "Screen Size Calibration.vpx";
const fs::path kSampleVpx2 = fs::path(__FILE__).parent_path().parent_path() / "assets" / "test000-default-table.vpx";

// A table whose script is the external override "<table>.vbs" next to a real .vpx
fs::path MakeTable(const fs::path& dir, const std::string& name, const std::string& script)
{
   fs::create_directories(dir);
   const fs::path table = dir / (name + ".vpx");
   fs::copy_file(kSampleVpx, table, fs::copy_options::overwrite_existing);
   Write(dir / (name + ".vbs"), script);
   return table;
}

const char* kBabylon = R"(
Option Explicit
Randomize

On Error Resume Next
ExecuteGlobal GetTextFile("controller.vbs")
If Err Then MsgBox "You need the controller.vbs in order to run this table, available in the vp10 package"
On Error Goto 0

Const cGameName="genie",UseSolenoids=2,UseLamps=1,UseGI=0,SSolenoidOn="SolOn",SSolenoidOff="SolOff",SFlipperOn="fx_Flipperup",SFlipperOff="fx_Flipperdown"
Const SCoin="coin",cCredits=""

LoadVPM"01120100","GTS1.VBS",3.02
Dim DesktopMode: DesktopMode = Table1.ShowDT

Sub Table1_Init
   With Controller
      .GameName = cGameName
      If Err Then MsgBox "Can't start Game " & cGameName
      .Run
   End With
End Sub
)";

void MakeScripts(const fs::path& app)
{
   Write(app / "scripts" / "controller.vbs", "' controller");
   Write(app / "scripts" / "core.vbs", "' core");
   Write(app / "scripts" / "GTS1.vbs", "' gts1");
}

} // namespace

TEST_CASE("TableHealth: ROM name extraction from script snippets")
{
   CHECK(ExtractRomName(kBabylon) == "genie");
   CHECK(ExtractRomName("Const cGameName = \"mm_109c\"\nController.Run") == "mm_109c");
   CHECK(ExtractRomName("Const GameName = \"afm_113b\"\nLoadVPM 1, 2, 3") == "afm_113b");
   CHECK(ExtractRomName("Dim cGameName\ncGameName = \"tz_92\"\nSet Controller = CreateObject(\"VPinMAME.Controller\")") == "tz_92");
   CHECK(ExtractRomName("Controller.GameName = \"bk2k_l4\"") == "bk2k_l4");
   CHECK(ExtractRomName(".GameName = \"GENIE\"\nController.Run") == "genie");
   // Constants and concatenation
   CHECK(ExtractRomName("Const Base = \"mm_\"\nConst cGameName = Base & \"109c\"\nController.Run") == "mm_109c");
   CHECK(ExtractRomName("Const a = \"bk\"\nConst b = \"2k\"\ncGameName = a & b & \"_l4\"\nController.Run") == "bk2k_l4");
   CHECK(ExtractRomName("Const cGameName = (\"wd\" & \"131b\")\nController.Run") == "wd131b");
   // The assigned GameName wins over cGameName (DOF name vs ROM)
   CHECK(ExtractRomName("Const cGameName = \"dofname\"\nController.GameName = \"realrom\"\nController.Run") == "realrom");
   // Commented out: not used
   CHECK(ExtractRomName("'Const cGameName = \"genie\"\nRem Const cGameName = \"x\"\nController.Run") == "");
   CHECK(ExtractRomName("x = 1 ' cGameName = \"genie\"\nController.Run") == "");
   // Original table: cGameName only for DOF, no PinMAME
   CHECK(ExtractRomName("Const cGameName = \"myoriginal\"\nPlaySound \"x\"") == "");
   // Empty
   CHECK(ExtractRomName("Const cGameName = \"\"\nController.Run") == "");
   // Colon separated statements
   CHECK(ExtractRomName("Const cGameName = \"genie\" : LoadVPM \"1\", \"gts1.vbs\", 3") == "genie");
   // ROM written with extension
   CHECK(ExtractRomName("cGameName = \"genie.zip\"\nController.Run") == "genie");
   // Strings containing quotes and apostrophes
   CHECK(ExtractRomName("MsgBox \"It's \"\"fine\"\"\"\nConst cGameName=\"genie\"\nController.Run") == "genie");
}

TEST_CASE("TableHealth: script dependencies and B2S detection")
{
   const ScriptFacts f = AnalyzeScript(kBabylon);
   REQUIRE(f.scripts.size() == 2);
   CHECK(f.scripts[0].file == "controller.vbs");
   CHECK(f.scripts[0].required);
   CHECK(f.scripts[1].file == "GTS1.VBS");
   CHECK(f.scripts[1].required);
   CHECK_FALSE(f.usesB2S);

   const ScriptFacts g = AnalyzeScript(R"(
      ExecuteGlobal GetTextFile("core.vbs")
      ExecuteGlobal GetTextFile("ledcontrol.vbs")
      LoadScript "GlobalPlugIn.vbs"
      ExecuteGlobal GetTextFile("NudgePlugIn_mjrAccelAndTilt.vbs")
      Set B2SController = CreateObject("B2S.Server")
      ' ExecuteGlobal GetTextFile("commented.vbs")
   )");
   REQUIRE(g.scripts.size() == 4);
   CHECK(g.scripts[0].required);
   CHECK_FALSE(g.scripts[1].required);
   CHECK_FALSE(g.scripts[2].required);
   CHECK_FALSE(g.scripts[3].required);
   CHECK(g.usesB2S);

   const ScriptFacts h = AnalyzeScript("' Set B2SController = CreateObject(\"B2S.Server\")\nPlaySound \"x\"");
   CHECK_FALSE(h.usesB2S);

   CHECK(IsRequiredScript("core.vbs"));
   CHECK(IsRequiredScript("CONTROLLER.VBS"));
   CHECK(IsRequiredScript("scripts/wpc.vbs"));
   CHECK_FALSE(IsRequiredScript("ledcontrol.vbs"));
   CHECK_FALSE(IsRequiredScript("GlobalPlugIn.vbs"));
}

TEST_CASE("TableHealth: reading the script from real table files")
{
   REQUIRE(fs::exists(kSampleVpx));
   const ScriptRead r = ReadTableScript(kSampleVpx);
   CHECK(r.ok);
   CHECK(r.script.size() > 100);
   const ScriptRead r2 = ReadTableScript(kSampleVpx2);
   CHECK(r2.ok);

   const fs::path root = TempRoot("read");
   Write(root / "junk.vpx", "not a table at all");
   const ScriptRead bad = ReadTableScript(root / "junk.vpx");
   CHECK_FALSE(bad.ok);
   Write(root / "empty.vpx", "");
   CHECK_FALSE(ReadTableScript(root / "empty.vpx").ok);
   CHECK_FALSE(ReadTableScript(root / "missing.vpx").ok);
   fs::copy_file(kSampleVpx, root / "part.vpx.crdownload");
   const ScriptRead part = ReadTableScript(root / "part.vpx.crdownload");
   CHECK_FALSE(part.ok);
   CHECK(part.partial);
   // Truncated OLE file
   {
      std::ifstream in(kSampleVpx, std::ios::binary);
      std::string all((std::istreambuf_iterator<char>(in)), {});
      Write(root / "trunc.vpx", all.substr(0, 6000));
      const ScriptRead tr = ReadTableScript(root / "trunc.vpx");
      CHECK((!tr.ok || tr.script.empty()));
   }
   // External override
   const fs::path t = MakeTable(root / "ovr", "ovr", kBabylon);
   CHECK(ExtractRomName(ReadTableScript(t).script) == "genie");
   fs::remove_all(root);
}

TEST_CASE("TableHealth: ROM folder resolution across locations")
{
   FolderInputs in;
   in.tablePath = "/tables/Babylon 5/b5.vpx";
   in.configuredRomsFolder = "/shared/roms";
   in.pinmamePluginPath = "/plugins/pinmame";
   in.vpinmameRomPaths = SplitPathList("C:\\vPinball\\VisualPinball\\VPinMame\\roms;D:\\more\\roms;");
   in.vpinmameInstallPath = "C:\\vPinball\\VisualPinball\\VPinMAME";
   const Folders f = ResolveFolders(in);
   REQUIRE(f.romFolders.size() >= 6);
   CHECK(f.romFolders[0].filename() == "roms");
   CHECK(f.romFolders[0].parent_path().filename() == "pinmame");
   const auto has = [&](const fs::path& p) { return std::find(f.romFolders.begin(), f.romFolders.end(), p.lexically_normal()) != f.romFolders.end(); };
   CHECK(has("/shared/roms"));
   CHECK(has("/plugins/pinmame/roms"));
   CHECK(has(fs::path("D:\\more\\roms")));
   CHECK(f.preferredRomsFolder == fs::path("/shared/roms"));
   CHECK(SplitPathList("a;;b").size() == 2);

   FolderInputs none;
   none.tablePath = "/tables/x/x.vpx";
   none.vpinmameRomPaths = { "/vpm/roms" };
   CHECK(ResolveFolders(none).preferredRomsFolder == fs::path("/vpm/roms"));
   FolderInputs bare;
   bare.tablePath = "/tables/x/x.vpx";
   CHECK(ResolveFolders(bare).preferredRomsFolder == fs::path("/tables/x/pinmame/roms"));

   // Script search order includes the scripts folders
   FolderInputs s;
   s.tablePath = "/tables/x/x.vpx";
   s.appPath = "/app";
   s.prefPath = "/pref";
   const Folders sf = ResolveFolders(s);
   CHECK(std::find(sf.scriptFolders.begin(), sf.scriptFolders.end(), fs::path("/app/scripts")) != sf.scriptFolders.end());
   CHECK(std::find(sf.scriptFolders.begin(), sf.scriptFolders.end(), fs::path("/pref/scripts")) != sf.scriptFolders.end());
   CHECK(sf.scriptFolders.front() == fs::path("/tables/x"));
}

TEST_CASE("TableHealth: Babylon 5 without the genie ROM is broken, with it is OK")
{
   REQUIRE(fs::exists(kSampleVpx));
   const fs::path root = TempRoot("b5");
   const fs::path table = MakeTable(root / "Babylon 5 (Original 2022)", "Babylon 5 (Iceman 2022)", kBabylon);
   MakeScripts(root / "app");
   FolderInputs in;
   in.tablePath = table;
   in.appPath = root / "app";
   in.vpinmameRomPaths = { root / "VPinMAME" / "roms" };
   in.vpinmameInstallPath = root / "VPinMAME";
   fs::create_directories(root / "VPinMAME" / "roms");
   Write(root / "VPinMAME" / "roms" / "baywatch.zip", "x");

   RomHosting hosting;
   hosting.catalogLoaded = true;
   hosting.unhosted.insert("genie");
   AuditOptions opt;
   opt.hosting = &hosting;
   opt.tableTitle = "Babylon 5";

   Report r = Audit(ResolveFolders(in), opt);
   CHECK(r.romName == "genie");
   CHECK(r.status == Status::Broken);
   REQUIRE(r.Count(Severity::Broken) == 1);
   const Finding& f = r.findings.front();
   CHECK(f.kind == Kind::Rom);
   CHECK(f.summary == "Missing ROM genie");
   CHECK(f.hint.find("ROM genie isn't hosted on the table sites; copy genie.zip into") == 0);
   CHECK(f.hint.find((root / "VPinMAME" / "roms").string()) != std::string::npos);
   CHECK(f.action == Action::OpenRomsFolder);
   CHECK(r.Summary() == "Broken: missing ROM genie");
   CHECK(std::string(BadgeText(r.status)) == "BROKEN");
   const LaunchPrompt lp = LaunchCheck(r, true);
   CHECK(lp.ask);
   CHECK(lp.cancelIsDefault);
   CHECK_FALSE(LaunchCheck(r, false).ask);

   // Hosted ROM: offer the Table Browser instead
   RomHosting hosted;
   hosted.catalogLoaded = true;
   hosted.hosted.insert("genie");
   opt.hosting = &hosted;
   r = Audit(ResolveFolders(in), opt);
   CHECK(r.findings.front().action == Action::FindInBrowser);
   CHECK(r.findings.front().hint.find("isn't hosted") == std::string::npos);

   // ROM in the VPinMAME roms folder (upper case name)
   Write(root / "VPinMAME" / "roms" / "GENIE.ZIP", "rom");
   r = Audit(ResolveFolders(in), opt);
   CHECK(r.status == Status::Ok);
   CHECK(std::string(BadgeText(r.status)) == "OK");
   CHECK_FALSE(LaunchCheck(r, true).ask);
   fs::remove(root / "VPinMAME" / "roms" / "GENIE.ZIP");

   // ROM in the table's own pinmame/roms
   Write(table.parent_path() / "pinmame" / "roms" / "genie.zip", "rom");
   CHECK(Audit(ResolveFolders(in), opt).status == Status::Ok);
   fs::remove(table.parent_path() / "pinmame" / "roms" / "genie.zip");

   // ROM in the configured ROMs folder, as .7z
   in.configuredRomsFolder = root / "shared";
   Write(root / "shared" / "genie.7z", "rom");
   CHECK(Audit(ResolveFolders(in), opt).status == Status::Ok);
   fs::remove_all(root);
}

TEST_CASE("TableHealth: script, backglass and pack findings")
{
   const fs::path root = TempRoot("deps");
   MakeScripts(root / "app");
   const std::string script = R"(
      ExecuteGlobal GetTextFile("core.vbs")
      ExecuteGlobal GetTextFile("ledcontrol.vbs")
      Const cGameName = "bk2k"
      LoadVPM "1", "wpc.vbs", 3
      Set B2SController = CreateObject("B2S.Server")
   )";
   const fs::path table = MakeTable(root / "bk", "Black Knight 2000", script);
   Write(root / "app" / "scripts" / "wpc.vbs", "' wpc");
   FolderInputs in;
   in.tablePath = table;
   in.appPath = root / "app";
   Write(root / "roms" / "bk2k.zip", "rom");
   in.configuredRomsFolder = root / "roms";

   Report r = Audit(ResolveFolders(in));
   CHECK(r.status == Status::Warning);
   CHECK(r.Count(Severity::Broken) == 0);
   CHECK(r.Count(Severity::Warning) == 2); // ledcontrol + backglass
   bool led = false, bg = false;
   for (const Finding& f : r.findings)
   {
      if (f.kind == Kind::Script && f.subject == "ledcontrol.vbs")
         led = f.severity == Severity::Warning;
      if (f.kind == Kind::Backglass)
         bg = f.severity == Severity::Warning && f.action == Action::FindInBrowser;
   }
   CHECK(led);
   CHECK(bg);
   CHECK(std::string(BadgeText(r.status)) == "!");

   Write(table.parent_path() / "Black Knight 2000.directb2s", "b2s");
   Write(root / "app" / "scripts" / "ledcontrol.vbs", "' led");
   r = Audit(ResolveFolders(in));
   CHECK(r.status == Status::Ok);

   // Missing core script: broken
   fs::remove(root / "app" / "scripts" / "core.vbs");
   r = Audit(ResolveFolders(in));
   CHECK(r.status == Status::Broken);
   CHECK(r.findings.front().kind == Kind::Script);

   // Script next to the table counts
   Write(table.parent_path() / "core.vbs", "' core");
   CHECK(Audit(ResolveFolders(in)).status == Status::Ok);

   // Lines of the detail section
   fs::remove(table.parent_path() / "Black Knight 2000.directb2s");
   r = Audit(ResolveFolders(in));
   const auto lines = r.Lines();
   REQUIRE(lines.size() >= 3);
   CHECK(lines[0] == "Audit: 1 warning");
   CHECK(lines[1].starts_with("Warning: Backglass"));
   fs::remove_all(root);
}

TEST_CASE("TableHealth: table file sanity")
{
   const fs::path root = TempRoot("sanity");
   Write(root / "bad" / "bad.vpx", "garbage");
   FolderInputs in;
   in.tablePath = root / "bad" / "bad.vpx";
   Report r = Audit(ResolveFolders(in));
   CHECK(r.status == Status::Broken);
   CHECK(r.findings.front().kind == Kind::TableFile);
   in.tablePath = root / "bad" / "gone.vpx";
   CHECK(Audit(ResolveFolders(in)).status == Status::Broken);
   fs::remove_all(root);
}

TEST_CASE("TableHealth: background cache, invalidation and badge state")
{
   const fs::path root = TempRoot("cache");
   const fs::path table = MakeTable(root / "t", "t", kBabylon);
   MakeScripts(root / "app");
   std::atomic<int> runs { 0 };
   AuditCache cache([&](const fs::path& p)
      {
         runs++;
         FolderInputs in;
         in.tablePath = p;
         in.appPath = root / "app";
         return Audit(ResolveFolders(in));
      });
   CHECK(cache.StatusOf(table) == Status::Unknown);
   CHECK(std::string(BadgeText(Status::Unknown)) == "");
   CHECK(std::string(BadgeText(Status::Checking)) == "");
   CHECK(cache.Request(table) == Status::Checking);
   cache.Request(table); // duplicate request while pending: no second run
   cache.WaitIdle();
   REQUIRE(cache.Get(table).has_value());
   CHECK(cache.Get(table)->status == Status::Broken);
   CHECK(cache.StatusOf(table) == Status::Broken);
   CHECK(runs == 1);
   CHECK(cache.Request(table) == Status::Broken); // cached
   CHECK(runs == 1);

   // ROM appears, table unchanged: cached until re-check
   Write(table.parent_path() / "pinmame" / "roms" / "genie.zip", "rom");
   CHECK(cache.Request(table) == Status::Broken);
   cache.Recheck(table);
   cache.WaitIdle();
   CHECK(cache.Get(table)->status == Status::Ok);
   CHECK(runs == 2);

   // Table file changes: invalidated by size / mtime
   Write(table.parent_path() / "t.vbs", std::string(kBabylon) + "\n' changed\n");
   fs::last_write_time(table, fs::last_write_time(table) + std::chrono::seconds(5));
   CHECK_FALSE(cache.Get(table).has_value());
   CHECK(cache.StatusOf(table) == Status::Unknown);
   cache.Request(table);
   cache.WaitIdle();
   CHECK(cache.Get(table).has_value());
   CHECK(runs == 3);

   cache.Clear();
   CHECK_FALSE(cache.Get(table).has_value());
   fs::remove_all(root);
}

TEST_CASE("TableHealth: ROM hosting lookup")
{
   RomHosting h;
   CHECK_FALSE(IsRomHosted(h, "genie").has_value());
   h.catalogLoaded = true;
   h.hosted.insert("bk2k");
   CHECK(IsRomHosted(h, "BK2K") == true);
   CHECK(IsRomHosted(h, "genie") == false);
}

TEST_CASE("TableHealth: audit page refreshes when the background audit finishes or is re-checked")
{
   // Built while checking, result arrives: refresh
   CHECK(AuditViewNeedsRefresh(false, 4, true, 5));
   // Still checking: nothing to refresh
   CHECK_FALSE(AuditViewNeedsRefresh(false, 4, false, 4));
   // Another table finished while this one is still checking: still nothing to show
   CHECK_FALSE(AuditViewNeedsRefresh(false, 4, false, 5));
   // Showing a result that is still current
   CHECK_FALSE(AuditViewNeedsRefresh(true, 5, true, 5));
   // Re-check dropped the result: go back to "checking"
   CHECK(AuditViewNeedsRefresh(true, 5, false, 5));
   // Re-check finished between two frames with a new result
   CHECK(AuditViewNeedsRefresh(true, 5, true, 6));
   // The table file changed and its cached result went stale
   CHECK(AuditViewNeedsRefresh(true, 5, false, 6));
}

TEST_CASE("TableHealth: folders with a backglass / ROM but no table file are incomplete tables")
{
   const fs::path root = TempRoot("incomplete");
   // Real case: Black Knight 2000 folder holding only the directB2S and pinmame/roms/bk2k_l4.zip
   const fs::path bk = root / "Black Knight 2000 (Williams 1989)";
   Write(bk / "Black Knight 2000.directb2s", "b2s");
   Write(bk / "pinmame" / "roms" / "bk2k_l4.zip", "rom");
   // Only a ROM
   Write(root / "Rom Only" / "pinmame" / "roms" / "rom.zip", "rom");
   // Only a backglass
   Write(root / "B2S Only" / "b2s.directb2s", "b2s");
   // Complete table folder: not incomplete
   Write(root / "Complete" / "Complete.vpx", "x");
   Write(root / "Complete" / "Complete.directb2s", "b2s");
   // Empty folder and a group folder holding a complete table: not incomplete
   fs::create_directories(root / "Empty");
   Write(root / "Group" / "Sub" / "Sub.vpx", "x");
   // Asset folders are never tables
   Write(root / "Complete" / "pinmame" / "roms" / "x.zip", "rom");

   const std::vector<IncompleteFolder> found = FindIncompleteTableFolders({ root });
   REQUIRE(found.size() == 3);
   CHECK(found[0].folder.filename() == "B2S Only");
   CHECK(found[0].hasBackglass);
   CHECK_FALSE(found[0].hasRom);
   CHECK(found[1].folder.filename() == "Black Knight 2000 (Williams 1989)");
   CHECK(found[1].hasBackglass);
   CHECK(found[1].hasRom);
   CHECK(found[1].tablePath == bk / "Black Knight 2000 (Williams 1989).vpx");
   CHECK(found[2].folder.filename() == "Rom Only");
   CHECK(found[2].hasRom);
   CHECK_FALSE(found[2].hasBackglass);
   CHECK(IncompleteTablePath(bk) == bk / "Black Knight 2000 (Williams 1989).vpx");

   // The audit of the placeholder table path: broken, with the missing table file finding and Get table file
   FolderInputs in;
   in.tablePath = found[1].tablePath;
   in.appPath = root / "app";
   const Report r = Audit(ResolveFolders(in));
   CHECK(r.status == Status::Broken);
   CHECK(std::string(BadgeText(r.status)) == "BROKEN");
   REQUIRE(r.findings.size() == 1);
   CHECK(r.findings[0].kind == Kind::TableFile);
   CHECK(r.findings[0].summary == "Table file (.vpx) missing: only the backglass/ROM were downloaded");
   CHECK(r.findings[0].action == Action::GetTableFile);
   CHECK(r.findings[0].browserQuery == "Black Knight 2000 (Williams 1989)");
   CHECK(LaunchCheck(r, true).ask);

   FolderInputs romOnly;
   romOnly.tablePath = root / "Rom Only" / "Rom Only.vpx";
   const Report rr = Audit(ResolveFolders(romOnly));
   REQUIRE(rr.findings.size() == 1);
   CHECK(rr.findings[0].summary == "Table file (.vpx) missing: only the ROM was downloaded");

   // Check Downloads wording
   CHECK(IncompleteImportSummary(bk) == "Already imported: ROM, backglass. Missing: table file (.vpx)");
   CHECK(IncompleteImportSummary(root / "B2S Only") == "Already imported: backglass. Missing: table file (.vpx)");
   CHECK(IncompleteImportSummary(root / "Rom Only") == "Already imported: ROM. Missing: table file (.vpx)");
   CHECK(IncompleteImportSummary(root / "Complete").empty());
   CHECK(IncompleteImportSummary(root / "Empty").empty());

   // The background cache keeps the result of a missing table file (badge stays BROKEN) until the folder changes
   AuditCache cache([&](const fs::path& p)
      {
         FolderInputs fi;
         fi.tablePath = p;
         return Audit(ResolveFolders(fi));
      });
   cache.Request(found[1].tablePath);
   cache.WaitIdle();
   REQUIRE(cache.Get(found[1].tablePath).has_value());
   CHECK(cache.StatusOf(found[1].tablePath) == Status::Broken);
   CHECK(cache.Request(found[1].tablePath) == Status::Broken);

   // The table file arrives: the folder is no longer incomplete
   Write(bk / "Black Knight 2000 (Williams 1989).vpx", "not really a table");
   CHECK(FindIncompleteTableFolders({ root }).size() == 2);
   CHECK(IncompleteImportSummary(bk).empty());
   CHECK_FALSE(cache.Get(found[1].tablePath).has_value());
   fs::remove_all(root);
}

TEST_CASE("TableHealth: backglass-only / ROM-only imports report that the table file is still needed")
{
   const fs::path root = TempRoot("b2sonly");
   // The four cabinet folders: backglass-only zips plus ROMs, no .vpx
   const char* names[] = { "GoldenEye", "Big Trouble in Little China", "Black Knight", "Black Knight 2000 (Williams 1989)" };
   for (const char* n : names)
   {
      const fs::path f = root / n;
      Write(f / (std::string(n) + ".directb2s"), "b2s");
      Write(f / "pinmame" / "roms" / "rom.zip", "rom");
   }
   const std::vector<IncompleteFolder> found = FindIncompleteTableFolders({ root });
   REQUIRE(found.size() == 4);
   for (const IncompleteFolder& f : found)
   {
      FolderInputs in;
      in.tablePath = f.tablePath;
      const Report r = Audit(ResolveFolders(in));
      CHECK(r.status == Status::Broken);
      REQUIRE(!r.findings.empty());
      CHECK(r.findings[0].summary == "Table file (.vpx) missing: only the backglass/ROM were downloaded");
      CHECK(r.findings[0].action == Action::GetTableFile);
      CHECK(MissingTableFileImportMessage(f.folder) == "Imported backglass and ROM; table file (.vpx) still needed");
   }
   const fs::path b2s = root / "OnlyB2S";
   Write(b2s / "x.directb2s", "b2s");
   CHECK(MissingTableFileImportMessage(b2s) == "Imported backglass; table file (.vpx) still needed");
   const fs::path rom = root / "OnlyRom";
   Write(rom / "pinmame" / "roms" / "x.zip", "rom");
   CHECK(MissingTableFileImportMessage(rom) == "Imported ROM; table file (.vpx) still needed");
   // A folder with its table file: the normal import message stays
   const fs::path ok = root / "Complete";
   Write(ok / "Complete.vpx", "x");
   Write(ok / "Complete.directb2s", "b2s");
   CHECK(MissingTableFileImportMessage(ok).empty());
   CHECK_FALSE(FolderLacksTableFile(ok));
   CHECK(FolderLacksTableFile(b2s));
   fs::remove_all(root);
}
