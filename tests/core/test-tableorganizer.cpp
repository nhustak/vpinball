// license:GPLv3+

// Table organizer: delete scope (own folder vs shared folder), shared asset protection, Recycle Bin vs
// permanent (network) deletion, moving a table folder with its assets, loose tables getting a folder of
// their own with the shared asset folders copied, name collisions, cross-volume moves (copy, verify,
// delete), offline folders, the group rules (new / rename / delete only when empty or after moving the
// content up), and the filesystem executor on temporary folders.

#include "utils/TableOrganizer.h"
#include "utils/CollectionsModel.h"

#include "doctest.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

using namespace VPX::Organizer;
namespace fs = std::filesystem;

namespace
{
bool Has(const std::vector<std::string>& lines, const std::string& part)
{
   return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; });
}

const auto kNothingExists = [](const std::string&) { return false; };

FolderListing Listing(std::string folder, std::vector<std::string> files)
{
   FolderListing l;
   l.folder = std::move(folder);
   l.files = std::move(files);
   return l;
}

// Temporary folder tree, removed at the end of the test
struct TempDir
{
   fs::path root;
   TempDir()
   {
      root = fs::temp_directory_path() / ("vpx-organizer-" + std::to_string(std::rand()) + "-" + std::to_string(reinterpret_cast<uintptr_t>(this)));
      fs::remove_all(root);
      fs::create_directories(root);
   }
   ~TempDir()
   {
      std::error_code ec;
      fs::remove_all(root, ec);
   }
   std::string Path(const std::string& rel) const { return (root / rel).string(); }
   void File(const std::string& rel, const std::string& content = "x") const
   {
      fs::create_directories((root / rel).parent_path());
      std::ofstream(root / rel, std::ios::binary) << content;
   }
   bool Exists(const std::string& rel) const { return fs::exists(root / rel); }
};
}

TEST_CASE("Organizer: path helpers")
{
   CHECK(IsNetworkPath("\\\\stormnas\\Backup"));
   CHECK(IsNetworkPath("//nas/share"));
   CHECK_FALSE(IsNetworkPath("C:\\Tables"));
   CHECK(VolumeKey("C:\\Tables\\x") == "c:");
   CHECK(VolumeKey("c:/x") == "c:");
   CHECK(VolumeKey("\\\\StormNas\\Backup\\VPinball_Tables") == "\\\\stormnas\\backup");
   CHECK(VolumeKey("\\\\StormNas\\Other") != VolumeKey("\\\\StormNas\\Backup"));
   CHECK(VolumeKey("/tmp/x") == "/");
   CHECK(IsInside("C:\\T\\A\\a.vpx", "c:/t"));
   CHECK(IsInside("C:\\T", "C:\\T\\"));
   CHECK_FALSE(IsInside("C:\\Tables", "C:\\T"));
   CHECK_FALSE(IsInside("C:\\T", ""));
   CHECK(IsTableAssetFolder("PinMAME"));
   CHECK(IsTableAssetFolder("pupvideos"));
   CHECK_FALSE(IsTableAssetFolder("medias"));
   CHECK(JoinPath("C:\\T", "A") == "C:\\T\\A");
   CHECK(JoinPath("C:\\T\\", "A") == "C:\\T\\A");
   CHECK(FileName("C:\\T\\A\\") == "A");
   CHECK(Stem("C:\\T\\A\\Airwolf (Bally 1980).vpx") == "Airwolf (Bally 1980)");
   CHECK(Stem(".hidden") == ".hidden");
}

