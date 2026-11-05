#include "vdf.h"

#include <cctype>

namespace {

struct Token {
    enum Kind { String, Open, Close, End } kind;
    std::string text;
};

class Tokenizer {
   public:
    explicit Tokenizer(const std::string& text) : text_(text) {}

    bool Next(Token* token, std::string* error) {
        SkipSpaceAndComments();
        if (pos_ >= text_.size()) {
            *token = {Token::End, ""};
            return true;
        }
        char c = text_[pos_];
        if (c == '{' || c == '}') {
            pos_++;
            *token = {c == '{' ? Token::Open : Token::Close, ""};
            return true;
        }
        std::string value;
        if (c == '"') {
            pos_++;
            while (pos_ < text_.size() && text_[pos_] != '"') {
                char ch = text_[pos_++];
                if (ch == '\\' && pos_ < text_.size()) {
                    char next = text_[pos_++];
                    ch = next == 'n' ? '\n' : next == 't' ? '\t' : next;
                }
                value += ch;
            }
            if (pos_ >= text_.size()) {
                *error = "unterminated string";
                return false;
            }
            pos_++;
        } else {
            while (pos_ < text_.size() && !std::isspace((unsigned char)text_[pos_]) && text_[pos_] != '{' &&
                   text_[pos_] != '}' && text_[pos_] != '"') {
                value += text_[pos_++];
            }
        }
        *token = {Token::String, value};
        return true;
    }

   private:
    void SkipSpaceAndComments() {
        while (pos_ < text_.size()) {
            if (std::isspace((unsigned char)text_[pos_])) {
                pos_++;
            } else if (text_.compare(pos_, 2, "//") == 0) {
                size_t newline = text_.find('\n', pos_);
                pos_ = newline == std::string::npos ? text_.size() : newline + 1;
            } else {
                break;
            }
        }
    }

    const std::string& text_;
    size_t pos_ = 0;
};

bool ParseBlock(Tokenizer& tokenizer, VdfNode* block, bool isRoot, int depth, std::string* error) {
    if (depth > 32) {
        *error = "nested too deeply";
        return false;
    }
    while (true) {
        Token key;
        if (!tokenizer.Next(&key, error)) {
            return false;
        }
        if (key.kind == Token::End) {
            if (!isRoot) {
                *error = "missing }";
                return false;
            }
            return true;
        }
        if (key.kind == Token::Close) {
            if (isRoot) {
                *error = "unexpected }";
                return false;
            }
            return true;
        }
        if (key.kind != Token::String) {
            *error = "expected a key";
            return false;
        }
        Token value;
        if (!tokenizer.Next(&value, error)) {
            return false;
        }
        VdfNode child;
        child.key = key.text;
        if (value.kind == Token::Open) {
            child.isBlock = true;
            if (!ParseBlock(tokenizer, &child, false, depth + 1, error)) {
                return false;
            }
        } else if (value.kind == Token::String) {
            child.value = value.text;
        } else {
            *error = "expected a value after \"" + key.text + "\"";
            return false;
        }
        block->children.push_back(child);
    }
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool ParseVdf(const std::string& text, VdfNode* root, std::string* error) {
    *root = VdfNode();
    root->isBlock = true;
    Tokenizer tokenizer(text);
    return ParseBlock(tokenizer, root, true, 0, error);
}

const VdfNode* FindVdfChild(const VdfNode& node, const std::string& key) {
    for (const VdfNode& child : node.children) {
        if (EqualsIgnoreCase(child.key, key)) {
            return &child;
        }
    }
    return nullptr;
}

std::vector<std::string> FindSteamLibraries(const VdfNode& root, const std::string& appId) {
    std::vector<std::string> matches;
    std::vector<std::string> unknown;
    const VdfNode* folders = FindVdfChild(root, "libraryfolders");
    if (folders == nullptr || !folders->isBlock) {
        return matches;
    }
    for (const VdfNode& library : folders->children) {
        if (!library.isBlock) {
            // Old format: "1" "D:\\SteamLibrary". Skip scalar settings such as "contentstatsid".
            bool isIndex = !library.key.empty();
            for (char c : library.key) {
                isIndex = isIndex && std::isdigit((unsigned char)c);
            }
            if (isIndex && !library.value.empty()) {
                unknown.push_back(library.value);
            }
            continue;
        }
        const VdfNode* path = FindVdfChild(library, "path");
        if (path == nullptr || path->isBlock || path->value.empty()) {
            continue;
        }
        const VdfNode* apps = FindVdfChild(library, "apps");
        if (apps == nullptr) {
            unknown.push_back(path->value);
        } else if (FindVdfChild(*apps, appId) != nullptr) {
            matches.push_back(path->value);
        }
    }
    matches.insert(matches.end(), unknown.begin(), unknown.end());
    return matches;
}
