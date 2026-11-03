#include "hud_fonts.h"

#include <cstdio>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#include "hud_fonts_resources.h"
#include "log.h"

static ImFont* boldFont = nullptr;
static ImFont* semiBoldFont = nullptr;

#ifdef _WIN32
// The resource in the module this code is linked into (server.dll, or hud_preview.exe).
static bool FindEmbeddedFont(int id, void** data, int* size) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&HudLoadFonts, &module)) {
        return false;
    }
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL handle = resource != nullptr ? LoadResource(module, resource) : nullptr;
    *data = handle != nullptr ? LockResource(handle) : nullptr;
    *size = resource != nullptr ? (int)SizeofResource(module, resource) : 0;
    return *data != nullptr && *size > 0;
}
#endif

// Glyphs Saira doesn't have (the minus sign, other scripts) come from the game's Noto Sans.
static void MergeGameFallback(const std::string& gameDirectory) {
    std::string path = gameDirectory + "/csgo/panorama/fonts/notosans-bold.ttf";
    // ImGui asserts on a file it can't read, and an assert aborts the game, so check first.
    FILE* file = fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return;
    }
    fclose(file);
    ImFontConfig config;
    config.MergeMode = true;
    ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), 0.f, &config);
}

static ImFont* LoadFace(int id, const char* gameDirectory) {
#ifdef _WIN32
    void* data = nullptr;
    int size = 0;
    if (!FindEmbeddedFont(id, &data, &size)) {
        Log("HUD: embedded font %d not found", id);
        return nullptr;
    }
    // The resource stays mapped for the life of the module: the atlas only borrows it.
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    // Size 0: drawn at whatever size the panel asks for (dynamic font atlas).
    ImFont* font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, size, 0.f, &config);
    if (font != nullptr && gameDirectory != nullptr && gameDirectory[0] != '\0') {
        MergeGameFallback(gameDirectory);
    }
    return font;
#else
    (void)id;
    (void)gameDirectory;
    return nullptr;
#endif
}

void HudLoadFonts(const char* gameDirectory) {
    boldFont = LoadFace(IDR_HUD_FONT_BOLD, gameDirectory);
    semiBoldFont = LoadFace(IDR_HUD_FONT_SEMIBOLD, gameDirectory);
}

ImFont* HudBoldFont() { return boldFont != nullptr ? boldFont : ImGui::GetFont(); }
ImFont* HudSemiBoldFont() { return semiBoldFont != nullptr ? semiBoldFont : HudBoldFont(); }