TEST_CASE("Organizer: delete a table in its own folder removes the whole folder, assets included")
{
   Context ctx;
   ctx.roots = { "C:\\T" };
   ctx.otherTables = { "C:\\T\\Xenon\\Xenon.vpx", "C:\\T\\Airwolf\\Airwolf.vpx" };
   ctx.sharedFolders = { "D:\\Roms" };
   const FolderListing folder = Listing("C:\\T\\Airwolf", { "Airwolf.vpx", "Airwolf.directb2s", "Airwolf.ini", "Airwolf.info", "pinmame\\roms\\airwolf.zip",
      "pinmame\\nvram\\airwolf.nv", "pinmame\\altsound\\airwolf\\a.ogg", "pupvideos\\airwolf\\v.mp4", "medias\\(Wheel) Airwolf.png" });
   ctx.mediaFiles = { "C:\\T\\Airwolf\\medias\\(Wheel) Airwolf.png", "C:\\T\\medias\\(Backglass) Airwolf.png" };
   const DeletePlan plan = PlanDeleteTable("C:\\T\\Airwolf\\Airwolf.vpx", false, folder, ctx);
   CHECK(plan.CanRun());
   CHECK(plan.mode == DeleteMode::TableFolder);
   CHECK(plan.remove == std::vector<std::string> { "C:\\T\\Airwolf", "C:\\T\\medias\\(Backglass) Airwolf.png" });
   CHECK_FALSE(plan.permanent);
   CHECK(Has(plan.lines, "Airwolf.directb2s"));
   CHECK(Has(plan.lines, "Airwolf.ini"));
   CHECK(Has(plan.lines, "pinmame\\ (3 files"));
   CHECK(Has(plan.lines, "pupvideos\\ (1 file"));
   CHECK(Has(plan.lines, "Media: (Backglass) Airwolf.png"));
   CHECK(Has(plan.kept, "used only by this table"));
   CHECK(Has(plan.kept, "D:\\Roms is never touched"));
}

TEST_CASE("Organizer: delete a table sharing its folder removes only its own files, never the shared assets")
{
   Context ctx;
   ctx.roots = { "C:\\T" };
   ctx.otherTables = { "C:\\T\\Mixed\\Two.vpx" };
   const FolderListing folder = Listing("C:\\T\\Mixed", { "One.vpx", "One.directb2s", "one.INI", "One.info", "Two.vpx", "Two.directb2s", "One extra.txt",
      "pinmame\\roms\\one.zip", "pinmame\\roms\\two.zip", "altcolor\\one\\pin2dmd.pal" });
   const DeletePlan plan = PlanDeleteTable("C:\\T\\Mixed\\One.vpx", false, folder, ctx);
   CHECK(plan.CanRun());
   CHECK(plan.mode == DeleteMode::TableFiles);
   const std::set<std::string> removed(plan.remove.begin(), plan.remove.end());
   CHECK(removed == std::set<std::string> { "C:\\T\\Mixed\\One.vpx", "C:\\T\\Mixed\\One.directb2s", "C:\\T\\Mixed\\one.INI", "C:\\T\\Mixed\\One.info" });
   CHECK(Has(plan.kept, "shared with 1 other table"));
   CHECK(Has(plan.kept, "C:\\T\\Mixed\\pinmame is shared and kept"));
   CHECK(Has(plan.kept, "C:\\T\\Mixed\\altcolor is shared and kept"));

   // A loose table directly in a root: never the root folder
   ctx.otherTables.clear();
   const DeletePlan rootPlan = PlanDeleteTable("C:\\T\\Loose.vpx", false, Listing("C:\\T", { "Loose.vpx", "Loose.directb2s", "pinmame\\roms\\x.zip" }), ctx);
   CHECK(rootPlan.mode == DeleteMode::TableFiles);
   CHECK(std::find(rootPlan.remove.begin(), rootPlan.remove.end(), "C:\\T") == rootPlan.remove.end());
   CHECK(rootPlan.remove.size() == 2);
   CHECK(Has(rootPlan.kept, "directly in a table folder"));

   // A folder holding the configured ROMs folder is never removed as a whole
   ctx.sharedFolders = { "C:\\T\\Solo\\roms" };
   const DeletePlan sharedPlan = PlanDeleteTable("C:\\T\\Solo\\Solo.vpx", false, Listing("C:\\T\\Solo", { "Solo.vpx", "roms\\a.zip" }), ctx);
   CHECK(sharedPlan.mode == DeleteMode::TableFiles);
   CHECK(sharedPlan.remove == std::vector<std::string> { "C:\\T\\Solo\\Solo.vpx" });
}

