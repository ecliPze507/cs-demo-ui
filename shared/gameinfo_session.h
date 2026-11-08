#pragma once

#include <string>

constexpr const char* kSessionFolder = "cs_demo_ui";
constexpr const char* kSessionMarker = "// cs-demo-ui session";
constexpr const char* kGameinfoTempSuffix = ".cs-demo-ui.tmp";

bool InsertSessionLine(const std::string& content, const std::string& sessionId, std::string* result,
                       std::string* error);

int RemoveSessionLines(const std::string& content, std::string* result);

bool HasSessionLine(const std::string& content);

bool HasCsdmLine(const std::string& content);
