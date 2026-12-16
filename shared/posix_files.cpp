// The part of win_files.h the Linux plugin uses (hud.mk). wchar_t is UTF-32 on Linux, and C library paths are UTF-8.
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

#include "win_files.h"

std::wstring Widen(const std::string& utf8) {
    std::wstring wide;
    wide.reserve(utf8.size());
    size_t i = 0;
    while (i < utf8.size()) {
        unsigned char c = (unsigned char)utf8[i];
        int extra = c < 0x80 ? 0 : (c >> 5) == 0x6 ? 1 : (c >> 4) == 0xE ? 2 : (c >> 3) == 0x1E ? 3 : -1;
        if (extra < 0 || i + (size_t)extra >= utf8.size()) {
            wide += L'\xFFFD';
            i++;
            continue;
        }
        char32_t code = extra == 0 ? c : c & (0x3F >> extra);
        bool ok = true;
        for (int k = 1; k <= extra; k++) {
            unsigned char next = (unsigned char)utf8[i + k];
            ok = ok && (next & 0xC0) == 0x80;
            code = (code << 6) | (next & 0x3F);
        }
        if (!ok) {
            wide += L'\xFFFD';
            i++;
            continue;
        }
        wide += (wchar_t)code;
        i += extra + 1;
    }
    return wide;
}

std::wstring WidenCLibraryPath(const std::string& path) { return Widen(path); }

std::string Narrow(const std::wstring& wide) {
    std::string utf8;
    utf8.reserve(wide.size());
    for (wchar_t w : wide) {
        char32_t c = (char32_t)w;
        if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
            c = 0xFFFD;
        }
        if (c < 0x80) {
            utf8 += (char)c;
        } else if (c < 0x800) {
            utf8 += (char)(0xC0 | (c >> 6));
            utf8 += (char)(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            utf8 += (char)(0xE0 | (c >> 12));
            utf8 += (char)(0x80 | ((c >> 6) & 0x3F));
            utf8 += (char)(0x80 | (c & 0x3F));
        } else {
            utf8 += (char)(0xF0 | (c >> 18));
            utf8 += (char)(0x80 | ((c >> 12) & 0x3F));
            utf8 += (char)(0x80 | ((c >> 6) & 0x3F));
            utf8 += (char)(0x80 | (c & 0x3F));
        }
    }
    return utf8;
}

std::string ErrorText(unsigned long error) {
    return std::string(strerror((int)error)) + " (error " + std::to_string(error) + ")";
}

std::wstring GetEnv(const wchar_t* name) {
    const char* value = getenv(Narrow(name).c_str());
    return value != nullptr ? Widen(value) : L"";
}

// Same contract as the Windows version: write the temp file, flush it, rename it over the path.
bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error) {
    std::string target = Narrow(path);
    std::string temp = Narrow(tempPath);
    int file = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (file < 0) {
        *error = "can't create " + temp + ": " + ErrorText(errno);
        return false;
    }
    size_t done = 0;
    bool ok = true;
    while (ok && done < bytes.size()) {
        ssize_t written = write(file, bytes.data() + done, bytes.size() - done);
        if (written < 0 && errno == EINTR) {
            continue;
        }
        ok = written > 0;
        done += ok ? (size_t)written : 0;
    }
    ok = ok && fsync(file) == 0;
    int writeError = errno;
    close(file);
    if (!ok) {
        unlink(temp.c_str());
        *error = "can't write " + temp + ": " + ErrorText(writeError);
        return false;
    }
    if (rename(temp.c_str(), target.c_str()) != 0) {
        int moveError = errno;
        unlink(temp.c_str());
        *error = "can't replace " + target + ": " + ErrorText(moveError);
        return false;
    }
    return true;
}