TEST_CASE("Organizer: delete blockers and network folders")
{
   Context ctx;
   ctx.roots = { "\\\\stormnas\\Backup\\VPinball_Tables" };
   FolderListing offline = Listing("\\\\stormnas\\Backup\\VPinball_Tables\\X", {});
   offline.reachable = false;
   const DeletePlan p1 = PlanDeleteTable("\\\\stormnas\\Backup\\VPinball_Tables\\X\\X.vpx", false, offline, ctx);
   CHECK_FALSE(p1.CanRun());
   CHECK(Has(p1.blockers, "not reachable"));
   const DeletePlan p2 = PlanDeleteTable("\\\\stormnas\\Backup\\VPinball_Tables\\X\\X.vpx", false, Listing("\\\\stormnas\\Backup\\VPinball_Tables\\X", { "X.vpx" }), ctx);
   CHECK(p2.CanRun());
   CHECK(p2.permanent); // Network folders have no Recycle Bin: the dialog says so
   const DeletePlan p3 = PlanDeleteTable("\\\\stormnas\\Backup\\VPinball_Tables\\X\\X.vpx", false, Listing("\\\\stormnas\\Backup\\VPinball_Tables\\X", { "Y.vpx" }), ctx);
   CHECK(Has(p3.blockers, "not found"));
   const DeletePlan p4 = PlanDeleteTable("E:\\Other\\X.vpx", false, Listing("E:\\Other", { "X.vpx" }), ctx);
   CHECK(Has(p4.blockers, "not inside a configured table folder"));
}

TEST_CASE("Organizer: move a table folder with everything in it")
{
   Context ctx;
   ctx.roots = { "C:\\T" };
   ctx.otherTables = { "C:\\T\\Stern\\Deadpool\\Deadpool.vpx" };
   const FolderListing folder = Listing("C:\\T\\Airwolf", { "Airwolf.vpx", "Airwolf.directb2s", "Airwolf.ini", "Airwolf.info", "pinmame\\roms\\airwolf.zip",
      "pinmame\\altsound\\airwolf\\a.ogg", "pinmame\\altcolor\\airwolf\\p.pal", "pupvideos\\airwolf\\v.mp4" });
   const MovePlan plan = PlanMoveTable("C:\\T\\Airwolf\\Airwolf.vpx", false, folder, "C:\\T\\Bally", true, ctx, kNothingExists);
   REQUIRE(plan.CanRun());
   CHECK(plan.steps == std::vector<MoveStep> { { "C:\\T\\Airwolf", "C:\\T\\Bally\\Airwolf", false } });
   CHECK(plan.newTablePath == "C:\\T\\Bally\\Airwolf\\Airwolf.vpx");
   CHECK_FALSE(plan.crossVolume);
   CHECK(Has(plan.lines, "pinmame\\ (3 files"));
   CHECK(Has(plan.lines, "pupvideos\\"));
   CHECK(Has(plan.lines, "Airwolf.info")); // Favorites and play stats travel with the table
   // Same group, into itself, offline
   CHECK(Has(PlanMoveTable("C:\\T\\Airwolf\\Airwolf.vpx", false, folder, "C:\\T", true, ctx, kNothingExists).blockers, "already in this group"));
   CHECK(Has(PlanMoveTable("C:\\T\\Airwolf\\Airwolf.vpx", false, folder, "C:\\T\\Airwolf\\Sub", true, ctx, kNothingExists).blockers, "into itself"));
   CHECK(Has(PlanMoveTable("C:\\T\\Airwolf\\Airwolf.vpx", false, folder, "C:\\T\\Bally", false, ctx, kNothingExists).blockers, "not reachable"));
   CHECK(Has(PlanMoveTable("C:\\T\\Airwolf\\Airwolf.vpx", false, folder, "E:\\Elsewhere", true, ctx, kNothingExists).blockers, "not inside a configured table folder"));
}

