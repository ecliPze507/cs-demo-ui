#pragma once

// Just enough of Valve's text KeyValues format (VDF/ACF) to read Steam's libraryfolders.vdf and appmanifest files.

#include <string>
#include <vector>

struct VdfNode {
    std::string key;
    std::string value;  // empty for a block
    bool isBlock = false;
    std::vector<VdfNode> children;
};

// Parses the whole text into the children of *root. Handles quoted and bare tokens, escapes and // comments.
bool ParseVdf(const std::string& text, VdfNode* root, std::string* error);

// The first child with this key (case-insensitive), or nullptr.
const VdfNode* FindVdfChild(const VdfNode& node, const std::string& key);

// From a parsed libraryfolders.vdf: the "path" of every library whose "apps" block lists appId, in file order. Older
// files list bare paths with no apps; those are returned too, after the matches, for the caller to check on disk.
std::vector<std::string> FindSteamLibraries(const VdfNode& root, const std::string& appId);
