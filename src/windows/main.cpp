#define WIN32_LEAN_AND_MEAN
#include <windows.h>

void InitOffline(BYTE* base, DWORD imgSize, BOOL enabled);
void InitSkipLogos(BYTE* base, DWORD imgSize, BOOL enabled);
void InitRubberbanding(BYTE* base, DWORD imgSize);

int g_rubberbanding = 0;
char g_rbLabel[64] = "RUBBERBANDING";
char g_rbDefault[64] = "Default";
char g_rbOffCpu[64] = "Off (CPU Only)";
char g_rbOffAll[64] = "Off (All Cars)";

static char g_iniPath[MAX_PATH] = {0};

static DWORD StrLen(const char* s) {
    DWORD n = 0;
    while (s[n]) ++n;
    return n;
}

static BOOL StrICmp(const char* a, const char* b) {
    for (DWORD i = 0; ; ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return FALSE;
        if (ca == '\0') return TRUE;
    }
}

static void CopyStr(char* dst, DWORD cap, const char* src) {
    DWORD i = 0;
    for (; i + 1 < cap && src[i] != '\0'; ++i) dst[i] = src[i];
    dst[i] = '\0';
}

static BOOL BuildSiblingPath(HMODULE mod, const char* ext, char* out, DWORD cap) {
    DWORD len = GetModuleFileNameA(mod, out, cap);
    if (len == 0 || len >= cap) return FALSE;

    int dot = -1;
    int slash = -1;
    for (DWORD i = 0; i < len; ++i) {
        if (out[i] == '\\' || out[i] == '/') slash = (int)i;
        else if (out[i] == '.') dot = (int)i;
    }

    DWORD pos = (dot > slash) ? (DWORD)dot : len;
    DWORD extLen = StrLen(ext);
    if (pos + extLen + 1 > cap) return FALSE;

    for (DWORD i = 0; i <= extLen; ++i) {
        out[pos + i] = ext[i];
    }
    return TRUE;
}

#ifdef ENABLE_LOG
static char g_logPath[MAX_PATH];
static BOOL g_logReady = FALSE;

static void InitLog(HMODULE mod) {
    if (!BuildSiblingPath(mod, ".log", g_logPath, MAX_PATH)) return;
    HANDLE f = CreateFileA(g_logPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        CloseHandle(f);
        g_logReady = TRUE;
    }
}

