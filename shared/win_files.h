#pragma once

// Windows text and file helpers the plugin and the launcher share. Strings crossing into the pure code are UTF-8.

#include <string>

std::wstring Widen(const std::string& utf8);
std::string Narrow(const std::wstring& wide);
// A path as the C library opens it, in the ANSI code page: the plugin's paths from the game, read with ifstream.
std::wstring WidenCLibraryPath(const std::string& path);
// The system's message for a GetLastError code, with the code: "Access is denied (error 5)".
std::string ErrorText(unsigned long error);

// A variable of this process's environment; empty when it isn't set.
std::wstring GetEnv(const wchar_t* name);
// %LOCALAPPDATA%\cs-demo-ui (kHudDataFolder); empty when LOCALAPPDATA isn't set.
std::wstring HudDataFolder();

bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
std::wstring FullPath(const std::wstring& path);
// Creates a folder and any missing parents. True when it exists as a folder afterwards.
bool CreateFolderTree(const std::wstring& path, std::string* error);

// Writes tempPath, flushes it to disk, then renames it over path in one step, so path is never half-written.
bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error);
// As WriteFileAtomic, but never over a file: one at path, there before or since, stays, and *alreadyThere is true.
bool WriteNewFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                        bool* alreadyThere, std::string* error);