TEST_CASE("Organizer: move collisions and cross-volume moves")
{
   Context ctx;
   ctx.roots = { "C:\\T", "\\\\stormnas\\Backup\\VPinball_Tables" };
   const FolderListing folder = Listing("C:\\T\\Airwolf", { "Airwolf.vpx" });
   std::set<std::string> existing { "\\\\stormnas\\Backup\\VPinball_Tables\\Bally\\Airwolf", "\\\\stormnas\\Backup\\VPinball_Tables\\Bally\\Airwolf (2)" };
   const auto exists = [&existing](const std::string& p) { return existing.contains(p); };
   const MovePlan plan = PlanMoveTable("C:\\T\\Airwolf\\Airwolf.vpx", false, folder, "\\\\stormnas\\Backup\\VPinball_Tables\\Bally", true, ctx, exists);
   REQUIRE(plan.CanRun());
   CHECK(plan.destinationFolder == "\\\\stormnas\\Backup\\VPinball_Tables\\Bally\\Airwolf (3)");
   CHECK(Has(plan.warnings, "renamed Airwolf (3)"));
   CHECK(plan.crossVolume);
   CHECK(Has(plan.warnings, "copied, verified"));
   CHECK(UniqueName("C:\\T", "A", kNothingExists) == "A");
   CHECK(UniqueName("C:\\T", "A", [](const std::string&) { return true; }) == "A (moved)");
}

TEST_CASE("Organizer: moving a loose table gives it a folder and keeps the shared assets resolvable")
{
   Context ctx;
   ctx.roots = { "C:\\T" };
   ctx.otherTables = { "C:\\T\\Two.vpx" };
   ctx.mediaFiles = { "C:\\T\\medias\\(Wheel) One.png" };
   const FolderListing folder = Listing("C:\\T", { "One.vpx", "One.directb2s", "One.ini", "Two.vpx", "pinmame\\roms\\one.zip", "pupvideos\\one\\v.mp4" });
   MovePlan plan = PlanMoveTable("C:\\T\\One.vpx", false, folder, "C:\\T\\Bally", true, ctx, kNothingExists);
   REQUIRE(plan.CanRun());
   CHECK(plan.destinationFolder == "C:\\T\\Bally\\One");
   CHECK(plan.newTablePath == "C:\\T\\Bally\\One\\One.vpx");
   const std::vector<MoveStep> expected { { "C:\\T\\One.vpx", "C:\\T\\Bally\\One\\One.vpx", false }, { "C:\\T\\One.directb2s", "C:\\T\\Bally\\One\\One.directb2s", false },
      { "C:\\T\\One.ini", "C:\\T\\Bally\\One\\One.ini", false }, { "C:\\T\\medias\\(Wheel) One.png", "C:\\T\\Bally\\One\\medias\\(Wheel) One.png", false },
      { "C:\\T\\pinmame", "C:\\T\\Bally\\One\\pinmame", true }, { "C:\\T\\pupvideos", "C:\\T\\Bally\\One\\pupvideos", true } };
   CHECK(plan.steps == expected);
   CHECK(Has(plan.warnings, "pinmame\\ folder is copied (not moved)"));
   // With a configured ROMs folder, pinmame is not needed next to the table (PUP packs still are)
   ctx.globalRomsFolder = true;
   plan = PlanMoveTable("C:\\T\\One.vpx", false, folder, "C:\\T\\Bally", true, ctx, kNothingExists);
   CHECK(std::none_of(plan.steps.begin(), plan.steps.end(), [](const MoveStep& s) { return s.from == "C:\\T\\pinmame"; }));
   CHECK(std::any_of(plan.steps.begin(), plan.steps.end(), [](const MoveStep& s) { return s.from == "C:\\T\\pupvideos" && s.copy; }));
   CHECK(Has(plan.warnings, "configured ROMs Folder"));
   CHECK(Has(PlanMoveTable("C:\\T\\One.vpx", false, folder, "C:\\T", true, ctx, kNothingExists).blockers, "already in this group"));
}

