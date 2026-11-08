#pragma once

#include <string>
#include <vector>

struct VdfNode {
    std::string key;
    std::string value;
    bool isBlock = false;
    std::vector<VdfNode> children;
};

bool ParseVdf(const std::string& text, VdfNode* root, std::string* error);

const VdfNode* FindVdfChild(const VdfNode& node, const std::string& key);

std::vector<std::string> FindSteamLibraries(const VdfNode& root, const std::string& appId);
