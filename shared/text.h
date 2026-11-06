#pragma once

// String helpers the plugin and the launcher share. Pure, for the unit tests.

#include <string>

// Without spaces, tabs and line breaks at either end.
std::string Trim(const std::string& text);
// ASCII letters in lower case.
std::string Lower(std::string text);
bool EndsWith(const std::wstring& text, const std::wstring& end);
