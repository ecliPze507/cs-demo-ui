#pragma once

#include <cstdint>
#include <string>
#include <vector>

// A one-sheet Excel workbook (.xlsx), written without a library: a zip of a few XML parts, stored uncompressed. For
// the kill sheet (hud_kill_sheet.h), which a video maker fills in while he watches: Excel in any language opens it as
// columns (a comma CSV opens as one squashed column where the list separator is a semicolon), Google Sheets imports
// it, and a column can offer a list of answers so his calls stay countable. Pure, for the unit tests.

struct XlsxCell {
    bool isNumber = false;
    double number = 0.0;
    std::string text;  // UTF-8; empty with isNumber false: an empty cell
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
    std::string name;                         // the tab's name, up to 31 characters
    std::vector<std::string> header;          // the first row, bold, frozen, with a filter on every column
    std::vector<double> widths;               // per column, in characters; missing ones keep Excel's default
    std::vector<std::vector<XlsxCell>> rows;  // after the header
    // A column (0 = A) whose cells under the header offer this list of answers; other text is still accepted. -1 none.
    int listColumn = -1;
    std::vector<std::string> listValues;
};

// "A" for 0, "Z" for 25, "AA" for 26.
std::string XlsxColumnName(int column);
// Text for an XML element or attribute: & < > " escaped, control characters other than tab and newline dropped
// (XML 1.0 can't hold them).
std::string XlsxEscape(const std::string& text);
// The CRC-32 a zip entry carries (the zlib one).
uint32_t XlsxCrc32(const std::string& data);

struct XlsxEntry {
    std::string name;
    std::string data;
};
// A zip archive of these entries, stored (no compression), dated 1 Jan 2026.
std::string XlsxZip(const std::vector<XlsxEntry>& entries);

// The workbook's parts, then the zipped file's bytes.
std::vector<XlsxEntry> XlsxParts(const XlsxSheet& sheet);
std::string XlsxWorkbook(const XlsxSheet& sheet);