void LogMsg(const char* msg) {
    if (!g_logReady || !msg) return;
    HANDLE f = CreateFileA(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(f, msg, StrLen(msg), &written, NULL);
    WriteFile(f, "\r\n", 2, &written, NULL);
    CloseHandle(f);
}

void LogHex(const char* prefix, DWORD val) {
    char buf[128];
    DWORD p = 0;
    while (prefix && prefix[p] && p < 110) {
        buf[p] = prefix[p];
        ++p;
    }
    buf[p++] = '0';
    buf[p++] = 'x';
    for (int i = 28; i >= 0; i -= 4) {
        BYTE nib = (BYTE)((val >> i) & 0xF);
        buf[p++] = (nib < 10) ? (char)('0' + nib) : (char)('A' + nib - 10);
    }
    buf[p] = '\0';
    LogMsg(buf);
}
#endif

static BOOL IsTargetGameExe() {
    char path[MAX_PATH];
    DWORD len = GetModuleFileNameA(NULL, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return FALSE;

    const char* name = path;
    for (DWORD i = 0; i < len; ++i) {
        if (path[i] == '\\' || path[i] == '/') name = path + i + 1;
    }
    return StrICmp(name, "HotshotRacing.exe");
}

static DWORD GetModuleImageSize(BYTE* base) {
    if (!base) return 0;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    return nt->OptionalHeader.SizeOfImage;
}

BOOL VerifyBytes(BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected, DWORD len) {
    if (!base || !expected || len == 0) return FALSE;
    if (rva > imgSize || len > imgSize - rva) {
#ifdef ENABLE_LOG
        LogHex("Verify out of bounds RVA: ", rva);
#endif
        return FALSE;
    }
    BYTE* dst = base + rva;
    for (DWORD i = 0; i < len; ++i) {
        if (dst[i] != expected[i]) {
#ifdef ENABLE_LOG
            LogHex("Verify mismatch RVA: ", rva);
#endif
            return FALSE;
        }
    }
    return TRUE;
}

BOOL PatchBytes(BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected, const BYTE* patch, DWORD len) {
    if (!base || !patch || len == 0) return FALSE;
    if (rva > imgSize || len > imgSize - rva) {
#ifdef ENABLE_LOG
        LogHex("Patch out of bounds RVA: ", rva);
#endif
        return FALSE;
    }

    BYTE* dst = base + rva;
    if (expected) {
        for (DWORD i = 0; i < len; ++i) {
            if (dst[i] != expected[i]) {
#ifdef ENABLE_LOG
                LogHex("Patch mismatch RVA: ", rva);
#endif
                return FALSE;
            }
        }
    }

    DWORD oldProt = 0;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
#ifdef ENABLE_LOG
        LogHex("VirtualProtect failed RVA: ", rva);
#endif
        return FALSE;
    }

    for (DWORD i = 0; i < len; ++i) {
        dst[i] = patch[i];
    }
    FlushInstructionCache(GetCurrentProcess(), dst, len);
    VirtualProtect(dst, len, oldProt, &oldProt);

#ifdef ENABLE_LOG
    LogHex("Patched RVA: ", rva);
#endif
    return TRUE;
}

static void ReadIniString(const char* key, const char* fallback, char* out, DWORD cap) {
    GetPrivateProfileStringA("Settings", key, fallback, out, cap, g_iniPath);
    if (out[0] == '\0') {
        CopyStr(out, cap, fallback);
    }
}

void SaveRubberbandingConfig(int mode) {
    if (mode < 0 || mode > 2) return;
    g_rubberbanding = mode;
    if (g_iniPath[0] == '\0') return;

    char buf[2] = { (char)('0' + mode), '\0' };
    WritePrivateProfileStringA("Settings", "rubberbanding", buf, g_iniPath);
}

static void EnsureDefaultIni(const char* iniPath) {
    if (GetFileAttributesA(iniPath) != INVALID_FILE_ATTRIBUTES) return;

    static const char kDefaultIni[] =
        "[Settings]\r\n"
        "; 0 = Default online requirement\r\n"
        "; 1 = Allow playing offline without an internet connection\r\n"
        "offline=1\r\n"
        "\r\n"
        "; 0 = Play startup logo movies normally\r\n"
        "; 1 = Skip startup logo movies\r\n"
        "skip_logos=1\r\n"
        "\r\n"
        "; Can also be toggled in-game under Options -> Game Settings\r\n"
        "; 0 = Default game rubberbanding\r\n"
        "; 1 = Off (CPU Only): disables AI rubberbanding while keeping player catchup\r\n"
        "; 2 = Off (All Cars): disables rubberbanding for both CPU and player cars\r\n"
        "rubberbanding=0\r\n"
        "\r\n"
        "; Custom menu title and option text in Options -> Game Settings\r\n"
        "rubberbanding_label=RUBBERBANDING\r\n"
        "rubberbanding_default=Default\r\n"
        "rubberbanding_off_cpu=Off (CPU Only)\r\n"
        "rubberbanding_off_all=Off (All Cars)\r\n";

    HANDLE f = CreateFileA(iniPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(f, kDefaultIni, sizeof(kDefaultIni) - 1, &written, NULL);
        CloseHandle(f);
    }
}

extern "C" BOOL WINAPI DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        if (!IsTargetGameExe()) return FALSE;
        DisableThreadLibraryCalls(hModule);

#ifdef ENABLE_LOG
        InitLog(hModule);
        LogMsg("Apex attached");
#endif

        BOOL enableOffline = TRUE;
        BOOL enableSkipLogos = TRUE;
        if (BuildSiblingPath(hModule, ".ini", g_iniPath, MAX_PATH)) {
            EnsureDefaultIni(g_iniPath);
            enableOffline = GetPrivateProfileIntA("Settings", "offline", 1, g_iniPath) != 0;
            enableSkipLogos = GetPrivateProfileIntA("Settings", "skip_logos", 1, g_iniPath) != 0;
            int rb = (int)GetPrivateProfileIntA("Settings", "rubberbanding", 0, g_iniPath);
            if (rb < 0 || rb > 2) rb = 0;
            g_rubberbanding = rb;
            ReadIniString("rubberbanding_label", "RUBBERBANDING", g_rbLabel, sizeof(g_rbLabel));
            ReadIniString("rubberbanding_default", "Default", g_rbDefault, sizeof(g_rbDefault));
            ReadIniString("rubberbanding_off_cpu", "Off (CPU Only)", g_rbOffCpu, sizeof(g_rbOffCpu));
            ReadIniString("rubberbanding_off_all", "Off (All Cars)", g_rbOffAll, sizeof(g_rbOffAll));
        }

        BYTE* base = (BYTE*)GetModuleHandleA(NULL);
        DWORD imgSize = GetModuleImageSize(base);
        if (!base || imgSize == 0) {
#ifdef ENABLE_LOG
            LogMsg("Invalid module image");
#endif
            return TRUE;
        }

        InitOffline(base, imgSize, enableOffline);
        InitSkipLogos(base, imgSize, enableSkipLogos);
        InitRubberbanding(base, imgSize);
    }
    return TRUE;
}
