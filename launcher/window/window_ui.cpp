#include "window_ui.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

#include "hud_fonts_resources.h"
#include "imgui.h"

// File-scope statics: a function-local one with a run-time initializer would put the build folder in the binary.
static ImFont* g_semiBold = nullptr;
static ImFont* g_bold = nullptr;
static float g_scale = 1.f;
static std::string g_segoe;
static std::string g_yahei;
static std::vector<UiItem>* g_drawn = nullptr;

// The panel's ink and state colours (hud_panel_model.h), on CS2's dark ground.
static constexpr ImU32 kGround = IM_COL32(14, 16, 19, 255);
static constexpr ImU32 kInk = IM_COL32(242, 242, 242, 255);
static constexpr ImU32 kSoft = IM_COL32(186, 191, 198, 255);
static constexpr ImU32 kMuted = IM_COL32(124, 131, 141, 255);
static constexpr ImU32 kLine = IM_COL32(255, 255, 255, 34);
static constexpr ImU32 kGreen = IM_COL32(163, 227, 91, 255);
static constexpr ImU32 kAmber = IM_COL32(242, 179, 61, 255);
static constexpr ImU32 kRed = IM_COL32(239, 75, 63, 255);

static constexpr float kBody = 16.f;
static constexpr float kSmall = 13.5f;
static constexpr float kTitle = 22.f;
static constexpr float kLabel = 12.5f;
static constexpr float kRowIndent = 24.f;

static float Px(float dip) { return dip * g_scale; }

// Records the last item for HUD_DEV_WINDOW_DUMP.
static void Drawn(const char* kind, const std::string& text) {
    if (g_drawn != nullptr) {
        ImVec2 min = ImGui::GetItemRectMin();
        ImVec2 max = ImGui::GetItemRectMax();
        g_drawn->push_back({kind, text, min.x, min.y, max.x, max.y});
    }
}

static bool FindEmbeddedFont(int id, void** data, int* size) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&SetUpWindowFonts, &module)) {
        return false;
    }
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
    HGLOBAL handle = resource != nullptr ? LoadResource(module, resource) : nullptr;
    *data = handle != nullptr ? LockResource(handle) : nullptr;
    *size = resource != nullptr ? (int)SizeofResource(module, resource) : 0;
    return *data != nullptr && *size > 0;
}

static void ReadWindowsFont(const wchar_t* name, std::string* bytes) {
    wchar_t folder[MAX_PATH] = {};
    UINT length = GetWindowsDirectoryW(folder, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return;
    }
    std::wstring path = std::wstring(folder) + L"\\Fonts\\" + name;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    LARGE_INTEGER size = {};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < (64LL << 20)) {
        bytes->resize((size_t)size.QuadPart);
        DWORD read = 0;
        if (!ReadFile(file, bytes->data(), (DWORD)bytes->size(), &read, nullptr) || read != bytes->size()) {
            bytes->clear();
        }
    }
    CloseHandle(file);
}

static ImFont* LoadFace(int id) {
    void* data = nullptr;
    int size = 0;
    if (!FindEmbeddedFont(id, &data, &size)) {
        return nullptr;
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, size, 0.f, &config);
    for (std::string* fallback : {&g_segoe, &g_yahei}) {
        if (font != nullptr && !fallback->empty()) {
            ImFontConfig merge;
            merge.MergeMode = true;
            merge.FontDataOwnedByAtlas = false;
            ImGui::GetIO().Fonts->AddFontFromMemoryTTF(fallback->data(), (int)fallback->size(), 0.f, &merge);
        }
    }
    return font;
}

void SetUpWindowFonts() {
    ReadWindowsFont(L"segoeui.ttf", &g_segoe);
    ReadWindowsFont(L"msyh.ttc", &g_yahei);
    g_semiBold = LoadFace(IDR_HUD_FONT_SEMIBOLD);
    g_bold = LoadFace(IDR_HUD_FONT_BOLD);
    if (g_semiBold == nullptr) {
        g_semiBold = ImGui::GetIO().Fonts->AddFontDefault();
    }
    if (g_bold == nullptr) {
        g_bold = g_semiBold;
    }
}

