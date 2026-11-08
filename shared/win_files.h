#pragma once

#include <string>

std::wstring Widen(const std::string& utf8);
std::string Narrow(const std::wstring& wide);
std::wstring WidenCLibraryPath(const std::string& path);
std::string ErrorText(unsigned long error);

std::wstring GetEnv(const wchar_t* name);
std::wstring HudDataFolder();

bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
std::wstring FullPath(const std::wstring& path);
bool CreateFolderTree(const std::wstring& path, std::string* error);

bool WriteFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                     std::string* error);
bool WriteNewFileAtomic(const std::wstring& path, const std::wstring& tempPath, const std::string& bytes,
                        bool* alreadyThere, std::string* error);
