#include "win.h"

#include <bcrypt.h>
#include <knownfolders.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>

#include "text.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ole32.lib")    // CoTaskMemFree
#pragma comment(lib, "shell32.lib")  // SHGetKnownFolderPath

std::wstring Widen(const std::string& utf8) {
    if (utf8.empty()) {
        return L"";
    }
    int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    std::wstring wide(length, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), wide.data(), length);
    return wide;
}

std::string Narrow(const std::wstring& wide) {
    if (wide.empty()) {
        return "";
    }
    int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    std::string utf8(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), (int)wide.size(), utf8.data(), length, nullptr, nullptr);
    return utf8;
}

std::string ErrorText(DWORD error) {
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

bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) == CSTR_EQUAL;
}

bool EndsWithIgnoreCase(const std::wstring& text, const std::wstring& end) {
    return text.size() >= end.size() && EqualsIgnoreCase(text.substr(text.size() - end.size()), end);
}

static uint64_t Join(DWORD high, DWORD low) { return (uint64_t)high << 32 | low; }

// Reads an open file from its start. Doesn't close it.
static bool ReadOpenFile(HANDLE file, const std::wstring& path, std::string* bytes, std::string* error) {
    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(file, &size) || size.QuadPart > 256LL * 1024 * 1024) {
        *error = "can't read the size of " + Narrow(path);
        return false;
    }
    bytes->assign((size_t)size.QuadPart, '\0');
    size_t done = 0;
    while (done < bytes->size()) {
        DWORD read = 0;
        DWORD chunk = (DWORD)std::min<size_t>(bytes->size() - done, 1 << 20);
        if (!ReadFile(file, bytes->data() + done, chunk, &read, nullptr) || read == 0) {
            *error = "can't read " + Narrow(path) + ": " + ErrorText(GetLastError());
            return false;
        }
        done += read;
    }
    return true;
}

bool ReadFileBytes(const std::wstring& path, std::string* bytes, std::string* error) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = "can't open " + Narrow(path) + ": " + ErrorText(GetLastError());
        return false;
    }
    bool ok = ReadOpenFile(file, path, bytes, error);
    CloseHandle(file);
    return ok;
}

bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error) {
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
    if (!MoveFileExW(tempPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD moveError = GetLastError();
        DeleteFileW(tempPath.c_str());
        *error = "can't replace " + Narrow(path) + ": " + ErrorText(moveError);
        return false;
    }
    return true;
}

bool FileExists(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirectoryExists(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool PathExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

bool FileSizeAndTime(const std::wstring& path, uint64_t* size, uint64_t* lastWrite) {
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
        return false;
    }
    *size = Join(data.nFileSizeHigh, data.nFileSizeLow);
    *lastWrite = Join(data.ftLastWriteTime.dwHighDateTime, data.ftLastWriteTime.dwLowDateTime);
    return true;
}

uint64_t FileTimeNow() {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return Join(now.dwHighDateTime, now.dwLowDateTime);
}

std::vector<std::wstring> ListFolder(const std::wstring& path) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW data = {};
    HANDLE find = FindFirstFileW((path + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        return names;
    }
    do {
        std::wstring name = data.cFileName;
        if (name != L"." && name != L"..") {
            names.push_back(name);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return names;
}

bool CreateFolderTree(const std::wstring& path, std::string* error) {
    std::wstring full = FullPath(path);
    // Every prefix ending before a backslash, then the whole path. Creating the drive or an existing folder fails
    // harmlessly; what counts is whether the folder is there at the end.
    for (size_t i = 0; i <= full.size(); i++) {
        if (i == full.size() || full[i] == L'\\' || full[i] == L'/') {
            CreateDirectoryW(full.substr(0, i).c_str(), nullptr);
        }
    }
    if (!DirectoryExists(full)) {
        *error = "can't create " + Narrow(full) + ": " + ErrorText(GetLastError());
        return false;
    }
    return true;
}

bool MoveTree(const std::wstring& from, const std::wstring& to, std::string* error) {
    if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    DWORD failure = GetLastError();
    DWORD attributes = GetFileAttributesW(from.c_str());
    bool isFolder = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
                    !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
    if (failure != ERROR_NOT_SAME_DEVICE || !isFolder) {
        *error = "can't move " + Narrow(from) + " to " + Narrow(to) + ": " + ErrorText(failure);
        return false;
    }
    return MoveFolderContents(from, to, error);
}

bool MoveFolderContents(const std::wstring& from, const std::wstring& to, std::string* error) {
    if (!CreateDirectoryW(to.c_str(), nullptr)) {
        *error = "can't create " + Narrow(to) + ": " + ErrorText(GetLastError());
        return false;
    }
    for (const std::wstring& name : ListFolder(from)) {
        std::wstring child = from + L"\\" + name;
        DWORD childAttributes = GetFileAttributesW(child.c_str());
        if (childAttributes == INVALID_FILE_ATTRIBUTES || (childAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            continue;
        }
        if (!MoveTree(child, to + L"\\" + name, error)) {
            return false;
        }
    }
    RemoveDirectoryW(from.c_str());  // fails while skipped links remain; DeleteTree removes them later
    return true;
}

std::wstring UnusedPath(const std::wstring& path) {
    if (!PathExists(path)) {
        return path;
    }
    for (int n = 2;; n++) {
        std::wstring candidate = path + L" (" + std::to_wstring(n) + L")";
        if (!PathExists(candidate)) {
            return candidate;
        }
    }
}

std::wstring VideosFolder() {
    PWSTR known = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_DEFAULT, nullptr, &known)) && known != nullptr) {
        std::wstring path = known;
        CoTaskMemFree(known);
        return path;
    }
    CoTaskMemFree(known);
    return GetEnv(L"USERPROFILE") + L"\\Videos";
}

bool DeleteTree(const std::wstring& path) {
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    if (attributes & FILE_ATTRIBUTE_READONLY) {
        SetFileAttributesW(path.c_str(), attributes & ~FILE_ATTRIBUTE_READONLY);
    }
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        DeleteFileW(path.c_str());  // a file symlink: removes the link
    } else {
        if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            for (const std::wstring& name : ListFolder(path)) {
                DeleteTree(path + L"\\" + name);
            }
        }
        RemoveDirectoryW(path.c_str());  // a junction or directory symlink: removes the link, not its target
    }
    return !PathExists(path);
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

bool SamePath(const std::wstring& a, const std::wstring& b) { return EqualsIgnoreCase(FullPath(a), FullPath(b)); }

bool ContainsPath(const std::vector<std::wstring>& paths, const std::wstring& path) {
    return std::any_of(paths.begin(), paths.end(), [&](const std::wstring& known) { return SamePath(known, path); });
}

std::wstring ExecutableFolder() {
    std::wstring path(MAX_PATH, L'\0');
    while (true) {
        DWORD length = GetModuleFileNameW(nullptr, path.data(), (DWORD)path.size());
        if (length < path.size()) {
            path.resize(length);
            break;
        }
        path.resize(path.size() * 2);
    }
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::string Sha256Hex(const std::string& bytes) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    UCHAR digest[32] = {};
    bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0));
    ok = ok && BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0));
    size_t done = 0;
    while (ok && done < bytes.size()) {
        ULONG chunk = (ULONG)std::min<size_t>(bytes.size() - done, 1 << 20);
        ok = BCRYPT_SUCCESS(BCryptHashData(hash, (PUCHAR)bytes.data() + done, chunk, 0));
        done += chunk;
    }
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash != nullptr) {
        BCryptDestroyHash(hash);
    }
    if (algorithm != nullptr) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    if (!ok) {
        return "";
    }
    static const char* digits = "0123456789abcdef";
    std::string hex;
    for (UCHAR b : digest) {
        hex += digits[b >> 4];
        hex += digits[b & 15];
    }
    return hex;
}

