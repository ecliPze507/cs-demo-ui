#include "win_files.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>

#include "hud_contract.h"

static std::wstring WidenFrom(UINT codePage, const std::string& text) {
    if (text.empty()) {
        return L"";
    }
    int length = MultiByteToWideChar(codePage, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring wide(length, L'\0');
    MultiByteToWideChar(codePage, 0, text.data(), (int)text.size(), wide.data(), length);
    return wide;
}

std::wstring Widen(const std::string& utf8) { return WidenFrom(CP_UTF8, utf8); }

std::wstring WidenCLibraryPath(const std::string& path) { return WidenFrom(CP_ACP, path); }

std::string Narrow(const std::wstring& wide) {
    if (wide.empty()) {
        return "";
    }
    int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    std::string utf8(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), utf8.data(), length, nullptr, nullptr);
    return utf8;
}

std::string ErrorText(unsigned long error) {
    wchar_t* buffer = nullptr;
    DWORD length =
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, error, 0, (LPWSTR)&buffer, 0, nullptr);
    std::wstring text = length > 0 ? std::wstring(buffer, length) : L"";
    LocalFree(buffer);
    while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L'.')) {
        text.pop_back();
    }
    return Narrow(text) + " (error " + std::to_string(error) + ")";
}

std::wstring GetEnv(const wchar_t* name) {
    DWORD length = GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0) {
        return L"";
    }
    std::wstring value(length, L'\0');
    length = GetEnvironmentVariableW(name, value.data(), length);
    value.resize(length);
    return value;
}

std::wstring HudDataFolder() {
    std::wstring localAppData = GetEnv(L"LOCALAPPDATA");
    return localAppData.empty() ? L"" : localAppData + L"\\" + Widen(kHudDataFolder);
}

bool FileExists(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirectoryExists(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring FullPath(const std::wstring& path) {
    DWORD length = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (length == 0) {
        return path;
    }
    std::wstring full(length, L'\0');
    length = GetFullPathNameW(path.c_str(), length, full.data(), nullptr);
    full.resize(length);
    while (full.size() > 3 && (full.back() == L'\\' || full.back() == L'/')) {
        full.pop_back();
    }
    return full;
}

bool CreateFolderTree(const std::wstring& path, std::string* error) {
    std::wstring full = FullPath(path);
    // Every prefix ending before a backslash, then the whole path. Some fail harmlessly: the drive, a folder that's
    // there. The failure reported is the last that left a folder missing under one that's there: the prefixes after it
    // fail only for want of it. A UNC path starts at its share, under a server that counts as there: a missing share
    // then reports why (the network name not found), not that a server's name isn't a folder.
    DWORD failure = ERROR_PATH_NOT_FOUND;
    bool isThere = false;
    size_t first = 0;
    if (full.size() > 2 && full[0] == L'\\' && full[1] == L'\\') {
        size_t server = full.find_first_of(L"\\/", 2);
        first = server == std::wstring::npos ? full.size() : server + 1;
        isThere = true;
    }
    for (size_t i = first; i <= full.size(); i++) {
        if (i == full.size() || full[i] == L'\\' || full[i] == L'/') {
            std::wstring prefix = full.substr(0, i);
            DWORD code = CreateDirectoryW(prefix.c_str(), nullptr) ? ERROR_SUCCESS : GetLastError();
            bool isParentThere = isThere;
            isThere = DirectoryExists(prefix);
            if (!isThere && isParentThere) {
                failure = code;
            }
        }
    }
    if (!isThere) {
        *error = "can't create " + Narrow(full) + ": " + ErrorText(failure);
        return false;
    }
    return true;
}

static bool WriteAndRename(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                           bool isReplacing, bool* alreadyThere, std::string* error) {
    HANDLE file =
        CreateFileW(tempPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = "can't create " + Narrow(tempPath) + ": " + ErrorText(GetLastError());
        return false;
    }
    size_t done = 0;
    bool ok = true;
    while (ok && done < bytes.size()) {
        DWORD written = 0;
        DWORD chunk = (DWORD)std::min<size_t>(bytes.size() - done, 1 << 20);
        ok = WriteFile(file, bytes.data() + done, chunk, &written, nullptr) && written > 0;
        done += written;
    }
    ok = ok && FlushFileBuffers(file);
    DWORD writeError = GetLastError();
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(tempPath.c_str());
        *error = "can't write " + Narrow(tempPath) + ": " + ErrorText(writeError);
        return false;
    }
    DWORD flags = MOVEFILE_WRITE_THROUGH | (isReplacing ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExW(tempPath.c_str(), path.c_str(), flags)) {
        DWORD moveError = GetLastError();
        DeleteFileW(tempPath.c_str());
        if (alreadyThere != nullptr) {
            *alreadyThere = moveError == ERROR_ALREADY_EXISTS || moveError == ERROR_FILE_EXISTS;
        }
        *error = (isReplacing ? "can't replace " : "can't create ") + Narrow(path) + ": " + ErrorText(moveError);
        return false;
    }
    return true;
}

bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error) {
    return WriteAndRename(path, tempPath, bytes, true, nullptr, error);
}

bool WriteNewFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                        bool* alreadyThere, std::string* error) {
    *alreadyThere = false;
    return WriteAndRename(path, tempPath, bytes, false, alreadyThere, error);
}
