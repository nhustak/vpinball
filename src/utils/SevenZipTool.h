// license:GPLv3+

#pragma once

// Fallback unpacking with an installed 7-Zip for the archives the built-in readers cannot handle
// (RAR4 solid archives, multi-volume sets, ...): locating 7z.exe, building its command line, running it
// into a temporary folder and classifying the result. The importer then validates and routes the
// unpacked files exactly like archive entries.
//
// The discovery order, quoting and classification are pure functions (unit tested on every platform);
// only SystemSources and Run touch the OS (registry / environment, CreateProcessW or posix_spawn).

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace VPX::SevenZipTool
{

inline constexpr const char* kDownloadUrl = "https://www.7-zip.org/";

// Where to look for 7-Zip, in order
struct DiscoverySources
{
   bool windows = true;
   std::string settingPath;                // "7-Zip Path" setting: the executable or its folder (UTF-8), empty when not set
   std::vector<std::string> registryPaths; // HKCU then HKLM Software\7-Zip, Path64 then Path (install folders)
   std::vector<std::string> programFiles;  // %ProgramW6432%, %ProgramFiles%, %ProgramFiles(x86)%
   std::string pathEnv;                    // PATH
};

// Executable names tried in each folder (7z.exe on Windows; 7zz / 7z elsewhere: 7za / 7zr cannot read RAR)
std::vector<std::string> ExecutableNames(bool windows);

// Ordered, de-duplicated candidate executables: setting, registry, Program Files, PATH
std::vector<std::filesystem::path> CandidatePaths(const DiscoverySources& sources);

// First candidate that exists (isFile), empty when 7-Zip is not installed
std::filesystem::path Find(const DiscoverySources& sources, const std::function<bool(const std::filesystem::path&)>& isFile);

// The sources of this computer (registry and environment)
DiscoverySources SystemSources(const std::string& settingPath);

// Find(SystemSources(settingPath), regular file check)
std::filesystem::path Locate(const std::string& settingPath);

// Quotes one argument for CommandLineToArgvW / the MSVC runtime (spaces, quotes, trailing backslashes)
std::string QuoteArg(std::string_view arg);

// Arguments extracting archive into outDir: full paths, overwrite, no prompts (a dummy password makes
// encrypted archives fail instead of waiting for input), '--' before the archive name
std::vector<std::string> ExtractArguments(const std::filesystem::path& archive, const std::filesystem::path& outDir);

// Full command line (quoted executable then quoted arguments)
std::string BuildCommandLine(const std::filesystem::path& exe, const std::vector<std::string>& args);

enum class Status
{
   Ok,
   NotFound,  // No 7-Zip
   Encrypted, // Password protected
   Failed,    // Damaged / unsupported archive, or 7-Zip could not run
   TimedOut
};

const char* StatusLabel(Status status);

// Classifies a finished 7-Zip run from its exit code and console output
Status Classify(int exitCode, std::string_view output);

struct RunResult
{
   Status status = Status::NotFound;
   int exitCode = -1;
   std::string output; // Console output (truncated)
};

// Runs exe with args (no console window), waits at most timeoutMs, captures the output through logFile
RunResult Run(const std::filesystem::path& exe, const std::vector<std::string>& args, const std::filesystem::path& logFile, int timeoutMs);

// Extracts archive into outDir (created) with 7-Zip; logFile receives the console output
RunResult Extract(const std::filesystem::path& exe, const std::filesystem::path& archive, const std::filesystem::path& outDir, const std::filesystem::path& logFile, int timeoutMs);

}
