#include "kill_sheet.h"

#include "win_files.h"

std::wstring KillSheetPathFor(const std::wstring& demo) {
    std::wstring base = demo;
    size_t slash = base.find_last_of(L"\\/");
    size_t dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash)) {
        base.erase(dot);
    }
    return base + L".kills.xlsx";
}

std::wstring KillSheetFallbackFolder(const std::wstring& dataFolder) {
    return dataFolder.empty() ? L"" : dataFolder + L"\\sheets";
}

KillSheetWrite WriteKillSheetFile(const std::wstring& path, const std::wstring& fallbackFolder,
                                  const std::string& bytes) {
    KillSheetWrite write;
    size_t slash = path.find_last_of(L"\\/");
    // No fallback folder (LOCALAPPDATA unset): only path.
    std::wstring fallback =
        fallbackFolder.empty() ? std::wstring()
                               : fallbackFolder + L"\\" + (slash == std::wstring::npos ? path : path.substr(slash + 1));
    for (const std::wstring& existing : {path, fallback}) {
        if (!existing.empty() && FileExists(existing)) {
            write.result = KillSheetResult::AlreadyThere;
            write.path = existing;
            return write;
        }
    }
    bool alreadyThere = false;
    std::string error;
    if (WriteNewFileAtomic(path, path + L".partial", bytes, &alreadyThere, &error)) {
        write.result = KillSheetResult::Written;
        write.path = path;
        return write;
    }
    if (alreadyThere) {
        write.result = KillSheetResult::AlreadyThere;
        write.path = path;
        return write;
    }
    if (fallback.empty()) {
        write.error = error;
        return write;
    }
    // The demo's folder can't be written (a read-only share, say): the fallback folder, made with its parents.
    std::string fallbackError;
    if (CreateFolderTree(fallbackFolder, &fallbackError) &&
        WriteNewFileAtomic(fallback, fallback + L".partial", bytes, &alreadyThere, &fallbackError)) {
        write.result = KillSheetResult::WrittenToFallback;
        write.path = fallback;
        return write;
    }
    if (alreadyThere) {
        write.result = KillSheetResult::AlreadyThere;
        write.path = fallback;
        return write;
    }
    write.error = error + "; " + fallbackError;
    return write;
}
