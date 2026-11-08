#pragma once

#include <cstdint>
#include <string>
#include <vector>

// tools/history writes <file>.partial, then renames it to <file>.
inline constexpr wchar_t kHistoryPartialSuffix[] = L".partial";

std::wstring HistoryFileName(const std::wstring& demoPath, uint64_t size, uint64_t lastWriteFileTime,
                             const std::string& readerSha256);

struct HistoryCacheEntry {
    std::wstring name;
    uint64_t lastWriteFileTime;
};

std::vector<std::wstring> HistoryFilesToRemove(const std::vector<HistoryCacheEntry>& entries, size_t keep,
                                               const std::wstring& inUse, uint64_t nowFileTime);
