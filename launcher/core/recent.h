#pragma once

#include <string>
#include <vector>

// cs-demo-ui.exe's recent demos: one full path per line, UTF-8, newest first.
inline constexpr size_t kRecentDemos = 5;

std::vector<std::wstring> ParseRecent(const std::string& text);
std::string FormatRecent(const std::vector<std::wstring>& demos);

// Puts demo first, without a second copy of it (paths compare without case), and keeps at most keep.
void AddRecent(std::vector<std::wstring>* demos, const std::wstring& demo, size_t keep = kRecentDemos);

// The map in a demo's first bytes: CS2's file header message, or the CS:GO header's map field. Empty if unknown.
inline constexpr size_t kDemoMapBytes = 4096;
std::string DemoMapName(const std::string& start);
