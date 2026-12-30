// license:GPLv3+

#pragma once

// Atomic table import: every file of an import is first written to a staged name next to its final place
// ("<name>.vpxstage-<id>.tmp", same folder so the same volume), then all of them are renamed into place at
// the end, the tables (.vpx) last. A staged file never looks installed (no .vpx / .zip / .directb2s name),
// so an interrupted import never leaves a half-copied table that looks installed.
//
// A journal (one small append-only text file per import in the journal folder) records the staged files and
// when the commit starts. On the next start Recover() rolls an import forward when its commit had started
// (all files were complete), else rolls it back (staged files deleted) and returns its source download so the
// import is run again (resume). std::filesystem only: unit tested with temporary folders.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace VPX::TableImport
{

class ImportTransaction final
{
public:
   // journalFolder: empty = no journal (the staging / commit are still atomic within the process)
   ImportTransaction(std::filesystem::path journalFolder, std::string sourceFile);
   ~ImportTransaction(); // Rolls back when neither committed nor rolled back
   ImportTransaction(const ImportTransaction&) = delete;
   ImportTransaction& operator=(const ImportTransaction&) = delete;

   const std::string& Id() const { return m_id; }

   // Staged (temporary) path for a final path; creates the folder (removed again on rollback when left empty)
   std::filesystem::path Stage(const std::filesystem::path& finalPath, uint64_t size, std::string& error);
   // A staged file could not be written: forget it (its temporary file is deleted)
   void Unstage(const std::filesystem::path& finalPath);
   // Size of a file already staged for this final path (two archive entries with the same final name)
   std::optional<uint64_t> StagedSize(const std::filesystem::path& finalPath) const;
   size_t StagedCount() const { return m_files.size(); }

   // Renames every staged file into place (tables last). On failure everything is rolled back.
   bool Commit(std::string& error);
   void Rollback();
   bool IsFinished() const { return m_finished; }

   static constexpr const char* kStageMarker = ".vpxstage-";
   static std::filesystem::path StagedPath(const std::filesystem::path& finalPath, const std::string& id);
   static bool IsStagedName(const std::string& fileName);

   struct Recovery
   {
      std::vector<std::string> resumeSources; // Downloads to import again (rolled back imports)
      int rolledBack = 0;
      int rolledForward = 0;
      int corrupt = 0; // Unreadable journals (their listed staged files are still removed when readable)
   };
   // Called once at startup, before the watcher imports anything
   static Recovery Recover(const std::filesystem::path& journalFolder);

private:
   struct File
   {
      std::filesystem::path staged, final;
      uint64_t size = 0;
   };
   void AppendJournal(const std::string& line);
   void RemoveJournal();
   void RemoveCreatedFolders();

   std::filesystem::path m_journalFolder;
   std::filesystem::path m_journal;
   std::string m_source;
   std::string m_id;
   std::vector<File> m_files;
   std::vector<std::filesystem::path> m_createdFolders;
   bool m_finished = false;
};

}