bool Sha256File(const std::wstring& path, std::string* hex, std::string* error) {
    std::string bytes;
    if (!ReadFileBytes(path, &bytes, error)) {
        return false;
    }
    *hex = Sha256Hex(bytes);
    if (hex->empty()) {
        *error = "can't hash " + Narrow(path);
        return false;
    }
    return true;
}

bool Sha256Matches(const std::string& bytes, const std::string& expectedHex, std::string* actual) {
    *actual = Sha256Hex(bytes);
    return !actual->empty() && *actual == Lower(expectedHex);
}

bool StartProcess(const std::wstring& application, const std::wstring& commandLine, DWORD creationFlags,
                  const std::wstring& workingFolder, PROCESS_INFORMATION* process, DWORD* errorCode) {
    std::vector<wchar_t> buffer(commandLine.begin(), commandLine.end());
    buffer.push_back(L'\0');
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    if (!CreateProcessW(application.empty() ? nullptr : application.c_str(), buffer.data(), nullptr, nullptr, FALSE,
                        creationFlags, nullptr, workingFolder.empty() ? nullptr : workingFolder.c_str(), &startup,
                        process)) {
        *errorCode = GetLastError();
        return false;
    }
    return true;
}

bool StartVerifiedProcess(const std::wstring& path, const std::string& expectedSha256, const std::wstring& commandLine,
                          DWORD creationFlags, const std::wstring& workingFolder, PROCESS_INFORMATION* process,
                          std::string* error) {
    // Shared for reading only: nobody can write, replace, rename or delete the file while this handle is open, and
    // starting it, which only reads, still works.
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        *error = "can't open " + Narrow(path) + ": " + ErrorText(GetLastError());
        return false;
    }
    std::string bytes;
    if (!ReadOpenFile(file, path, &bytes, error)) {
        CloseHandle(file);
        return false;
    }
    std::string hash;
    if (!Sha256Matches(bytes, expectedSha256, &hash)) {
        CloseHandle(file);
        *error = Narrow(path) + " has SHA-256 " + (hash.empty() ? std::string("(unknown)") : hash) + ", not " +
                 Lower(expectedSha256) + ". Use the files of one release together.";
        return false;
    }
    DWORD startError = 0;
    bool isStarted = StartProcess(path, commandLine, creationFlags, workingFolder, process, &startError);
    CloseHandle(file);
    if (!isStarted) {
        *error = "can't start " + Narrow(path) + ": " + ErrorText(startError);
        return false;
    }
    return true;
}

namespace {

std::wstring ImagePath(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        return L"";
    }
    std::wstring path(32768, L'\0');
    DWORD length = (DWORD)path.size();
    bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &length);
    CloseHandle(process);
    path.resize(ok ? length : 0);
    return path;
}

std::vector<ProcessInfo> ListProcesses() {
    std::vector<ProcessInfo> processes;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return processes;
    }
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        processes.push_back({entry.th32ProcessID, entry.szExeFile, L""});
    }
    CloseHandle(snapshot);
    return processes;
}

}  // namespace

std::vector<ProcessInfo> FindProcesses(const std::vector<std::wstring>& names) {
    std::vector<ProcessInfo> found;
    for (ProcessInfo& process : ListProcesses()) {
        for (const std::wstring& name : names) {
            if (EqualsIgnoreCase(process.name, name)) {
                process.imagePath = ImagePath(process.pid);
                found.push_back(process);
                break;
            }
        }
    }
    return found;
}