void SetUpWindowStyle(float scale) {
    g_scale = scale;
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = ImVec2(24.f, 18.f);
    style.ItemSpacing = ImVec2(8.f, 6.f);
    style.FramePadding = ImVec2(6.f, 3.f);
    style.WindowRounding = 0.f;
    style.ChildRounding = 0.f;
    style.PopupRounding = 0.f;
    style.FrameRounding = 0.f;
    style.ScrollbarRounding = 0.f;
    style.GrabRounding = 0.f;
    style.WindowBorderSize = 0.f;
    style.ChildBorderSize = 0.f;
    style.PopupBorderSize = 1.f;
    style.ScrollbarSize = 6.f;
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(kGround);
    colors[ImGuiCol_ChildBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.094f, 0.106f, 0.122f, 1.f);
    colors[ImGuiCol_Border] = ImGui::ColorConvertU32ToFloat4(kLine);
    colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(kInk);
    colors[ImGuiCol_FrameBg] = ImVec4(1.f, 1.f, 1.f, 0.06f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(1.f, 1.f, 1.f, 0.09f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(1.f, 1.f, 1.f, 0.12f);
    colors[ImGuiCol_Header] = ImVec4(1.f, 1.f, 1.f, 0.06f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(1.f, 1.f, 1.f, 0.09f);
    colors[ImGuiCol_HeaderActive] = ImVec4(1.f, 1.f, 1.f, 0.12f);
    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.f, 0.f, 0.f, 0.f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(1.f, 1.f, 1.f, 0.14f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1.f, 1.f, 1.f, 0.22f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(1.f, 1.f, 1.f, 0.28f);
    colors[ImGuiCol_TextSelectedBg] = ImVec4(1.f, 1.f, 1.f, 0.18f);
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    style.FontSizeBase = kBody;
}

static void PushText(ImFont* font, float size, ImU32 color) {
    ImGui::PushFont(font, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
}

static void PopText() {
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// Wrapped at the window's edge.
static void Words(ImFont* font, float size, ImU32 color, const std::string& text) {
    PushText(font, size, color);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    PopText();
    Drawn("text", text);
}

static float TextWidth(ImFont* font, float size, const char* text) {
    ImGui::PushFont(font, size);
    float width = ImGui::CalcTextSize(text).x;
    ImGui::PopFont();
    return width;
}

// Text that acts: the main action is underlined, the others underline on hover.
static bool Link(const char* label, bool isMain = false, float size = kBody) {
    ImGui::PushFont(g_semiBold, size);
    ImVec2 textSize = ImGui::CalcTextSize(label);
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool isClicked = ImGui::InvisibleButton(label, ImVec2(textSize.x, textSize.y + Px(3.f)));
    Drawn("link", label);
    bool isHovered = ImGui::IsItemHovered();
    if (isHovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    ImU32 color = isMain || isHovered ? kInk : kSoft;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddText(at, color, label);
    if (isMain || isHovered) {
        float y = at.y + textSize.y + Px(1.f);
        draw->AddLine(ImVec2(at.x, y), ImVec2(at.x + textSize.x, y), color, Px(1.f));
    }
    ImGui::PopFont();
    return isClicked;
}

// Puts the next link on this line if it fits, else on the next.
static void NextLink(const char* label, float gap = 22.f) {
    float width = TextWidth(g_semiBold, kBody, label);
    ImGui::SameLine(0.f, Px(gap));
    if (ImGui::GetContentRegionAvail().x < width) {
        ImGui::NewLine();
    }
}

static void Rule() {
    ImVec2 at = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    ImGui::GetWindowDrawList()->AddLine(at, ImVec2(at.x + width, at.y), kLine, Px(1.f));
    ImGui::Dummy(ImVec2(width, Px(1.f)));
}

static void DashedRule(float y, float x0, float x1) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (float x = x0; x < x1; x += Px(10.f)) {
        draw->AddLine(ImVec2(x, y), ImVec2(x + Px(5.f) < x1 ? x + Px(5.f) : x1, y), kLine, Px(1.f));
    }
}

static void Mark(ImVec2 at, float lineHeight, RowMark mark) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float size = lineHeight * 0.5f;
    ImVec2 c(at.x + size * 0.5f + Px(2.f), at.y + lineHeight * 0.5f);
    float h = size * 0.5f;
    float thickness = Px(2.f);
    switch (mark) {
        case RowMark::Done: {
            ImVec2 points[3] = {ImVec2(c.x - h, c.y), ImVec2(c.x - h * 0.25f, c.y + h * 0.75f),
                                ImVec2(c.x + h, c.y - h * 0.8f)};
            draw->AddPolyline(points, 3, kGreen, ImDrawFlags_None, thickness);
            break;
        }
        case RowMark::Problem:
            draw->AddLine(ImVec2(c.x - h * 0.8f, c.y - h * 0.8f), ImVec2(c.x + h * 0.8f, c.y + h * 0.8f), kRed,
                          thickness);
            draw->AddLine(ImVec2(c.x - h * 0.8f, c.y + h * 0.8f), ImVec2(c.x + h * 0.8f, c.y - h * 0.8f), kRed,
                          thickness);
            break;
        case RowMark::Warning:
            draw->AddLine(ImVec2(c.x, c.y - h), ImVec2(c.x, c.y + h * 0.35f), kAmber, thickness);
            draw->AddCircleFilled(ImVec2(c.x, c.y + h * 0.85f), thickness * 0.6f, kAmber);
            break;
        case RowMark::Busy:
            draw->AddCircle(c, h * 0.7f, kMuted, 0, Px(1.5f));
            break;
    }
}

static void Row(RowMark mark, const std::string& text, float size = kBody) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushFont(g_semiBold, size);
    float lineHeight = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    Mark(at, lineHeight, mark);
    ImGui::Indent(Px(kRowIndent));
    Words(g_semiBold, size, mark == RowMark::Busy ? kSoft : kInk, text);
    ImGui::Unindent(Px(kRowIndent));
    if (g_drawn != nullptr) {
        static const char* const kinds[] = {"row-done", "row-busy", "row-warning", "row-problem"};
        g_drawn->back().kind = kinds[(int)mark];
    }
}

// A muted capital label on the left, and on the right an optional link.
// The right edge of the line, in window coordinates: call at the start of a line.
static float LineRight() { return ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x; }

static bool Header(const std::string& label, const char* link) {
    float right = LineRight();
    PushText(g_bold, kLabel, kMuted);
    ImGui::TextUnformatted(label.c_str());
    PopText();
    Drawn("label", label);
    if (link == nullptr) {
        return false;
    }
    float width = TextWidth(g_semiBold, kSmall, link);
    ImGui::SameLine(right - width);
    return Link(link, false, kSmall);
}

static std::string Upper(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
    }
    return text;
}

static void Triangle(ImVec2 at, float size, ImU32 color) {
    ImGui::GetWindowDrawList()->AddTriangleFilled(at, ImVec2(at.x + size, at.y),
                                                  ImVec2(at.x + size * 0.5f, at.y + size * 0.6f), color);
}

static void DrawMenu(UiResult* result, float right) {
    float dot = Px(2.f);
    float width = Px(22.f);
    ImGui::SameLine(right - width);
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushFont(g_bold, kLabel);
    float height = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    if (ImGui::InvisibleButton("menu", ImVec2(width, height))) {
        ImGui::OpenPopup("menu-popup");
    }
    Drawn("menu", "\xE2\x8B\xAF");
    bool isHovered = ImGui::IsItemHovered();
    for (int i = 0; i < 3; i++) {
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x + Px(4.f) + i * Px(7.f), at.y + height * 0.5f), dot,
                                                    isHovered ? kInk : kSoft);
    }
    ImGui::PushFont(g_semiBold, kBody);
    ImGui::SetNextWindowPos(ImVec2(at.x + width, at.y + height + Px(6.f)), ImGuiCond_Always, ImVec2(1.f, 0.f));
    if (ImGui::BeginPopup("menu-popup")) {
        struct MenuItem {
            const char* label;
            UiAction action;
        };
        static const MenuItem items[] = {{"Panel settings file", UiAction::PanelSettings},
                                         {"Clean up the game folder", UiAction::CleanUp},
                                         {"Open data folder", UiAction::OpenDataFolder},
                                         {"About", UiAction::About}};
        for (const MenuItem& item : items) {
            if (ImGui::Selectable(item.label)) {
                result->action = item.action;
            }
            Drawn("item", item.label);
        }
        ImGui::EndPopup();
    }
    ImGui::PopFont();
}

static const char* FollowWord(FollowMode mode) {
    switch (mode) {
        case FollowMode::Off:
            return "nobody";
        case FollowMode::Player:
            return "a player";
        default:
            return "you";
    }
}

// Returns the line's right edge for DrawChecks.
static float DrawFollow(WindowUi* ui, UiResult* result) {
    float right = LineRight();
    PushText(g_semiBold, kSmall, kMuted);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Camera follows");
    PopText();
    ImGui::SameLine(0.f, Px(8.f));
    ImVec2 at = ImGui::GetCursorScreenPos();
    if (Link(FollowWord(ui->follow), false, kSmall)) {
        ImGui::OpenPopup("follow-popup");
    }
    ImVec2 end = ImGui::GetItemRectMax();
    Triangle(ImVec2(end.x + Px(4.f), at.y + Px(7.f)), Px(7.f), kSoft);
    if (ui->follow == FollowMode::Player) {
        ImGui::SameLine(0.f, Px(18.f));
        ImGui::PushFont(g_semiBold, kSmall);
        ImGui::SetNextItemWidth(Px(150.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.f, 0.f, 0.f, 0.f));
        if (ImGui::InputTextWithHint("##player", "SteamID64", ui->player, sizeof(ui->player),
                                     ImGuiInputTextFlags_CharsDecimal)) {
            result->action = UiAction::FollowChanged;
        }
        ImGui::PopStyleColor(3);
        Drawn("input", ui->player);
        ImVec2 min = ImGui::GetItemRectMin();
        ImVec2 max = ImGui::GetItemRectMax();
        bool isActive = ImGui::IsItemActive();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(min.x, max.y), ImVec2(max.x, max.y),
                                            isActive || ImGui::IsItemHovered() ? kSoft : kLine, Px(1.f));
        ImGui::PopFont();
    }
    ImGui::PushFont(g_semiBold, kBody);
    ImGui::SetNextWindowPos(ImVec2(at.x, at.y - Px(6.f)), ImGuiCond_Always, ImVec2(0.f, 1.f));
    if (ImGui::BeginPopup("follow-popup")) {
        for (FollowMode mode : {FollowMode::You, FollowMode::Off, FollowMode::Player}) {
            if (ImGui::Selectable(FollowWord(mode), ui->follow == mode)) {
                ui->follow = mode;
                result->action = UiAction::FollowChanged;
            }
            Drawn("item", FollowWord(mode));
        }
        ImGui::EndPopup();
    }
    ImGui::PopFont();
    return right;
}

