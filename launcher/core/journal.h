#pragma once

#include <string>

struct Journal {
    std::string gameRoot;
    std::string gameinfoBefore;
};

std::string SerializeJournal(const Journal& journal);
bool ParseJournal(const std::string& text, Journal* journal, std::string* error);
