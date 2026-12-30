// license:GPLv3+

#pragma once

// Table organizer: the disk side of the Collections home's management actions. Folder groups mirror
// the table folders, so organizing in the frontend organizes the disk:
// - Delete Table: the table's own folder (one folder per table layout) or, for a table sharing its
//   folder, only its own files. Shared assets (the configured ROMs / PUP folders, the pinmame / altsound /
//   altcolor / pupvideos folders of a folder shared by several tables) are never removed.
// - Move Table: the whole table folder moves (its pinmame/roms, altsound, altcolor, pupvideos, .directb2s,
//   .ini and .info come along, so ROMs stay resolvable relative to the table). A loose table gets a folder of
//   its own in the target group, and the shared asset folders it relied on are copied, never moved.
// - New / Rename / Delete Group: create, rename, delete (empty) folders, or move a group's content up first.
//
// Planning is pure (works on folder listings, unit tested); the executor uses std::filesystem (tested
// with temporary folders), copies + verifies + deletes across volumes, and sends deletions to the
// Recycle Bin on Windows (network folders have none: the plan says the deletion is permanent).

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace VPX::Organizer
{

// Recursive listing of a folder: file paths relative to it ('\\' or '/' separated)
struct FolderListing
{
   std::string folder;
   std::vector<std::string> files;
   bool reachable = true;
};

struct Context
{
   std::vector<std::string> roots;          // Configured table folders
   std::vector<std::string> otherTables;    // Every other table of the library (UTF-8 paths)
   std::vector<std::string> sharedFolders;  // Configured ROMs / PUP videos folders (shared by every table)
   std::vector<std::string> mediaFiles;     // This table's frontend media files (may sit in a shared media folder)
   bool globalRomsFolder = false;           // A ROMs Folder is configured: tables do not resolve ROMs from their own folder
};

bool IsNetworkPath(std::string_view path);
// Volume of a path: "c:" for drive paths, "\\\\server\\share" (lower case) for UNC paths, empty when relative
std::string VolumeKey(std::string_view path);
// Whether path is folder or inside it (case insensitive, separator agnostic)
bool IsInside(std::string_view path, std::string_view folder);
// Folder names of the table assets resolved relative to the table (pinmame, altsound, altcolor, pupvideos)
bool IsTableAssetFolder(std::string_view name);
std::string JoinPath(std::string_view base, std::string_view name);
std::string FileName(std::string_view path);
std::string Stem(std::string_view path);

// Delete -----------------------------------------------------------------------------------------

enum class DeleteMode : uint8_t
{
   TableFolder, // The table's own folder, with everything in it
   TableFiles,  // Only the table's own files (same file name stem) and medias: the folder is shared
};

struct DeletePlan
{
   DeleteMode mode = DeleteMode::TableFiles;
   std::string folder;               // Folder of the table
   std::vector<std::string> remove;  // Absolute paths to remove (the folder itself in TableFolder mode)
   std::vector<std::string> lines;   // What will be removed, for the confirmation dialog
   std::vector<std::string> kept;    // Shared items that are kept, for the confirmation dialog
   std::vector<std::string> blockers;
   bool permanent = false;           // Network folder: no Recycle Bin
   bool CanRun() const { return blockers.empty() && !remove.empty(); }
};

DeletePlan PlanDeleteTable(const std::string& tablePath, bool isPack, const FolderListing& folder, const Context& context);

// Move -------------------------------------------------------------------------------------------

struct MoveStep
{
   std::string from, to;
   bool copy = false; // Copy (shared asset folders), else move
   bool operator==(const MoveStep&) const = default;
};

struct MovePlan
{
   std::vector<MoveStep> steps;
   std::string destinationFolder;   // New folder of the table
   std::string newTablePath;
   bool crossVolume = false;        // Copy, verify, then delete
   std::vector<std::string> lines;  // What happens, for the confirmation dialog
   std::vector<std::string> warnings;
   std::vector<std::string> blockers;
   bool CanRun() const { return blockers.empty() && !steps.empty(); }
};

// exists tells whether a path exists (the caller probes the disk, off the UI thread for network folders)
MovePlan PlanMoveTable(const std::string& tablePath, bool isPack, const FolderListing& folder, const std::string& targetGroup, bool targetReachable,
   const Context& context, const std::function<bool(const std::string&)>& exists);

// A free name in a folder: name, else "name (2)", "name (3)", ...
std::string UniqueName(const std::string& folder, const std::string& name, const std::function<bool(const std::string&)>& exists);

// Groups -----------------------------------------------------------------------------------------

// Empty when the name is a valid folder name, else the reason (Windows rules: no <>:"/\|?*, no trailing
// dot / space, no reserved device name, 1..120 characters)
std::string ValidateGroupName(std::string_view name);

struct GroupPlan
{
   std::vector<MoveStep> steps;  // Content moved to the parent (DeleteGroup with content)
   std::string create;           // NewGroup: folder to create
   std::string renameFrom, renameTo;
   std::string removeFolder;     // DeleteGroup: the (then empty) folder
   std::vector<std::string> lines;
   std::vector<std::string> blockers;
   bool permanent = false;
   bool CanRun() const { return blockers.empty(); }
};

GroupPlan PlanNewGroup(const std::string& parentFolder, const std::string& name, const std::function<bool(const std::string&)>& exists);
GroupPlan PlanRenameGroup(const std::string& groupFolder, bool isRoot, const std::string& newName, const std::function<bool(const std::string&)>& exists);
// entries: the direct content of the group folder (names); hasFiles: any file below it. A group with no file
// is deleted as is; otherwise moveContentUp must be set (confirmed by the user) and its direct entries move
// to the parent folder (renamed on collision) before the empty folder is removed.
GroupPlan PlanDeleteGroup(const std::string& groupFolder, bool isRoot, const std::vector<std::string>& entries, bool hasFiles, bool moveContentUp,
   const std::function<bool(const std::string&)>& exists);

// Executor (filesystem) --------------------------------------------------------------------------

struct OpResult
{
   bool ok = true;
   std::string message;
};

FolderListing ListFolder(const std::string& folder, size_t maxFiles = 20000);
// Direct entries (file and folder names) of a folder
std::vector<std::string> ListEntries(const std::string& folder);
// Folders below the roots, for the folder groups: table folders are listed but not descended into,
// asset / hidden folders are skipped. Unreachable roots are reported in unreachable.
std::vector<std::string> ListGroupFolders(const std::vector<std::string>& roots, std::vector<std::string>* unreachable = nullptr, size_t maxFolders = 5000);
bool PathExists(const std::string& path);

// Moves a file or folder: rename on the same volume, else copy, verify (same files and sizes) and delete the source
OpResult MovePath(const std::string& from, const std::string& to);
OpResult CopyPath(const std::string& from, const std::string& to);
// Same relative files with the same sizes
bool VerifyCopy(const std::string& from, const std::string& to);
// Removes files / folders: to the Recycle Bin when allowUndo (Windows), else permanently
OpResult RemovePaths(const std::vector<std::string>& paths, bool allowUndo);

OpResult ExecuteDelete(const DeletePlan& plan);
OpResult ExecuteMove(const MovePlan& plan);
OpResult ExecuteGroup(const GroupPlan& plan);

}