TEST_CASE("Organizer: group names and plans")
{
   CHECK(ValidateGroupName("Williams").empty());
   CHECK(ValidateGroupName("80s Classics").empty());
   CHECK_FALSE(ValidateGroupName("").empty());
   CHECK_FALSE(ValidateGroupName("a/b").empty());
   CHECK_FALSE(ValidateGroupName("a:b").empty());
   CHECK_FALSE(ValidateGroupName("what?").empty());
   CHECK_FALSE(ValidateGroupName("trailing.").empty());
   CHECK_FALSE(ValidateGroupName("trailing ").empty());
   CHECK_FALSE(ValidateGroupName(" leading").empty());
   CHECK_FALSE(ValidateGroupName("CON").empty());
   CHECK_FALSE(ValidateGroupName("com1.txt").empty());
   CHECK_FALSE(ValidateGroupName("pinmame").empty());
   CHECK_FALSE(ValidateGroupName(std::string(121, 'a')).empty());

   GroupPlan p = PlanNewGroup("C:\\T", "Williams", kNothingExists);
   CHECK(p.CanRun());
   CHECK(p.create == "C:\\T\\Williams");
   CHECK_FALSE(PlanNewGroup("C:\\T", "Williams", [](const std::string&) { return true; }).CanRun());
   CHECK_FALSE(PlanNewGroup("C:\\T", "bad|name", kNothingExists).CanRun());

   p = PlanRenameGroup("C:\\T\\Old", false, "New", kNothingExists);
   CHECK(p.CanRun());
   CHECK(p.renameTo == "C:\\T\\New");
   CHECK_FALSE(PlanRenameGroup("C:\\T", true, "New", kNothingExists).CanRun()); // Roots
   CHECK_FALSE(PlanRenameGroup("C:\\T\\Old", false, "Old", kNothingExists).CanRun());
   CHECK_FALSE(PlanRenameGroup("C:\\T\\Old", false, "Taken", [](const std::string& s) { return s == "C:\\T\\Taken"; }).CanRun());
   CHECK(PlanRenameGroup("C:\\T\\old", false, "Old", [](const std::string&) { return true; }).CanRun()); // Case only rename of itself

   // Empty group: deleted as is
   p = PlanDeleteGroup("C:\\T\\Empty", false, { "Sub" }, false, false, kNothingExists);
   CHECK(p.CanRun());
   CHECK(p.steps.empty());
   CHECK(p.removeFolder == "C:\\T\\Empty");
   // Non empty: refused unless the content moves up (confirmed), with collisions renamed
   CHECK_FALSE(PlanDeleteGroup("C:\\T\\Full", false, { "A", "B" }, true, false, kNothingExists).CanRun());
   p = PlanDeleteGroup("C:\\T\\Full", false, { "A", "B", "Loose.vpx" }, true, true, [](const std::string& s) { return s == "C:\\T\\A"; });
   REQUIRE(p.CanRun());
   CHECK(p.steps
      == std::vector<MoveStep> { { "C:\\T\\Full\\A", "C:\\T\\A (2)", false }, { "C:\\T\\Full\\B", "C:\\T\\B", false }, { "C:\\T\\Full\\Loose.vpx", "C:\\T\\Loose.vpx", false } });
   CHECK(Has(p.lines, "renamed A (2)"));
   CHECK_FALSE(PlanDeleteGroup("C:\\T", true, {}, false, false, kNothingExists).CanRun());
   CHECK(PlanDeleteGroup("\\\\nas\\s\\G", false, {}, false, false, kNothingExists).permanent);
}

