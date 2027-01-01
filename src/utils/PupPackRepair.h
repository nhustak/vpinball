// license:GPLv3+

#pragma once

// Repairs PUP packs that an earlier import put in the wrong place. Some packs (Aliens "alienspupver") keep
// screens.pup only in <pack>/PuP-Pack_Options/<option>/, so the import took the option folder for the pack and
// installed its three .pup files as pupvideos/<option>, without the videos. The repair reads the pack name the
// table script uses (cPuPPack), finds the downloaded archive again (recorded in the table's .source.json, still
// in the Downloads folder) and copies the whole pack into pupvideos/<pack name>. Nothing is overwritten or deleted.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::PupPackRepair
{

// Pack folder name from the script's cPuPPack assignment, empty when none
std::string ScriptPupPackName(std::string_view script);

// Repairs the PUP pack of one table folder. pupVideosFolder empty = <table folder>/pupvideos.
// Returns log lines (empty when nothing was done).
std::vector<std::string> RepairTableFolder(const std::filesystem::path& tableFolder, const std::vector<std::filesystem::path>& downloadsFolders,
   const std::filesystem::path& pupVideosFolder = {}, const std::filesystem::path& sourceArchive = {});

// Repairs every table folder directly under the tables root
std::vector<std::string> RepairAll(const std::filesystem::path& tableRoot, const std::vector<std::filesystem::path>& downloadsFolders,
   const std::filesystem::path& pupVideosFolder = {});

}
