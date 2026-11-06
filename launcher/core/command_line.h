#pragma once

// Windows command lines: building the one CS2 starts with, and reading one back to check for -insecure.

#include <string>
#include <vector>

// Splits a full command line (program first) like the MSVC runtime does: whitespace between arguments, quotes group,
// backslashes escape only before a quote, "" inside quotes is a literal quote. The program name takes no escapes.
std::vector<std::wstring> SplitCommandLine(const std::wstring& commandLine);

// Quotes an argument so SplitCommandLine gives it back unchanged. forceQuotes quotes it even without spaces.
std::wstring QuoteArgument(const std::wstring& argument, bool forceQuotes = false);

// Whether any argument after the program is exactly this one (case-sensitive, as the plugin checks).
bool HasArgument(const std::wstring& commandLine, const std::wstring& argument);

// CS2 loads plugins only in this mode, with VAC off.
inline constexpr wchar_t kInsecure[] = L"-insecure";

// cs2.exe -insecure -novid +playdemo "<demo>", then the extra launch options.
std::wstring Cs2CommandLine(const std::wstring& exe, const std::wstring& demo, const std::vector<std::wstring>& extra);

// Only ASCII (U+0000 to U+007F). CS2 fails to play demos from paths with other characters.
bool IsBasicLatin(const std::wstring& text);