TEST_CASE("Organizer: executor on real folders (move with assets, stats travel, collisions, groups, delete)")
{
   TempDir tmp;
   tmp.File("Tables/Airwolf/Airwolf.vpx", "table");
   tmp.File("Tables/Airwolf/Airwolf.directb2s", "b2s");
   tmp.File("Tables/Airwolf/Airwolf.info", "{\"User\":{\"Favorite\":true,\"StartCount\":12}}");
   tmp.File("Tables/Airwolf/pinmame/roms/airwolf.zip", "rom");
   tmp.File("Tables/Mixed/One.vpx", "1");
   tmp.File("Tables/Mixed/One.ini", "ini");
   tmp.File("Tables/Mixed/Two.vpx", "2");
   tmp.File("Tables/Mixed/pinmame/roms/one.zip", "r1");
   fs::create_directories(tmp.root / "Tables" / "Bally");
   const std::string root = tmp.Path("Tables");

   // Group folders: table folders are listed but their asset folders are not groups
   std::vector<std::string> unreachable;
   const std::vector<std::string> folders = ListGroupFolders({ root, tmp.Path("missing") }, &unreachable);
   CHECK(unreachable == std::vector<std::string> { tmp.Path("missing") });
   CHECK(std::any_of(folders.begin(), folders.end(), [&](const std::string& f) { return f == tmp.Path("Tables/Bally"); }));
   CHECK(std::none_of(folders.begin(), folders.end(), [](const std::string& f) { return f.find("pinmame") != std::string::npos; }));

   Context ctx;
   ctx.roots = { root };
   ctx.otherTables = { tmp.Path("Tables/Mixed/One.vpx"), tmp.Path("Tables/Mixed/Two.vpx") };
   // Move the Airwolf table folder: assets and the .info (favorite, play count) go with it
   const FolderListing listing = ListFolder(tmp.Path("Tables/Airwolf"));
   CHECK(listing.reachable);
   CHECK(listing.files.size() == 4);
   MovePlan move = PlanMoveTable(tmp.Path("Tables/Airwolf/Airwolf.vpx"), false, listing, tmp.Path("Tables/Bally"), true, ctx, PathExists);
   REQUIRE(move.CanRun());
   CHECK(ExecuteMove(move).ok);
   CHECK(tmp.Exists("Tables/Bally/Airwolf/Airwolf.vpx"));
   CHECK(tmp.Exists("Tables/Bally/Airwolf/pinmame/roms/airwolf.zip"));
   CHECK(tmp.Exists("Tables/Bally/Airwolf/Airwolf.info"));
   CHECK_FALSE(tmp.Exists("Tables/Airwolf"));

   // A collision at the target gets a unique name
   tmp.File("Tables/Airwolf/Airwolf.vpx", "another");
   move = PlanMoveTable(tmp.Path("Tables/Airwolf/Airwolf.vpx"), false, ListFolder(tmp.Path("Tables/Airwolf")), tmp.Path("Tables/Bally"), true, ctx, PathExists);
   REQUIRE(move.CanRun());
   CHECK(ExecuteMove(move).ok);
   CHECK(tmp.Exists("Tables/Bally/Airwolf (2)/Airwolf.vpx"));

   // Loose table: own folder, shared pinmame copied (the other table keeps it)
   ctx.otherTables = { tmp.Path("Tables/Mixed/Two.vpx") };
   move = PlanMoveTable(tmp.Path("Tables/Mixed/One.vpx"), false, ListFolder(tmp.Path("Tables/Mixed")), tmp.Path("Tables/Bally"), true, ctx, PathExists);
   REQUIRE(move.CanRun());
   CHECK(ExecuteMove(move).ok);
   CHECK(tmp.Exists("Tables/Bally/One/One.vpx"));
   CHECK(tmp.Exists("Tables/Bally/One/One.ini"));
   CHECK(tmp.Exists("Tables/Bally/One/pinmame/roms/one.zip"));
   CHECK(tmp.Exists("Tables/Mixed/pinmame/roms/one.zip"));
   CHECK(tmp.Exists("Tables/Mixed/Two.vpx"));
   CHECK_FALSE(tmp.Exists("Tables/Mixed/One.vpx"));

   // A failing step rolls the previous ones back
   tmp.File("Tables/Mixed/Three.vpx", "3");
   tmp.File("Tables/Mixed/Three.ini", "i");
   MovePlan broken;
   broken.destinationFolder = tmp.Path("Tables/Bally/Three");
   broken.steps = { { tmp.Path("Tables/Mixed/Three.vpx"), tmp.Path("Tables/Bally/Three/Three.vpx"), false }, { tmp.Path("Tables/Mixed/Nope.ini"), tmp.Path("Tables/Bally/Three/Nope.ini"), false } };
   CHECK_FALSE(ExecuteMove(broken).ok);
   CHECK(tmp.Exists("Tables/Mixed/Three.vpx"));
   CHECK_FALSE(tmp.Exists("Tables/Bally/Three"));

   // Copy + verify + delete (the path used across volumes)
   tmp.File("Src/Folder/a.bin", "aaaa");
   tmp.File("Src/Folder/sub/b.bin", "bb");
   CHECK(CopyPath(tmp.Path("Src/Folder"), tmp.Path("Dst/Folder")).ok);
   CHECK(VerifyCopy(tmp.Path("Src/Folder"), tmp.Path("Dst/Folder")));
   tmp.File("Dst/Folder/sub/b.bin", "different size");
   CHECK_FALSE(VerifyCopy(tmp.Path("Src/Folder"), tmp.Path("Dst/Folder")));
   CHECK_FALSE(CopyPath(tmp.Path("Src/Folder"), tmp.Path("Dst/Folder")).ok); // Never overwrites
   CHECK_FALSE(MovePath(tmp.Path("Src/Nope"), tmp.Path("Dst/Nope")).ok);

   // Groups: create, rename, refuse to delete a non empty one, move its content up, delete the empty one
   GroupPlan g = PlanNewGroup(root, "Williams", PathExists);
   REQUIRE(g.CanRun());
   CHECK(ExecuteGroup(g).ok);
   CHECK(fs::is_directory(tmp.root / "Tables" / "Williams"));
   CHECK_FALSE(PlanNewGroup(root, "Williams", PathExists).CanRun());
   g = PlanRenameGroup(tmp.Path("Tables/Williams"), false, "Williams DMD", PathExists);
   REQUIRE(g.CanRun());
   CHECK(ExecuteGroup(g).ok);
   CHECK(fs::is_directory(tmp.root / "Tables" / "Williams DMD"));
   g = PlanDeleteGroup(tmp.Path("Tables/Williams DMD"), false, ListEntries(tmp.Path("Tables/Williams DMD")), false, false, PathExists);
   CHECK(ExecuteGroup(g).ok);
   CHECK_FALSE(tmp.Exists("Tables/Williams DMD"));
   const FolderListing bally = ListFolder(tmp.Path("Tables/Bally"));
   g = PlanDeleteGroup(tmp.Path("Tables/Bally"), false, ListEntries(tmp.Path("Tables/Bally")), !bally.files.empty(), true, PathExists);
   REQUIRE(g.CanRun());
   CHECK(ExecuteGroup(g).ok);
   CHECK(tmp.Exists("Tables/Airwolf/Airwolf.vpx"));     // Free name at the parent: kept
   CHECK(tmp.Exists("Tables/Airwolf (2)/Airwolf.vpx"));
   CHECK(tmp.Exists("Tables/One/One.vpx"));
   CHECK_FALSE(tmp.Exists("Tables/Bally"));
   // The executor refuses to remove a group folder that still holds files
   tmp.File("Tables/Busy/file.txt");
   GroupPlan busy;
   busy.removeFolder = tmp.Path("Tables/Busy");
   CHECK_FALSE(ExecuteGroup(busy).ok);
   CHECK(tmp.Exists("Tables/Busy/file.txt"));

   // Delete a table folder (permanently here: the Recycle Bin is Windows only)
   tmp.File("Tables/Gone/Gone.vpx");
   tmp.File("Tables/Gone/pinmame/roms/gone.zip");
   ctx.otherTables.clear();
   DeletePlan del = PlanDeleteTable(tmp.Path("Tables/Gone/Gone.vpx"), false, ListFolder(tmp.Path("Tables/Gone")), ctx);
   REQUIRE(del.CanRun());
   CHECK(del.mode == DeleteMode::TableFolder);
   del.permanent = true;
   CHECK(ExecuteDelete(del).ok);
   CHECK_FALSE(tmp.Exists("Tables/Gone"));
   CHECK_FALSE(ExecuteDelete(DeletePlan {}).ok);
   CHECK_FALSE(ListFolder(tmp.Path("nope")).reachable);
}

