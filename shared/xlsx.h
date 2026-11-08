#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Not CSV: Excel opens a comma CSV as one column where the list separator is a semicolon.

struct XlsxCell {
    bool isNumber = false;
    double number = 0.0;
    std::string text;
};

inline XlsxCell XlsxText(const std::string& text) {
    XlsxCell cell;
    cell.text = text;
    return cell;
}

inline XlsxCell XlsxNumber(double number) {
    XlsxCell cell;
    cell.isNumber = true;
    cell.number = number;
    return cell;
}

struct XlsxSheet {
    std::string name;  // Excel allows 31 characters
    std::vector<std::string> header;
    std::vector<double> widths;  // in characters
    std::vector<std::vector<XlsxCell>> rows;
    int listColumn = -1;
    std::vector<std::string> listValues;
};

std::string XlsxColumnName(int column);
std::string XlsxEscape(const std::string& text);
uint32_t XlsxCrc32(const std::string& data);

struct XlsxEntry {
    std::string name;
    std::string data;
};
std::string XlsxZip(const std::vector<XlsxEntry>& entries);

std::vector<XlsxEntry> XlsxParts(const XlsxSheet& sheet);
std::string XlsxWorkbook(const XlsxSheet& sheet);
