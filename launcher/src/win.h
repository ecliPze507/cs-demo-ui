#pragma once

// Thin wrappers over the Win32 calls the launcher needs. Strings crossing into the pure code are UTF-8.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

std::wstring Widen(const std::string& utf8);
std::string Narrow(const std::wstring& wide);
std::string ErrorText(DWORD error);
// Windows' case-insensitive comparison of names, as the file system makes it.
bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b);
bool EndsWithIgnoreCase(const std::wstring& text, const std::wstring& end);

// Files
bool ReadFileBytes(const std::wstring& path, std::string* bytes, std::string* error);
// Writes tempPath, flushes it to disk, then renames it over path in one step, so path is never half-written.
bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error);
bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
bool PathExists(const std::wstring& path);
// Size in bytes, last write time as FILETIME's 100 ns units.
bool FileSizeAndTime(const std::wstring& path, uint64_t* size, uint64_t* lastWrite);
// Now, as FILETIME's 100 ns units.
uint64_t FileTimeNow();
// Deletes a file or a folder with everything in it. Links (junctions, symlinks) are removed themselves, never
// followed, so nothing outside the folder is touched. True when nothing is left at path.
bool DeleteTree(const std::wstring& path);
// Names of the entries directly inside a folder.
std::vector<std::wstring> ListFolder(const std::wstring& path);
// Creates a folder and any missing parents. True when it exists as a folder afterwards.
bool CreateFolderTree(const std::wstring& path, std::string* error);
// Moves a file or folder, also to another drive (copied, then deleted). Links inside a folder are skipped: they stay
// behind for DeleteTree, so nothing outside is copied. The target must not exist.
bool MoveTree(const std::wstring& from, const std::wstring& to, std::string* error);
// MoveTree's way for a folder going to another drive, where it can't be renamed: creates `to`, moves what's inside
// one entry at a time (skipping links), then removes `from` if nothing was left behind. Declared for the tests.
bool MoveFolderContents(const std::wstring& from, const std::wstring& to, std::string* error);
// path itself when nothing is there yet, otherwise path with " (2)", " (3)"... appended.
std::wstring UnusedPath(const std::wstring& path);
// The user's Videos folder (wherever they moved it), %USERPROFILE%\Videos if Windows can't say.
std::wstring VideosFolder();
std::wstring FullPath(const std::wstring& path);
// Same file system path, ignoring case and a trailing backslash.
bool SamePath(const std::wstring& a, const std::wstring& b);
bool ContainsPath(const std::vector<std::wstring>& paths, const std::wstring& path);
std::wstring ExecutableFolder();

// SHA-256 as lower-case hex.
std::string Sha256Hex(const std::string& bytes);
bool Sha256File(const std::wstring& path, std::string* hex, std::string* error);
// Whether the bytes' SHA-256 is expectedHex, in any case. *actual: their hash, empty when it can't be worked out.
bool Sha256Matches(const std::string& bytes, const std::string& expectedHex, std::string* actual);

// Processes
// CreateProcessW. application empty: the command line's first word, looked for on the PATH. workingFolder empty:
// this one's. False with GetLastError's code in *errorCode.
bool StartProcess(const std::wstring& application, const std::wstring& commandLine, DWORD creationFlags,
                  const std::wstring& workingFolder, PROCESS_INFORMATION* process, DWORD* errorCode);
// Starts the executable at path only if its SHA-256 is expectedSha256. The file is held open against writes, renames
// and deletes from the hash until the process has started, so the file checked is the one that runs.
bool StartVerifiedProcess(const std::wstring& path, const std::string& expectedSha256, const std::wstring& commandLine,
                          DWORD creationFlags, const std::wstring& workingFolder, PROCESS_INFORMATION* process,
                          std::string* error);
struct ProcessInfo {
    DWORD pid;
    std::wstring name;       // e.g. cs2.exe
    std::wstring imagePath;  // empty when the process can't be opened
};
// Processes with one of these executable names (case-insensitive).
std::vector<ProcessInfo> FindProcesses(const std::vector<std::wstring>& names);
bool GetProcessCommandLine(HANDLE process, std::wstring* commandLine, std::string* error);
bool GetProcessCommandLineById(DWORD pid, std::wstring* commandLine, std::string* error);

enum class Elevation { No, Yes, Unknown };
Elevation GetProcessElevation(DWORD pid);
bool IsCurrentProcessElevated();
// Ends the process and waits up to 10 s for it to go.
bool EndProcess(HANDLE process);
bool EndProcess(DWORD pid);

// Environment and registry
std::wstring GetEnv(const wchar_t* name);
// Sets a variable of this process's environment, which the processes it starts inherit; an empty value removes it.
void SetEnv(const std::wstring& name, const std::wstring& value);
bool ReadRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, std::wstring* value);
bool ReadRegistryDword(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD* value);
// A path the C library can open: the 8.3 short name where Windows has one (paths with characters outside the ANSI
// code page), else the path as UTF-8.
std::string CLibraryPath(const std::wstring& path);
