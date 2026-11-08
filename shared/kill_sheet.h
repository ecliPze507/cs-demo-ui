#pragma once

#include <string>

std::wstring KillSheetPathFor(const std::wstring& demo);
std::wstring KillSheetFallbackFolder(const std::wstring& dataFolder);

enum class KillSheetResult { Written, WrittenToFallback, AlreadyThere, Failed };
struct KillSheetWrite {
    KillSheetResult result = KillSheetResult::Failed;
    std::wstring path;
    std::string error;
};
KillSheetWrite WriteKillSheetFile(const std::wstring& path, const std::wstring& fallbackFolder,
                                  const std::string& bytes);
