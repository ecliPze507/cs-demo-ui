#include "xlsx.h"

#include <cmath>
#include <cstdio>

std::string XlsxColumnName(int column) {
    std::string name;
    for (int n = column + 1; n > 0; n = (n - 1) / 26) {
        name.insert(name.begin(), (char)('A' + (n - 1) % 26));
    }
    return name;
}

std::string XlsxEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        unsigned char u = (unsigned char)c;
        switch (c) {
            case '&':
                out += "&amp;";
                break;
            case '<':
                out += "&lt;";
                break;
            case '>':
                out += "&gt;";
                break;
            case '"':
                out += "&quot;";
                break;
            default:
                if (u >= 0x20 || c == '\t' || c == '\n') {
                    out += c;
                }
                break;
        }
    }
    return out;
}

uint32_t XlsxCrc32(const std::string& data) {
    static uint32_t table[256];
    static bool isReady = false;
    if (!isReady) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t value = i;
            for (int bit = 0; bit < 8; bit++) {
                value = (value & 1) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;
            }
            table[i] = value;
        }
        isReady = true;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (char c : data) {
        crc = table[(crc ^ (unsigned char)c) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

static void Put16(std::string* out, uint32_t value) {
    out->push_back((char)(value & 0xFF));
    out->push_back((char)((value >> 8) & 0xFF));
}

static void Put32(std::string* out, uint32_t value) {
    Put16(out, value & 0xFFFF);
    Put16(out, value >> 16);
}

std::string XlsxZip(const std::vector<XlsxEntry>& entries) {
    // MS-DOS date and time: 1 Jan 2026, 00:00, so the same sheet always makes the same bytes.
    constexpr uint32_t kDosTime = 0;
    constexpr uint32_t kDosDate = ((2026 - 1980) << 9) | (1 << 5) | 1;
    std::string zip;
    std::string directory;
    for (const XlsxEntry& entry : entries) {
        uint32_t offset = (uint32_t)zip.size();
        uint32_t crc = XlsxCrc32(entry.data);
        uint32_t size = (uint32_t)entry.data.size();
        Put32(&zip, 0x04034B50);  // local file header
        Put16(&zip, 20);          // version needed: 2.0
        Put16(&zip, 0);           // flags
        Put16(&zip, 0);           // stored
        Put16(&zip, kDosTime);
        Put16(&zip, kDosDate);
        Put32(&zip, crc);
        Put32(&zip, size);
        Put32(&zip, size);
        Put16(&zip, (uint32_t)entry.name.size());
        Put16(&zip, 0);  // extra field
        zip += entry.name;
        zip += entry.data;

        Put32(&directory, 0x02014B50);  // central directory header
        Put16(&directory, 20);          // made by: 2.0, MS-DOS
        Put16(&directory, 20);
        Put16(&directory, 0);
        Put16(&directory, 0);
        Put16(&directory, kDosTime);
        Put16(&directory, kDosDate);
        Put32(&directory, crc);
        Put32(&directory, size);
        Put32(&directory, size);
        Put16(&directory, (uint32_t)entry.name.size());
        Put16(&directory, 0);  // extra field
        Put16(&directory, 0);  // comment
        Put16(&directory, 0);  // disk
        Put16(&directory, 0);  // internal attributes
        Put32(&directory, 0);  // external attributes
        Put32(&directory, offset);
        directory += entry.name;
    }
    uint32_t directoryOffset = (uint32_t)zip.size();
    zip += directory;
    Put32(&zip, 0x06054B50);  // end of central directory
    Put16(&zip, 0);
    Put16(&zip, 0);
    Put16(&zip, (uint32_t)entries.size());
    Put16(&zip, (uint32_t)entries.size());
    Put32(&zip, (uint32_t)directory.size());
    Put32(&zip, directoryOffset);
    Put16(&zip, 0);  // comment
    return zip;
}

static const char* const kXmlDeclaration = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
static const char* const kMain = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
static const char* const kRelationships = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";

// A cell's XML; s="1" is the bold header style.
static std::string CellXml(const XlsxCell& cell, int column, int row, bool isHeader) {
    std::string reference = XlsxColumnName(column) + std::to_string(row);
    std::string style = isHeader ? " s=\"1\"" : "";
    if (cell.isNumber) {
        if (!std::isfinite(cell.number)) {
            return "";
        }
        char number[32];
        snprintf(number, sizeof(number), "%.10g", cell.number);
        return "<c r=\"" + reference + "\"" + style + "><v>" + number + "</v></c>";
    }
    if (cell.text.empty()) {
        return "";
    }
    bool hasEdgeSpace = cell.text.front() == ' ' || cell.text.back() == ' ';
    return "<c r=\"" + reference + "\"" + style + " t=\"inlineStr\"><is><t" +
           (hasEdgeSpace ? " xml:space=\"preserve\"" : "") + ">" + XlsxEscape(cell.text) + "</t></is></c>";
}

std::vector<XlsxEntry> XlsxParts(const XlsxSheet& sheet) {
    int columns = (int)sheet.header.size();
    for (const std::vector<XlsxCell>& row : sheet.rows) {
        columns = (int)row.size() > columns ? (int)row.size() : columns;
    }
    columns = columns > 0 ? columns : 1;
    int lastRow = 1 + (int)sheet.rows.size();
    std::string lastColumn = XlsxColumnName(columns - 1);
    std::string name = sheet.name.empty() ? "Sheet1" : sheet.name.substr(0, 31);

    std::vector<XlsxEntry> parts;
    parts.push_back({"[Content_Types].xml",
                     std::string(kXmlDeclaration) +
                         "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                         "<Default Extension=\"rels\" "
                         "ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                         "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                         "<Override PartName=\"/xl/workbook.xml\" "
                         "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
                         "<Override PartName=\"/xl/worksheets/sheet1.xml\" "
                         "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
                         "<Override PartName=\"/xl/styles.xml\" "
                         "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
                         "</Types>"});
    parts.push_back({"_rels/.rels", std::string(kXmlDeclaration) +
                                        "<Relationships "
                                        "xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                                        "<Relationship Id=\"rId1\" Type=\"" +
                                        kRelationships + "/officeDocument\" Target=\"xl/workbook.xml\"/>" +
                                        "</Relationships>"});
    parts.push_back({"xl/workbook.xml", std::string(kXmlDeclaration) + "<workbook xmlns=\"" + kMain + "\" xmlns:r=\"" +
                                            kRelationships + "\"><sheets><sheet name=\"" + XlsxEscape(name) +
                                            "\" sheetId=\"1\" r:id=\"rId1\"/></sheets>" +
                                            "<definedNames><definedName name=\"_xlnm._FilterDatabase\" "
                                            "localSheetId=\"0\" hidden=\"1\">'" +
                                            XlsxEscape(name) + "'!$A$1:$" + lastColumn + "$" + std::to_string(lastRow) +
                                            "</definedName></definedNames></workbook>"});
    parts.push_back({"xl/_rels/workbook.xml.rels",
                     std::string(kXmlDeclaration) +
                         "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                         "<Relationship Id=\"rId1\" Type=\"" +
                         kRelationships +
                         "/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
                         "<Relationship Id=\"rId2\" Type=\"" +
                         kRelationships + "/styles\" Target=\"styles.xml\"/></Relationships>"});
    parts.push_back({"xl/styles.xml", std::string(kXmlDeclaration) + "<styleSheet xmlns=\"" + kMain + "\">" +
                                          "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font>"
                                          "<font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts>"
                                          "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill>"
                                          "<fill><patternFill patternType=\"gray125\"/></fill></fills>"
                                          "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/>"
                                          "</border></borders>"
                                          "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" "
                                          "borderId=\"0\"/></cellStyleXfs>"
                                          "<cellXfs count=\"2\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" "
                                          "borderId=\"0\" xfId=\"0\"/><xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" "
                                          "borderId=\"0\" xfId=\"0\" applyFont=\"1\"/></cellXfs>"
                                          "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" "
                                          "builtinId=\"0\"/></cellStyles></styleSheet>"});

    std::string xml = std::string(kXmlDeclaration) + "<worksheet xmlns=\"" + kMain + "\" xmlns:r=\"" + kRelationships +
                      "\"><dimension ref=\"A1:" + lastColumn + std::to_string(lastRow) + "\"/>" +
                      "<sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" "
                      "activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews>"
                      "<sheetFormatPr defaultRowHeight=\"15\"/>";
    if (!sheet.widths.empty()) {
        xml += "<cols>";
        for (size_t i = 0; i < sheet.widths.size(); i++) {
            char width[32];
            snprintf(width, sizeof(width), "%.4g", sheet.widths[i]);
            xml += "<col min=\"" + std::to_string(i + 1) + "\" max=\"" + std::to_string(i + 1) + "\" width=\"" + width +
                   "\" customWidth=\"1\"/>";
        }
        xml += "</cols>";
    }
    xml += "<sheetData><row r=\"1\">";
    for (size_t i = 0; i < sheet.header.size(); i++) {
        xml += CellXml(XlsxText(sheet.header[i]), (int)i, 1, true);
    }
    xml += "</row>";
    for (size_t r = 0; r < sheet.rows.size(); r++) {
        int row = (int)r + 2;
        xml += "<row r=\"" + std::to_string(row) + "\">";
        for (size_t c = 0; c < sheet.rows[r].size(); c++) {
            xml += CellXml(sheet.rows[r][c], (int)c, row, false);
        }
        xml += "</row>";
    }
    xml += "</sheetData><autoFilter ref=\"A1:" + lastColumn + std::to_string(lastRow) + "\"/>";
    if (sheet.listColumn >= 0 && !sheet.listValues.empty()) {
        std::string list;
        for (const std::string& value : sheet.listValues) {
            list += (list.empty() ? "" : ",") + value;
        }
        std::string column = XlsxColumnName(sheet.listColumn);
        // To the last row a sheet can have: answers typed under the kills (a note row) still get the list.
        xml +=
            "<dataValidations count=\"1\"><dataValidation type=\"list\" allowBlank=\"1\" showErrorMessage=\"0\" "
            "sqref=\"" +
            column + "2:" + column + "1048576\"><formula1>\"" + XlsxEscape(list) +
            "\"</formula1></dataValidation></dataValidations>";
    }
    xml += "</worksheet>";
    parts.push_back({"xl/worksheets/sheet1.xml", xml});
    return parts;
}

std::string XlsxWorkbook(const XlsxSheet& sheet) { return XlsxZip(XlsxParts(sheet)); }