bool GetProcessCommandLine(HANDLE process, std::wstring* commandLine, std::string* error) {
    // ProcessCommandLineInformation (60), Windows 8.1 and later. Needs only PROCESS_QUERY_LIMITED_INFORMATION.
    using NtQueryInformationProcessFn = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static auto query = reinterpret_cast<NtQueryInformationProcessFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    if (query == nullptr) {
        *error = "NtQueryInformationProcess not found";
        return false;
    }
    struct UnicodeString {
        USHORT length;
        USHORT maximumLength;
        PWSTR buffer;
    };
    ULONG size = 0;
    query(process, 60, nullptr, 0, &size);
    if (size < sizeof(UnicodeString) || size > 1024 * 1024) {
        *error = "can't read the process command line: " + ErrorText(GetLastError());
        return false;
    }
    std::vector<unsigned char> buffer(size);
    LONG status = query(process, 60, buffer.data(), size, &size);
    if (status < 0) {
        *error = "can't read the process command line (status " + std::to_string(status) + ")";
        return false;
    }
    const UnicodeString* text = reinterpret_cast<const UnicodeString*>(buffer.data());
    commandLine->assign(text->buffer, text->length / sizeof(wchar_t));
    return true;
}

bool GetProcessCommandLineById(DWORD pid, std::wstring* commandLine, std::string* error) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        *error = "can't open process " + std::to_string(pid) + ": " + ErrorText(GetLastError());
        return false;
    }
    bool ok = GetProcessCommandLine(process, commandLine, error);
    CloseHandle(process);
    return ok;
}

Elevation GetProcessElevation(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) {
        return GetLastError() == ERROR_ACCESS_DENIED ? Elevation::Yes : Elevation::Unknown;
    }
    HANDLE token = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) {
        DWORD error = GetLastError();
        CloseHandle(process);
        // A process we may not inspect most likely runs with more rights than us.
        return error == ERROR_ACCESS_DENIED ? Elevation::Yes : Elevation::Unknown;
    }
    TOKEN_ELEVATION elevation = {};
    DWORD length = 0;
    bool ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &length);
    CloseHandle(token);
    CloseHandle(process);
    if (!ok) {
        return Elevation::Unknown;
    }
    return elevation.TokenIsElevated ? Elevation::Yes : Elevation::No;
}

bool IsCurrentProcessElevated() { return GetProcessElevation(GetCurrentProcessId()) == Elevation::Yes; }

bool EndProcess(HANDLE process) {
    return TerminateProcess(process, 1) && WaitForSingleObject(process, 10000) == WAIT_OBJECT_0;
}

bool EndProcess(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
    if (process == nullptr) {
        return false;
    }
    bool ok = EndProcess(process);
    CloseHandle(process);
    return ok;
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

void SetEnv(const std::wstring& name, const std::wstring& value) {
    SetEnvironmentVariableW(name.c_str(), value.empty() ? nullptr : value.c_str());
}

bool ReadRegistryDword(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD* value) {
    DWORD size = sizeof(*value);
    return RegGetValueW(root, subKey, valueName, RRF_RT_REG_DWORD, nullptr, value, &size) == ERROR_SUCCESS;
}

std::string CLibraryPath(const std::wstring& path) {
    DWORD size = GetShortPathNameW(path.c_str(), nullptr, 0);
    if (size > 0) {
        std::wstring shortPath(size, L'\0');
        DWORD written = GetShortPathNameW(path.c_str(), shortPath.data(), size);
        if (written > 0 && written < size) {
            shortPath.resize(written);
            bool isAscii = std::all_of(shortPath.begin(), shortPath.end(), [](wchar_t c) { return c < 0x80; });
            if (isAscii) {
                return Narrow(shortPath);
            }
        }
    }
    return Narrow(path);
}

bool ReadRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* valueName, std::wstring* value) {
    DWORD size = 0;
    if (RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return false;
    }
    std::wstring buffer(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, buffer.data(), &size) != ERROR_SUCCESS) {
        return false;
    }
    buffer.resize(wcsnlen(buffer.c_str(), buffer.size()));
    *value = buffer;
    return true;
}
