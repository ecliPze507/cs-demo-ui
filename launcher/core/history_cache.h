#pragma once

// The history files the launcher keeps in %LOCALAPPDATA%\cs-demo-ui\history (docs/history.md): hud-history.exe reads
// each demo once, while CS2 starts, into a file the plugin fills the graph from after a seek. The same demo again
// reuses its file.

#include <cstdint>
#include <string>
#include <vector>

// hud-history.exe writes <file>.partial and renames it to <file> once it's complete (tools/history).
inline constexpr wchar_t kHistoryPartialSuffix[] = L".partial";

// The demo's history file name: its own name, and a hash of its full path, size and last write time and of the
// hud-history.exe that reads it (its SHA-256), so a changed or replaced demo, or another release's reader, gets a new
// one. e.g. "match-3f2a9c41d07b5e18.hudhist".
std::wstring HistoryFileName(const std::wstring& demoPath, uint64_t size, uint64_t lastWrite,
                             const std::string& readerSha256);

struct HistoryCacheEntry {
    std::wstring name;
    uint64_t lastWrite;
};

// Keeps the newest `keep` history files and the one in use: the names of the others, oldest first. Files that aren't
// history files are left alone, but a .partial one, from a reading that never finished, goes once it's an hour old
// (now and lastWrite in 100 ns units, as Windows' FILETIME).
std::vector<std::wstring> HistoryFilesToRemove(const std::vector<HistoryCacheEntry>& entries, size_t keep,
                                               const std::wstring& inUse, uint64_t now);
