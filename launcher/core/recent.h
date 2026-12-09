#pragma once

#include <string>
#include <vector>

inline constexpr size_t kRecentDemos = 5;

std::vector<std::wstring> ParseRecent(const std::string& text);
std::string FormatRecent(const std::vector<std::wstring>& demos);

void AddRecent(std::vector<std::wstring>* demos, const std::wstring& demo, size_t keep = kRecentDemos);

inline constexpr size_t kDemoMapBytes = 4096;
std::string DemoMapName(const std::string& start);
