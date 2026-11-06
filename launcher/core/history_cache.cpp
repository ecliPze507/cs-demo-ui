#include "history_cache.h"

#include <algorithm>
#include <cwctype>

#include "text.h"

constexpr wchar_t kExtension[] = L".hudhist";

static std::wstring LowerWide(std::wstring text) {
    for (wchar_t& c : text) {
        c = (wchar_t)std::towlower(c);
    }
    return text;
}

std::wstring HistoryFileName(const std::wstring& demoPath, uint64_t size, uint64_t lastWrite,
                             const std::string& readerSha256) {
    // FNV-1a, 64 bits, over the lower-cased path (Windows paths ignore case), the size, the time and the reader.
    uint64_t hash = 0xcbf29ce484222325ULL;
    auto add = [&hash](uint64_t byte) {
        hash ^= byte & 0xff;
        hash *= 0x100000001b3ULL;
    };
    for (wchar_t c : LowerWide(demoPath)) {
        add((uint64_t)c);
        add((uint64_t)c >> 8);
    }
    for (int i = 0; i < 8; i++) {
        add(size >> (8 * i));
    }
    for (int i = 0; i < 8; i++) {
        add(lastWrite >> (8 * i));
    }
    for (char c : Lower(readerSha256)) {
        add((uint64_t)(unsigned char)c);
    }

    size_t slash = demoPath.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? demoPath : demoPath.substr(slash + 1);
    if (EndsWith(LowerWide(name), L".dem")) {
        name.resize(name.size() - 4);
    }
    std::wstring safe;
    for (wchar_t c : name) {
        bool isPlain = (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-' ||
                       c == L'_' || c == L'.';
        safe += isPlain ? c : L'_';
        if (safe.size() == 60) {
            break;
        }
    }
    static const wchar_t* digits = L"0123456789abcdef";
    std::wstring hex;
    for (int i = 15; i >= 0; i--) {
        hex += digits[(hash >> (4 * i)) & 0xf];
    }
    return (safe.empty() ? L"demo" : safe) + L"-" + hex + kExtension;
}

std::vector<std::wstring> HistoryFilesToRemove(const std::vector<HistoryCacheEntry>& entries, size_t keep,
                                               const std::wstring& inUse, uint64_t now) {
    constexpr uint64_t kHour = 36000000000ULL;  // in 100 ns
    std::vector<std::wstring> remove;
    std::vector<HistoryCacheEntry> files;
    for (const HistoryCacheEntry& entry : entries) {
        std::wstring name = LowerWide(entry.name);
        if (EndsWith(name, std::wstring(kExtension) + kHistoryPartialSuffix)) {
            if (now > entry.lastWrite && now - entry.lastWrite > kHour) {
                remove.push_back(entry.name);
            }
        } else if (EndsWith(name, kExtension) && name != LowerWide(inUse)) {
            files.push_back(entry);
        }
    }
    // Newest first; the in-use file counts as one of those kept.
    std::sort(files.begin(), files.end(),
              [](const HistoryCacheEntry& a, const HistoryCacheEntry& b) { return a.lastWrite > b.lastWrite; });
    size_t others = keep > 0 ? keep - 1 : 0;
    for (size_t i = files.size(); i-- > others;) {
        remove.push_back(files[i].name);
    }
    return remove;
}