TEST_CASE("Utility tables: Mark as utility and Unmark move the table and its companions with the organizer")
{
   namespace Col = VPX::Collections;
   TempDir tmp;
   tmp.File("Tables/Nudge Test/Nudge Test.vpx", "table");
   tmp.File("Tables/Nudge Test/Nudge Test.directb2s", "b2s");
   tmp.File("Tables/Nudge Test/Nudge Test.ini", "ini");
   tmp.File("Tables/Nudge Test/pinmame/roms/nudge.zip", "rom");
   tmp.File("Tables/AFM/AFM.vpx", "afm");
   const std::string root = tmp.Path("Tables");
   const std::vector<std::string> roots { root };
   Context ctx;
   ctx.roots = roots;

   // Mark: into <root>/Utility (created when missing)
   Col::UtilityMoveTarget target = Col::UtilityTargetOf(tmp.Path("Tables/Nudge Test/Nudge Test.vpx"), roots, "Utility", {});
   CHECK(target.root == root);
   CHECK_FALSE(target.inUtilityFolder);
   fs::create_directories(target.utilityFolder);
   MovePlan mark = PlanMoveTable(tmp.Path("Tables/Nudge Test/Nudge Test.vpx"), false, ListFolder(tmp.Path("Tables/Nudge Test")), target.utilityFolder, PathExists(target.utilityFolder), ctx, PathExists);
   REQUIRE(mark.CanRun());
   CHECK(ExecuteMove(mark).ok);
   CHECK(tmp.Exists("Tables/Utility/Nudge Test/Nudge Test.vpx"));
   CHECK(tmp.Exists("Tables/Utility/Nudge Test/Nudge Test.directb2s"));
   CHECK(tmp.Exists("Tables/Utility/Nudge Test/Nudge Test.ini"));
   CHECK(tmp.Exists("Tables/Utility/Nudge Test/pinmame/roms/nudge.zip"));
   CHECK_FALSE(tmp.Exists("Tables/Nudge Test"));
   CHECK(Col::IsUtilityTable(mark.newTablePath, roots, "Utility", {}));

   // Unmark: back to the root
   target = Col::UtilityTargetOf(mark.newTablePath, roots, "Utility", {}, ListGroupFolders(roots));
   CHECK(target.inUtilityFolder);
   CHECK(target.utilityFolder == tmp.Path("Tables/Utility"));
   MovePlan unmark = PlanMoveTable(mark.newTablePath, false, ListFolder(tmp.Path("Tables/Utility/Nudge Test")), target.root, true, ctx, PathExists);
   REQUIRE(unmark.CanRun());
   CHECK(ExecuteMove(unmark).ok);
   CHECK(tmp.Exists("Tables/Nudge Test/Nudge Test.vpx"));
   CHECK(tmp.Exists("Tables/Nudge Test/Nudge Test.directb2s"));
   CHECK(tmp.Exists("Tables/Nudge Test/pinmame/roms/nudge.zip"));
   CHECK_FALSE(tmp.Exists("Tables/Utility/Nudge Test"));
   CHECK_FALSE(Col::IsUtilityTable(unmark.newTablePath, roots, "Utility", {}));
   CHECK(tmp.Exists("Tables/AFM/AFM.vpx"));
}