static void DrawChecks(const WindowUi& ui, float right) {
    if (!ui.checks.isKnown) {
        return;
    }
    RowMark steam = ui.checks.isSteamRunning ? RowMark::Done : RowMark::Problem;
    const char* steamText = ui.checks.isSteamRunning ? "Steam" : "Steam isn't running";
    const char* gameText = ui.checks.isCs2Running ? "CS2 is open" : "CS2 closed";
    float steamWidth = TextWidth(g_semiBold, kSmall, steamText);
    float gameWidth = TextWidth(g_semiBold, kSmall, gameText);
    float markWidth = Px(18.f);
    float total = markWidth + steamWidth + Px(14.f) + markWidth + gameWidth;
    ImGui::SameLine(right - total);
    ImGui::PushFont(g_semiBold, kSmall);
    float lineHeight = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    ImVec2 at = ImGui::GetCursorScreenPos();
    at.y += ImGui::GetStyle().FramePadding.y;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImGui::PushFont(g_semiBold, kSmall);
    Mark(at, lineHeight, steam);
    draw->AddText(ImVec2(at.x + markWidth, at.y), kSoft, steamText);
    float x = at.x + markWidth + steamWidth + Px(14.f);
    Mark(ImVec2(x, at.y), lineHeight, ui.checks.isCs2Running ? RowMark::Warning : RowMark::Done);
    draw->AddText(ImVec2(x + markWidth, at.y), kSoft, gameText);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(total, lineHeight));
    Drawn("checks", std::string(steamText) + ", " + gameText);
}

