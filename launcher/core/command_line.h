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

// TrueView forced on: CS2 then draws the spectated player from their own commands on every demo, not only on demos of
// its own version, and the panel follows that player's clock (docs/validation.md, finding 55). Only with a history
// file: without one the panel can't follow, and stays on the tick on screen. It isn't saved to the Steam account's cfg.
// Left out when the extra launch options set it.
inline constexpr wchar_t kDemoPredict[] = L"+cl_demo_predict";

// Whether the extra launch options set this convar ("+name"): an argument that is it, or it and a space and a value,
// in any case, as CS2 reads them.
bool SetsConvar(const std::vector<std::wstring>& extra, const std::wstring& convar);

// cs2.exe -insecure -novid +cl_demo_predict 2 +playdemo "<demo>", then the extra launch options. Without trueView, or
// when the extra options set it, there's no +cl_demo_predict 2.
std::wstring Cs2CommandLine(const std::wstring& exe, const std::wstring& demo, const std::vector<std::wstring>& extra,
                            bool trueView);

// Only ASCII (U+0000 to U+007F). CS2 fails to play demos from paths with other characters.
bool IsBasicLatin(const std::wstring& text);
