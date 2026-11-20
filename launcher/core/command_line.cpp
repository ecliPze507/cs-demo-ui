#include "command_line.h"

namespace {

bool IsSpace(wchar_t c) { return c == L' ' || c == L'\t'; }

wchar_t AsciiLower(wchar_t c) { return c >= L'A' && c <= L'Z' ? (wchar_t)(c - L'A' + L'a') : c; }

}  // namespace

std::vector<std::wstring> SplitCommandLine(const std::wstring& commandLine) {
    std::vector<std::wstring> arguments;
    size_t i = 0;
    const size_t n = commandLine.size();

    std::wstring program;
    if (i < n && commandLine[i] == L'"') {
        i++;
        while (i < n && commandLine[i] != L'"') {
            program += commandLine[i++];
        }
        if (i < n) {
            i++;
        }
    } else {
        while (i < n && !IsSpace(commandLine[i])) {
            program += commandLine[i++];
        }
    }
    arguments.push_back(program);

    while (true) {
        while (i < n && IsSpace(commandLine[i])) {
            i++;
        }
        if (i >= n) {
            break;
        }
        std::wstring argument;
        bool inQuotes = false;
        while (i < n && (inQuotes || !IsSpace(commandLine[i]))) {
            if (commandLine[i] == L'\\') {
                size_t backslashes = 0;
                while (i < n && commandLine[i] == L'\\') {
                    backslashes++;
                    i++;
                }
                if (i < n && commandLine[i] == L'"') {
                    argument.append(backslashes / 2, L'\\');
                    if (backslashes % 2 == 1) {
                        argument += L'"';
                        i++;
                    }
                } else {
                    argument.append(backslashes, L'\\');
                }
            } else if (commandLine[i] == L'"') {
                if (inQuotes && i + 1 < n && commandLine[i + 1] == L'"') {
                    argument += L'"';
                    i += 2;
                } else {
                    inQuotes = !inQuotes;
                    i++;
                }
            } else {
                argument += commandLine[i++];
            }
        }
        arguments.push_back(argument);
    }
    return arguments;
}

std::wstring QuoteArgument(const std::wstring& argument, bool forceQuotes) {
    bool needsQuotes = forceQuotes || argument.empty() || argument.find_first_of(L" \t\n\v\"") != std::wstring::npos;
    if (!needsQuotes) {
        return argument;
    }
    std::wstring quoted = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : argument) {
        if (c == L'\\') {
            backslashes++;
            continue;
        }
        if (c == L'"') {
            quoted.append(backslashes * 2 + 1, L'\\');
        } else {
            quoted.append(backslashes, L'\\');
        }
        backslashes = 0;
        quoted += c;
    }
    quoted.append(backslashes * 2, L'\\');
    quoted += L'"';
    return quoted;
}

bool HasArgument(const std::wstring& commandLine, const std::wstring& argument) {
    std::vector<std::wstring> arguments = SplitCommandLine(commandLine);
    for (size_t i = 1; i < arguments.size(); i++) {
        if (arguments[i] == argument) {
            return true;
        }
    }
    return false;
}

bool SetsConvar(const std::vector<std::wstring>& extra, const std::wstring& convar) {
    for (const std::wstring& argument : extra) {
        if (argument.size() < convar.size() || (argument.size() > convar.size() && !IsSpace(argument[convar.size()]))) {
            continue;
        }
        bool same = true;
        for (size_t i = 0; i < convar.size() && same; i++) {
            same = AsciiLower(argument[i]) == AsciiLower(convar[i]);
        }
        if (same) {
            return true;
        }
    }
    return false;
}

std::wstring Cs2CommandLine(const std::wstring& exe, const std::wstring& demo, const std::vector<std::wstring>& extra,
                            bool trueView) {
    std::wstring commandLine = QuoteArgument(exe, true) + L" " + kInsecure + L" -novid";
    if (trueView && !SetsConvar(extra, kDemoPredict)) {
        commandLine += std::wstring(L" ") + kDemoPredict + L" 2";
    }
    commandLine += L" +playdemo " + QuoteArgument(demo, true);
    for (const std::wstring& argument : extra) {
        commandLine += L" " + QuoteArgument(argument);
    }
    return commandLine;
}

std::wstring CsgoCommandLine(const std::wstring& exe, const std::wstring& demo,
                             const std::vector<std::wstring>& extra) {
    std::wstring commandLine =
        QuoteArgument(exe, true) + L" " + kInsecure + L" -novid +playdemo " + QuoteArgument(demo, true);
    for (const std::wstring& argument : extra) {
        commandLine += L" " + QuoteArgument(argument);
    }
    return commandLine;
}

bool IsBasicLatin(const std::wstring& text) {
    for (wchar_t c : text) {
        if (c > 0x7f) {
            return false;
        }
    }
    return true;
}