static void DrawReady(WindowUi* ui, UiResult* result) {
    float right = LineRight();
    Header("CS-DEMO-UI " + Upper(ui->version), nullptr);
    DrawMenu(result, right);
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));

    // The drop area: dashed lines above and below, all of it clickable.
    ImVec2 at = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    float height = Px(128.f);
    if (ImGui::InvisibleButton("drop", ImVec2(width, height))) {
        result->action = UiAction::OpenDemo;
    }
    Drawn("drop", "Drop a demo here");
    bool isHovered = ImGui::IsItemHovered();
    if (isHovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    DashedRule(at.y, at.x, at.x + width);
    DashedRule(at.y + height, at.x, at.x + width);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const char* title = "Drop a demo here";
    const char* open = "Open demo\xE2\x80\xA6";
    ImGui::PushFont(g_semiBold, kTitle);
    ImVec2 titleSize = ImGui::CalcTextSize(title);
    draw->AddText(ImVec2(at.x + (width - titleSize.x) * 0.5f, at.y + height * 0.5f - titleSize.y), kInk, title);
    ImGui::PopFont();
    ImGui::PushFont(g_semiBold, kBody);
    ImVec2 openSize = ImGui::CalcTextSize(open);
    ImVec2 openAt(at.x + (width - openSize.x) * 0.5f, at.y + height * 0.5f + Px(8.f));
    draw->AddText(openAt, isHovered ? kInk : kSoft, open);
    draw->AddLine(ImVec2(openAt.x, openAt.y + openSize.y + Px(1.f)),
                  ImVec2(openAt.x + openSize.x, openAt.y + openSize.y + Px(1.f)), isHovered ? kInk : kSoft, Px(1.f));
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.f, Px(8.f)));

    if (!ui->recent.empty()) {
        PushText(g_bold, kLabel, kMuted);
        ImGui::TextUnformatted("RECENT");
        PopText();
        ImGui::PushFont(g_semiBold, kBody);
        float rowHeight = ImGui::GetTextLineHeight() + Px(8.f);
        for (size_t i = 0; i < ui->recent.size(); i++) {
            const RecentItem& item = ui->recent[i];
            ImGui::PushID((int)i);
            ImVec2 rowAt = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("recent", ImVec2(width, rowHeight))) {
                result->action = UiAction::PlayRecent;
                result->index = (int)i;
            }
            Drawn("recent", item.name + "  " + item.detail);
            bool isRowHovered = ImGui::IsItemHovered();
            if (isRowHovered) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            ImGui::PushFont(g_semiBold, kSmall);
            float detailWidth = ImGui::CalcTextSize(item.detail.c_str()).x;
            float textTop = rowAt.y + Px(4.f);
            draw->AddText(ImVec2(rowAt.x + width - detailWidth, textTop + Px(2.f)), kMuted, item.detail.c_str());
            ImGui::PopFont();
            float nameRight = rowAt.x + width - detailWidth - Px(16.f);
            draw->PushClipRect(ImVec2(rowAt.x, rowAt.y), ImVec2(nameRight, rowAt.y + rowHeight), true);
            draw->AddText(ImVec2(rowAt.x, textTop), isRowHovered ? kInk : kSoft, item.name.c_str());
            if (isRowHovered) {
                float nameWidth = ImGui::CalcTextSize(item.name.c_str()).x;
                float y = textTop + ImGui::GetTextLineHeight() + Px(1.f);
                draw->AddLine(ImVec2(rowAt.x, y), ImVec2(rowAt.x + nameWidth, y), kInk, Px(1.f));
            }
            draw->PopClipRect();
            if (i + 1 < ui->recent.size()) {
                draw->AddLine(ImVec2(rowAt.x, rowAt.y + rowHeight), ImVec2(rowAt.x + width, rowAt.y + rowHeight),
                              IM_COL32(255, 255, 255, 16), Px(1.f));
            }
            ImGui::PopID();
        }
        ImGui::PopFont();
    }
    if (!ui->note.empty()) {
        ImGui::Dummy(ImVec2(0.f, Px(4.f)));
        Words(g_semiBold, kSmall, kAmber, ui->note);
    }
}

