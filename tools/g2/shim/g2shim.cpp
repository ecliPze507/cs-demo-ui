// G2 ground truth: a stand-in server.dll for the test copy's dedicated server. It forwards everything to the game's
// own server.dll and makes the game's hidden developer convars usable, above all weapon_accuracy_logging, which
// prints the game's own inaccuracy, spread and speed for every shot. Never for the main install or online play.

#include <windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "tier0/icvar.h"

typedef void* (*CreateInterfaceFn)(const char* name, int* returnCode);

ICvar* g_pCVar = nullptr;  // the SDK's convar code uses this name
static CreateInterfaceFn serverCreateInterface = nullptr;
static std::atomic<int> unlocked{0};

static const uint64 kHiding = FCVAR_DEVELOPMENTONLY | FCVAR_HIDDEN | FCVAR_DEFENSIVE;

static std::string ModuleDirectory() {
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)&ModuleDirectory, &self);
    char path[MAX_PATH];
    GetModuleFileNameA(self, path, MAX_PATH);
    std::string dir(path);
    return dir.substr(0, dir.find_last_of('\\'));
}

static void Note(const char* format, ...) {
    std::string path = ModuleDirectory() + "\\g2shim.log";
    if (FILE* f = fopen(path.c_str(), "a")) {
        va_list args;
        va_start(args, format);
        vfprintf(f, format, args);
        va_end(args);
        fputc('\n', f);
        fclose(f);
    }
}

static bool IsAccuracyName(const char* name) {
    return name && (strstr(name, "accuracy") || strstr(name, "recoil") || strstr(name, "spread"));
}

// ICvar::RegisterConVar, slot 38 of the vtable (counted in the SDK's icvar.h: 11 IAppSystem methods, then ICvar's).
// Every convar the game's DLLs create passes through it, with the flags it asks for. The hook takes the hiding flags
// off the request, so the convar is registered like any other.
typedef void (*RegisterConVarFn)(ICvar* self, const ConVarCreation_t& setup, uint64 additionalFlags, ConVarRef* ref,
                                 ConVarData** data);
static const int kRegisterConVarSlot = 38;
static RegisterConVarFn originalRegisterConVar = nullptr;

static void HookedRegisterConVar(ICvar* self, const ConVarCreation_t& setup, uint64 additionalFlags, ConVarRef* ref,
                                 ConVarData** data) {
    uint64 asked = setup.m_nFlags;
    bool hidden = ((asked | additionalFlags) & kHiding) != 0;
    if (hidden) {
        // The creation info is the caller's own (static or on its stack); restore it afterwards.
        DWORD old = 0;
        uint64* flags = const_cast<uint64*>(&setup.m_nFlags);
        bool writable = VirtualProtect(flags, sizeof(*flags), PAGE_READWRITE, &old) != 0;
        if (writable) *flags = asked & ~kHiding;
        originalRegisterConVar(self, setup, additionalFlags & ~kHiding, ref, data);
        if (writable) {
            *flags = asked;
            VirtualProtect(flags, sizeof(*flags), old, &old);
        }
        unlocked++;
    } else {
        originalRegisterConVar(self, setup, additionalFlags, ref, data);
    }
    if (IsAccuracyName(setup.m_pszName)) {
        Note("register %s flags %llx extra %llx -> ref %d", setup.m_pszName, (unsigned long long)asked,
             (unsigned long long)additionalFlags, ref && ref->IsValidRef() ? 1 : 0);
    }
}

static bool FindCvar() {
    if (g_pCVar != nullptr) return true;
    HMODULE tier0 = GetModuleHandleA("tier0.dll");
    auto create = tier0 ? (CreateInterfaceFn)GetProcAddress(tier0, "CreateInterface") : nullptr;
    if (create) g_pCVar = (ICvar*)create(CVAR_INTERFACE_VERSION, nullptr);
    return g_pCVar != nullptr;
}

static void HookRegisterConVar() {
    void** vtable = *(void***)g_pCVar;
    DWORD old = 0;
    if (!VirtualProtect(&vtable[kRegisterConVarSlot], sizeof(void*), PAGE_READWRITE, &old)) {
        Note("could not hook RegisterConVar, error %lu", GetLastError());
        return;
    }
    originalRegisterConVar = (RegisterConVarFn)vtable[kRegisterConVarSlot];
    vtable[kRegisterConVarSlot] = (void*)&HookedRegisterConVar;
    VirtualProtect(&vtable[kRegisterConVarSlot], sizeof(void*), old, &old);
    Note("hooked RegisterConVar");
}

// Clears the hiding flags of convars registered before the hook (tier0's and the engine's own).
static int Unlock() {
    int changed = 0;
    for (ConVarRef it = g_pCVar->FindFirstConVar(); it.IsValidRef(); it = g_pCVar->FindNextConVar(it)) {
        ConVarRefAbstract ref(it);
        if (ref.IsConVarDataValid() && ref.IsFlagSet(kHiding)) {
            ref.RemoveFlags(kHiding);
            changed++;
        }
    }
    return changed;
}

// The accuracy-related convars and whether a plain lookup finds each, into the log once the game has started.
static DWORD WINAPI Report(LPVOID) {
    Sleep(10000);
    int total = 0;
    for (ConVarRef it = g_pCVar->FindFirstConVar(); it.IsValidRef(); it = g_pCVar->FindNextConVar(it)) {
        total++;
        ConVarRefAbstract ref(it);
        if (ref.IsConVarDataValid() && IsAccuracyName(ref.GetName())) {
            Note("convar %s flags %llx", ref.GetName(), (unsigned long long)ref.GetFlags());
        }
    }
    Note("convars %d, registered with hiding flags taken off %d", total, unlocked.load());
    Note("find weapon_accuracy_logging %d", g_pCVar->FindConVar("weapon_accuracy_logging").IsValidRef() ? 1 : 0);
    return 0;
}

extern "C" __declspec(dllexport) void* CreateInterface(const char* name, int* returnCode) {
    if (serverCreateInterface == nullptr) {
        if (!FindCvar()) {
            Note("no ICvar");
            return nullptr;
        }
        Note("unlocked before the hook %d", Unlock());
        HookRegisterConVar();  // before the game's server.dll loads and registers its convars
        // csgo\g2shim\bin -> csgo\bin\win64\server.dll
        std::string dir = ModuleDirectory();
        for (int i = 0; i < 2; i++) dir = dir.substr(0, dir.find_last_of('\\'));
        std::string path = dir + "\\bin\\win64\\server.dll";
        HMODULE server = LoadLibraryA(path.c_str());
        if (server == nullptr) {
            Note("could not load the game's server.dll, error %lu", GetLastError());
            return nullptr;
        }
        serverCreateInterface = (CreateInterfaceFn)GetProcAddress(server, "CreateInterface");
        CreateThread(nullptr, 0, Report, nullptr, 0, nullptr);
    }
    return serverCreateInterface(name, returnCode);
}
