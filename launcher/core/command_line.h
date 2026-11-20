#pragma once

#include <string>
#include <vector>

std::vector<std::wstring> SplitCommandLine(const std::wstring& commandLine);

std::wstring QuoteArgument(const std::wstring& argument, bool forceQuotes = false);

bool HasArgument(const std::wstring& commandLine, const std::wstring& argument);

// CS2 loads plugins only in this mode, with VAC off.
inline constexpr wchar_t kInsecure[] = L"-insecure";

// 2 forces TrueView on every demo (docs/validation.md, finding 55).
inline constexpr wchar_t kDemoPredict[] = L"+cl_demo_predict";

bool SetsConvar(const std::vector<std::wstring>& extra, const std::wstring& convar);

std::wstring Cs2CommandLine(const std::wstring& exe, const std::wstring& demo, const std::vector<std::wstring>& extra,
                            bool trueView);

// CS:GO loads server plugins only with -insecure too. The plugin plays the demo once the main menu is up (CS:GO
// Legacy's popup stops +playdemo otherwise).
std::wstring CsgoCommandLine(const std::wstring& exe, const std::wstring& demo, const std::vector<std::wstring>& extra);

bool IsBasicLatin(const std::wstring& text);