static void DrawQuestion(const SessionView& session, UiResult* result) {
    if (session.question.empty()) {
        return;
    }
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));
    Words(g_semiBold, kBody, kAmber, session.question);
    if (Link("Yes", true)) {
        result->action = UiAction::AnswerYes;
    }
    NextLink("No");
    if (Link("No")) {
        result->action = UiAction::AnswerNo;
    }
}

static void DrawSummary(const SessionView& session) {
    std::vector<std::string> lines = SummaryRows(session);
    if (lines.empty()) {
        return;
    }
    ImGui::Dummy(ImVec2(0.f, Px(10.f)));
    for (size_t i = 0; i < lines.size(); i++) {
        if (i == 0) {
            Words(g_semiBold, kSmall, kMuted, lines[i]);
        } else {
            Words(g_semiBold, kBody, kInk, lines[i]);
        }
    }
}

static void DrawSessionTop(WindowUi* ui, const std::string& label) {
    std::string header = label + (ui->map.empty() ? "" : "  \xC2\xB7  " + Upper(ui->map));
    if (ui->phase == WindowPhase::Done && !ui->duration.empty()) {
        header += "  \xC2\xB7  " + Upper(ui->duration);
    }
    if (Header(header, ui->isDetailsOpen ? "Hide details" : "Details")) {
        ui->isDetailsOpen = !ui->isDetailsOpen;
    }
    ImGui::Dummy(ImVec2(0.f, Px(2.f)));
    PushText(g_semiBold, kTitle, kInk);
    ImGui::PushTextWrapPos(0.f);
    ImGui::TextUnformatted(ui->isCleanup ? "The game folder" : ui->demoName.c_str());
    ImGui::PopTextWrapPos();
    PopText();
    Drawn("title", ui->isCleanup ? "The game folder" : ui->demoName);
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));
}

static void DrawDetails(const SessionView& session) {
    ImGui::PushFont(g_semiBold, kSmall);
    ImGui::PushStyleColor(ImGuiCol_Text, kSoft);
    ImGui::PushTextWrapPos(0.f);
    for (const std::string& line : session.log) {
        ImGui::TextUnformatted(line.empty() ? " " : line.c_str());
        Drawn("log", line);
    }
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - Px(4.f)) {
        ImGui::SetScrollHereY(1.f);
    }
}

static void DrawAbout(WindowUi* ui) {
    if (Header("ABOUT", "Close")) {
        ui->about.clear();
        return;
    }
    ImGui::Dummy(ImVec2(0.f, Px(6.f)));
    Words(g_semiBold, kSmall, kSoft, ui->about);
}

UiResult DrawWindowUi(WindowUi* ui) {
    UiResult result;
    g_drawn = ui->drawn;
    if (g_drawn != nullptr) {
        g_drawn->clear();
    }
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushFont(g_semiBold, kBody);
    ImGui::Begin("cs-demo-ui", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    bool isReady = ui->phase == WindowPhase::Ready;
    float footerHeight = Px(isReady ? 84.f : 44.f);
    ImGui::BeginChild("body", ImVec2(0.f, -footerHeight), ImGuiChildFlags_None);
    const SessionView* session = ui->session;
    if (!ui->about.empty()) {
        DrawAbout(ui);
    } else if (isReady || session == nullptr) {
        DrawReady(ui, &result);
    } else {
        bool isDone = ui->phase == WindowPhase::Done;
        std::string label = isDone               ? "DONE"
                            : ui->isCleanup      ? "CLEANING UP"
                            : session->isClosed  ? "CLEANING UP"
                            : session->isRunning ? "WATCHING"
                                                 : "STARTING";
        DrawSessionTop(ui, label);
        if (ui->isDetailsOpen) {
            ImGui::BeginChild("log", ImVec2(0.f, 0.f), ImGuiChildFlags_None);
            DrawDetails(*session);
            ImGui::EndChild();
        } else if (isDone) {
            for (const WindowRow& row : OutcomeRows(*session, ui->game, ui->isCleanup)) {
                Row(row.mark, row.text);
            }
            DrawSummary(*session);
        } else {
            for (const WindowRow& row : ProgressRows(*session, ui->game)) {
                Row(row.mark, row.text);
            }
            DrawQuestion(*session, &result);
        }
        if (!ui->note.empty() && !ui->isDetailsOpen) {
            ImGui::Dummy(ImVec2(0.f, Px(6.f)));
            Words(g_semiBold, kSmall, kSoft, ui->note);
        }
    }
    ImGui::EndChild();

    // Footer.
    Rule();
    ImGui::Dummy(ImVec2(0.f, Px(4.f)));
    if (isReady || session == nullptr) {
        float right = DrawFollow(ui, &result);
        DrawChecks(*ui, right);
        Words(g_semiBold, kSmall, kMuted,
              "CS2 starts without VAC for this session. Start it from Steam afterwards to play matchmaking.");
    } else if (ui->phase == WindowPhase::Busy) {
        if (ui->isDetailsOpen) {
            if (Link("Copy log")) {
                result.action = UiAction::CopyLog;
            }
        } else if (session->isRunning && !session->isClosed) {
            Words(g_semiBold, kBody, kSoft, "Close " + ui->game + " to finish. This window removes the plugin then.");
        } else if (!session->isClosed && !ui->isCleanup) {
            if (Link("Cancel")) {
                result.action = UiAction::Cancel;
            }
        }
    } else {
        bool hasAny = false;
        auto next = [&](const char* label) {
            if (hasAny) {
                NextLink(label);
            }
            hasAny = true;
        };
        if (!ui->isCleanup && !ui->demoName.empty()) {
            next("Watch again");
            if (Link("Watch again", true)) {
                result.action = UiAction::PlayAgain;
            }
        }
        next("Watch another");
        if (Link("Watch another", ui->isCleanup)) {
            result.action = UiAction::Back;
        }
        if (NeedsCleanup(*session)) {
            next("Retry cleanup");
            if (Link("Retry cleanup")) {
                result.action = UiAction::RetryCleanup;
            }
        }
        if (ui->hasKillSheet) {
            next("Kill sheet");
            if (Link("Kill sheet")) {
                result.action = UiAction::OpenKillSheet;
            }
        }
        if (session->hasRecordings) {
            next("Recordings");
            if (Link("Recordings")) {
                result.action = UiAction::OpenRecordings;
            }
        }
        if (ui->isDetailsOpen) {
            next("Copy log");
            if (Link("Copy log")) {
                result.action = UiAction::CopyLog;
            }
        }
    }

    // Ctrl+O as in other programs, where Open demo is offered.
    if (ui->phase != WindowPhase::Busy && ui->about.empty() && result.action == UiAction::None &&
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup)) {
        result.action = UiAction::OpenDemo;
    }

    ImGui::End();
    ImGui::PopFont();
    g_drawn = nullptr;
    return result;
}
