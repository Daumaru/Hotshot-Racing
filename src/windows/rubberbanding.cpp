#define WIN32_LEAN_AND_MEAN
#include <windows.h>

extern int g_rubberbanding;
extern char g_rbLabel[64];
extern char g_rbDefault[64];
extern char g_rbOffCpu[64];
extern char g_rbOffAll[64];

BOOL VerifyBytes(BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected, DWORD len);
BOOL PatchBytes(BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected, const BYTE* patch, DWORD len);
void SaveRubberbandingConfig(int mode);
#ifdef ENABLE_LOG
void LogMsg(const char* msg);
void LogHex(const char* prefix, DWORD val);
#endif

struct HookEntry {
    BYTE* target;
    BYTE* cave;
    DWORD stolenLen;
};

struct XmlBuf {
    char* data;
    SIZE_T len;
    SIZE_T cap;
};

typedef void* (__fastcall* GetVehiclePhysics_t)(void* racer);
typedef void  (__fastcall* CatchupServiceUpdate_t)(void* self);
typedef void* (__fastcall* LoadXamlStream_t)(void* mgr, void** outStreamPtr, const char* path);
typedef void* (__fastcall* FindName_t)(void* root, const char* name);
typedef void  (__fastcall* GameSettingsOnInit_t)(void* self);
typedef int   (__fastcall* OptionSelectorGetIndex_t)(void* self);

static GetVehiclePhysics_t fnGetVehiclePhysics = NULL;
static CatchupServiceUpdate_t origCatchupService = NULL;
static LoadXamlStream_t origLoadXamlStream = NULL;
static FindName_t fnFindName = NULL;
static GameSettingsOnInit_t origGameSettingsOnInit = NULL;
static OptionSelectorGetIndex_t origOptionSelectorGetIndex = NULL;

static HookEntry g_hookCatchup = { NULL, NULL, 0 };
static HookEntry g_hookLoadXaml = { NULL, NULL, 0 };
static HookEntry g_hookSettingsInit = { NULL, NULL, 0 };
static HookEntry g_hookSelectorGetIndex = { NULL, NULL, 0 };

static void* volatile g_rubberbandingSelector = NULL;
static char* g_modifiedXmlBuf = NULL;
static DWORD g_modifiedXmlSize = 0;
static BYTE* g_midHookStub = NULL;

static void CopyMem(void* dst, const void* src, SIZE_T n) {
    BYTE* d = (BYTE*)dst;
    const BYTE* s = (const BYTE*)src;
    for (SIZE_T i = 0; i < n; ++i) d[i] = s[i];
}

static SIZE_T StrLen(const char* s) {
    SIZE_T n = 0;
    while (s && s[n]) ++n;
    return n;
}

static BOOL IsAiRacer(void* racer) {
    if (!racer) return FALSE;
    DWORD type = *(DWORD*)((BYTE*)racer + 0x490);
    return type == 7 || type == 9;
}

static BOOL InstallHook(HookEntry* hook, BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected, void* detour, DWORD stealLen) {
    if (!hook || !base || !detour || stealLen < 12) return FALSE;
    if (!VerifyBytes(base, imgSize, rva, expected, stealLen)) return FALSE;

    BYTE* target = base + rva;
    BYTE* cave = (BYTE*)VirtualAlloc(NULL, 128, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!cave) return FALSE;

    CopyMem(cave, target, stealLen);
    BYTE* p = cave + stealLen;
    p[0] = 0x48; p[1] = 0xB8;
    *(UINT64*)(p + 2) = (UINT64)(target + stealLen);
    p[10] = 0xFF; p[11] = 0xE0;
    FlushInstructionCache(GetCurrentProcess(), cave, stealLen + 12);

    BYTE patch[32];
    patch[0] = 0x48; patch[1] = 0xB8;
    *(UINT64*)(patch + 2) = (UINT64)detour;
    patch[10] = 0xFF; patch[11] = 0xE0;
    for (DWORD i = 12; i < stealLen; ++i) patch[i] = 0x90;

    if (!PatchBytes(base, imgSize, rva, expected, patch, stealLen)) {
        VirtualFree(cave, 0, MEM_RELEASE);
        return FALSE;
    }

    hook->target = target;
    hook->cave = cave;
    hook->stolenLen = stealLen;
    return TRUE;
}

extern "C" float __fastcall ProcessRaceManagerCarSpeed(void* racer, float currentSpeedMult, float neutralPace) {
    if (g_rubberbanding >= 1 && IsAiRacer(racer)) {
        if (neutralPace > 0.1f && neutralPace < 2.0f) return neutralPace;
    }
    return currentSpeedMult;
}

static BOOL InstallMidFunctionHook(BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected) {
    if (!base || !VerifyBytes(base, imgSize, rva, expected, 16)) return FALSE;
    BYTE* target = base + rva;

    g_midHookStub = (BYTE*)VirtualAlloc(NULL, 256, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_midHookStub) return FALSE;

    BYTE* c = g_midHookStub;
    static const BYTE prologue[] = {
        0x55, 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
        0x48, 0x89, 0xE5, 0x48, 0x83, 0xE4, 0xF0, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00,
        0x0F, 0x29, 0x44, 0x24, 0x30, 0x0F, 0x29, 0x4C, 0x24, 0x40,
        0x0F, 0x29, 0x54, 0x24, 0x50, 0x0F, 0x29, 0x5C, 0x24, 0x60,
        0x0F, 0x29, 0x64, 0x24, 0x70, 0x0F, 0x29, 0xAC, 0x24, 0x80, 0x00, 0x00, 0x00,
        0x4C, 0x89, 0xE9, 0x0F, 0x28, 0xCA, 0x41, 0x0F, 0x28, 0xD3, 0x48, 0xB8
    };
    CopyMem(c, prologue, sizeof(prologue));
    c += sizeof(prologue);

    UINT64 fnAddr = (UINT64)&ProcessRaceManagerCarSpeed;
    CopyMem(c, &fnAddr, 8);
    c += 8;

    static const BYTE epilogue[] = {
        0xFF, 0xD0, 0x0F, 0x28, 0xF0, 0xF3, 0x0F, 0x11, 0x44, 0x24, 0x50,
        0x0F, 0x28, 0x44, 0x24, 0x30, 0x0F, 0x28, 0x4C, 0x24, 0x40,
        0x0F, 0x28, 0x54, 0x24, 0x50, 0x0F, 0x28, 0x5C, 0x24, 0x60,
        0x0F, 0x28, 0x64, 0x24, 0x70, 0x0F, 0x28, 0xAC, 0x24, 0x80, 0x00, 0x00, 0x00,
        0x48, 0x89, 0xEC, 0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58, 0x5D
    };
    CopyMem(c, epilogue, sizeof(epilogue));
    c += sizeof(epilogue);

    CopyMem(c, target, 16);
    c += 16;

    UINT64 retAddr = (UINT64)(target + 16);
    DWORD lo = (DWORD)(retAddr & 0xFFFFFFFFULL);
    DWORD hi = (DWORD)(retAddr >> 32);
    *c++ = 0x68;
    CopyMem(c, &lo, 4); c += 4;
    static const BYTE movHi[] = { 0xC7, 0x44, 0x24, 0x04 };
    CopyMem(c, movHi, sizeof(movHi)); c += sizeof(movHi);
    CopyMem(c, &hi, 4); c += 4;
    *c++ = 0xC3;

    FlushInstructionCache(GetCurrentProcess(), g_midHookStub, (SIZE_T)(c - g_midHookStub));

    BYTE jmpStub[16];
    jmpStub[0] = 0x48; jmpStub[1] = 0xB8;
    *(UINT64*)(jmpStub + 2) = (UINT64)g_midHookStub;
    jmpStub[10] = 0xFF; jmpStub[11] = 0xE0;
    for (int i = 12; i < 16; ++i) jmpStub[i] = 0x90;

    if (!PatchBytes(base, imgSize, rva, expected, jmpStub, 16)) {
        VirtualFree(g_midHookStub, 0, MEM_RELEASE);
        g_midHookStub = NULL;
        return FALSE;
    }
    return TRUE;
}

static void __fastcall DetourCatchupService(void* self) {
    if (!self) return;
    void* racer = *(void**)((BYTE*)self + 0x28);
    if (g_rubberbanding == 2 || (g_rubberbanding == 1 && IsAiRacer(racer))) {
        *(float*)((BYTE*)self + 0x30) = 0.0f;
        *(float*)((BYTE*)self + 0x34) = 1.0f;
        if (racer && fnGetVehiclePhysics) {
            void* phys = fnGetVehiclePhysics(racer);
            if (phys) {
                *(float*)((BYTE*)phys + 0x30c) = 1.0f;
                *(float*)((BYTE*)phys + 0x320) = 1.0f;
            }
        }
        return;
    }
    origCatchupService(self);
}

static BOOL XmlInit(XmlBuf* buf, SIZE_T initialCap) {
    buf->data = (char*)HeapAlloc(GetProcessHeap(), 0, initialCap);
    if (!buf->data) return FALSE;
    buf->data[0] = '\0';
    buf->cap = initialCap;
    buf->len = 0;
    return TRUE;
}

static void XmlAppend(XmlBuf* buf, const char* str, SIZE_T n) {
    if (!buf->data || !str || n == 0) return;
    if (buf->len + n + 1 > buf->cap) {
        SIZE_T newCap = (buf->cap + n + 1) * 2;
        char* nb = (char*)HeapReAlloc(GetProcessHeap(), 0, buf->data, newCap);
        if (!nb) return;
        buf->data = nb;
        buf->cap = newCap;
    }
    CopyMem(buf->data + buf->len, str, n);
    buf->len += n;
    buf->data[buf->len] = '\0';
}

static void XmlAppendStr(XmlBuf* buf, const char* str) {
    if (str) XmlAppend(buf, str, StrLen(str));
}

static void XmlAppendEscaped(XmlBuf* buf, const char* raw) {
    if (!raw) return;
    for (const char* p = raw; *p; ++p) {
        switch (*p) {
            case '&':  XmlAppendStr(buf, "&amp;"); break;
            case '<':  XmlAppendStr(buf, "&lt;"); break;
            case '>':  XmlAppendStr(buf, "&gt;"); break;
            case '"':  XmlAppendStr(buf, "&quot;"); break;
            case '\'': XmlAppendStr(buf, "&apos;"); break;
            default:   XmlAppend(buf, p, 1); break;
        }
    }
}

static SIZE_T FindSubstr(const char* hay, SIZE_T hayLen, const char* needle, SIZE_T startPos) {
    SIZE_T nLen = StrLen(needle);
    if (nLen == 0 || startPos + nLen > hayLen) return (SIZE_T)-1;
    for (SIZE_T i = startPos; i + nLen <= hayLen; ++i) {
        SIZE_T j = 0;
        while (j < nLen && hay[i + j] == needle[j]) ++j;
        if (j == nLen) return i;
    }
    return (SIZE_T)-1;
}

static SIZE_T RFindSubstr(const char* hay, const char* needle, SIZE_T maxStart) {
    SIZE_T nLen = StrLen(needle);
    if (nLen == 0) return (SIZE_T)-1;
    for (SIZE_T i = maxStart + 1; i > 0; --i) {
        SIZE_T pos = i - 1;
        SIZE_T j = 0;
        while (j < nLen && hay[pos + j] == needle[j]) ++j;
        if (j == nLen) return pos;
    }
    return (SIZE_T)-1;
}

static void AppendClonedVibrationStoryboard(XmlBuf* out, const char* src, SIZE_T sbStart, SIZE_T sbEnd) {
    const char* targetVib = "Storyboard.TargetName=\"Vibration\"";
    SIZE_T vibLen = StrLen(targetVib);
    SIZE_T firstHit = FindSubstr(src, sbEnd, targetVib, sbStart);
    if (firstHit == (SIZE_T)-1) return;

    SIZE_T blockStart = RFindSubstr(src, "<DoubleAnimationUsingKeyFrames", firstHit);
    if (blockStart == (SIZE_T)-1 || blockStart < sbStart) return;

    SIZE_T lastHit = RFindSubstr(src, targetVib, sbEnd);
    if (lastHit == (SIZE_T)-1 || lastHit < blockStart) return;

    const char* closeTag = "</DoubleAnimationUsingKeyFrames>";
    SIZE_T blockEnd = FindSubstr(src, sbEnd, closeTag, lastHit);
    if (blockEnd == (SIZE_T)-1) return;
    blockEnd += StrLen(closeTag);

    XmlAppendStr(out, "\r\n\t\t\t\t");
    SIZE_T cur = blockStart;
    while (cur < blockEnd) {
        SIZE_T hit = FindSubstr(src, blockEnd, targetVib, cur);
        if (hit == (SIZE_T)-1) {
            XmlAppend(out, src + cur, blockEnd - cur);
            break;
        }
        XmlAppend(out, src + cur, hit - cur);
        XmlAppendStr(out, "Storyboard.TargetName=\"Rubberbanding\"");
        cur = hit + vibLen;
    }
}

static BOOL BuildInjectedGameSettingsXml(const char* origData, DWORD origSize) {
    if (FindSubstr(origData, origSize, "x:Name=\"Rubberbanding\"", 0) != (SIZE_T)-1) return FALSE;

    XmlBuf out;
    if (!XmlInit(&out, origSize + 4096)) return FALSE;

    const char* sbKeys[2] = { "x:Key=\"FadeIn\"", "x:Key=\"FadeOut\"" };
    SIZE_T cur = 0;

    for (int k = 0; k < 2; ++k) {
        SIZE_T keyPos = FindSubstr(origData, origSize, sbKeys[k], cur);
        if (keyPos == (SIZE_T)-1) continue;
        SIZE_T sbStart = RFindSubstr(origData, "<Storyboard", keyPos);
        SIZE_T sbEnd = FindSubstr(origData, origSize, "</Storyboard>", keyPos);
        if (sbStart == (SIZE_T)-1 || sbEnd == (SIZE_T)-1) continue;

        SIZE_T lastHit = RFindSubstr(origData, "Storyboard.TargetName=\"Vibration\"", sbEnd);
        const char* closeAnim = "</DoubleAnimationUsingKeyFrames>";
        SIZE_T insertPos = (lastHit != (SIZE_T)-1) ? FindSubstr(origData, sbEnd, closeAnim, lastHit) : (SIZE_T)-1;
        if (insertPos != (SIZE_T)-1) {
            insertPos += StrLen(closeAnim);
            XmlAppend(&out, origData + cur, insertPos - cur);
            AppendClonedVibrationStoryboard(&out, origData, sbStart, sbEnd);
            cur = insertPos;
        }
    }

    SIZE_T gammaName = FindSubstr(origData, origSize, "x:Name=\"Gamma\"", cur);
    SIZE_T gammaPos = (gammaName != (SIZE_T)-1) ? RFindSubstr(origData, "<HeaderedContentControl", gammaName) : (SIZE_T)-1;

    if (gammaPos != (SIZE_T)-1 && gammaPos >= cur) {
        XmlAppend(&out, origData + cur, gammaPos - cur);
        char idxChar = (g_rubberbanding >= 0 && g_rubberbanding <= 2)
            ? (char)('0' + g_rubberbanding) : '0';

        XmlAppendStr(&out,
            "<HeaderedContentControl\r\n"
            "\t\t\t\t\tx:Name=\"Rubberbanding\"\r\n"
            "\t\t\t\t\tMargin=\"0,0,0,2\"\r\n"
            "\t\t\t\t\tHorizontalAlignment=\"Left\"\r\n"
            "\t\t\t\t\tFontFamily=\"{DynamicResource SummitFont}\"\r\n"
            "\t\t\t\t\tHeader=\"");
        XmlAppendEscaped(&out, g_rbLabel);
        XmlAppendStr(&out,
            "\"\r\n"
            "\t\t\t\t\tRenderTransformOrigin=\"0.5,0.5\"\r\n"
            "\t\t\t\t\tStyle=\"{StaticResource SettingContentStyle}\"\r\n"
            "\t\t\t\t\tWidth=\"600\">\r\n"
            "\t\t\t\t\t<HeaderedContentControl.RenderTransform>\r\n"
            "\t\t\t\t\t\t<TransformGroup>\r\n"
            "\t\t\t\t\t\t\t<ScaleTransform /><SkewTransform /><RotateTransform /><TranslateTransform />\r\n"
            "\t\t\t\t\t\t</TransformGroup>\r\n"
            "\t\t\t\t\t</HeaderedContentControl.RenderTransform>\r\n"
            "\t\t\t\t\t<local:OptionSelector\r\n"
            "\t\t\t\t\t\tx:Name=\"RubberbandingContent\"\r\n"
            "\t\t\t\t\t\tMargin=\"7,0\"\r\n"
            "\t\t\t\t\t\tSelectedIndex=\"");
        XmlAppend(&out, &idxChar, 1);
        XmlAppendStr(&out,
            "\"\r\n"
            "\t\t\t\t\t\tStyle=\"{StaticResource OptionSelectorStyle}\"\r\n"
            "\t\t\t\t\t\tHeight=\"64\">\r\n"
            "\t\t\t\t\t\t<local:OptionSelector.Options>\r\n"
            "\t\t\t\t\t\t\t<TextBlock Text=\"");
        XmlAppendEscaped(&out, g_rbDefault);
        XmlAppendStr(&out, "\" Tag=\"Default\" />\r\n\t\t\t\t\t\t\t<TextBlock Text=\"");
        XmlAppendEscaped(&out, g_rbOffCpu);
        XmlAppendStr(&out, "\" Tag=\"OffCpu\" />\r\n\t\t\t\t\t\t\t<TextBlock Text=\"");
        XmlAppendEscaped(&out, g_rbOffAll);
        XmlAppendStr(&out,
            "\" Tag=\"OffAll\" />\r\n"
            "\t\t\t\t\t\t</local:OptionSelector.Options>\r\n"
            "\t\t\t\t\t</local:OptionSelector>\r\n"
            "\t\t\t\t</HeaderedContentControl>\r\n\t\t\t\t");
        cur = gammaPos;
    }

    if (cur < origSize) XmlAppend(&out, origData + cur, origSize - cur);

    if (g_modifiedXmlBuf) HeapFree(GetProcessHeap(), 0, g_modifiedXmlBuf);
    g_modifiedXmlBuf = out.data;
    g_modifiedXmlSize = (DWORD)out.len;
    return TRUE;
}

static void* __fastcall DetourLoadXamlStream(void* mgr, void** outStreamPtr, const char* path) {
    void* ret = origLoadXamlStream(mgr, outStreamPtr, path);
    if (path && FindSubstr(path, StrLen(path), "GameSettings.xaml", 0) != (SIZE_T)-1 &&
        outStreamPtr && *outStreamPtr) {
        void* stream = *outStreamPtr;
        const char* origData = *(const char**)((BYTE*)stream + 0x10);
        DWORD origSize = *(DWORD*)((BYTE*)stream + 0x18);
        if (origData && origSize > 0 && origSize < 1024 * 1024 &&
            BuildInjectedGameSettingsXml(origData, origSize)) {
            *(const char**)((BYTE*)stream + 0x10) = g_modifiedXmlBuf;
            *(DWORD*)((BYTE*)stream + 0x18) = g_modifiedXmlSize;
            *(DWORD*)((BYTE*)stream + 0x1C) = 0;
        }
    }
    return ret;
}

static void __fastcall DetourGameSettingsOnInit(void* self) {
    origGameSettingsOnInit(self);
    if (self && fnFindName) g_rubberbandingSelector = fnFindName(self, "RubberbandingContent");
}

static int __fastcall DetourOptionSelectorGetIndex(void* self) {
    int idx = origOptionSelectorGetIndex(self);
    if (self && self == g_rubberbandingSelector && idx >= 0 && idx <= 2 && idx != g_rubberbanding) {
        SaveRubberbandingConfig(idx);
    }
    return idx;
}

void InitRubberbanding(BYTE* base, DWORD imgSize) {
    static const BYTE expGetPhys[16] = { 0x48, 0x8B, 0x81, 0x88, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x80, 0x78, 0x17, 0x00, 0x00, 0xC3, 0xCC };
    static const BYTE expFindName[16] = { 0x48, 0x83, 0xEC, 0x38, 0x4C, 0x8B, 0xC2, 0x48, 0x8D, 0x54, 0x24, 0x20, 0xE8, 0x0F, 0x00, 0x00 };
    static const BYTE expMidHook[16] = { 0x49, 0x8B, 0x85, 0x88, 0x04, 0x00, 0x00, 0xF3, 0x41, 0x0F, 0x11, 0xB5, 0xA4, 0x00, 0x00, 0x00 };
    static const BYTE expCatchup[13] = { 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0x49, 0x28 };
    static const BYTE expLoadXaml[15] = { 0x40, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0xC7, 0x44, 0x24, 0x28, 0xFE, 0xFF, 0xFF, 0xFF };
    static const BYTE expSettingsInit[15] = { 0x40, 0x57, 0x48, 0x83, 0xEC, 0x70, 0x48, 0xC7, 0x44, 0x24, 0x20, 0xFE, 0xFF, 0xFF, 0xFF };
    static const BYTE expGetIndex[16] = { 0x40, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF9, 0x48, 0x8B, 0x89, 0x28, 0x04, 0x00, 0x00 };

    if (VerifyBytes(base, imgSize, 0x21BF80, expGetPhys, 16)) {
        fnGetVehiclePhysics = (GetVehiclePhysics_t)(base + 0x21BF80);
    }

    InstallMidFunctionHook(base, imgSize, 0x0E8251, expMidHook);

    if (InstallHook(&g_hookCatchup, base, imgSize, 0x197810, expCatchup, (void*)&DetourCatchupService, 13)) {
        origCatchupService = (CatchupServiceUpdate_t)g_hookCatchup.cave;
    }

    if (VerifyBytes(base, imgSize, 0x50EDE0, expFindName, 16)) {
        fnFindName = (FindName_t)(base + 0x50EDE0);
        if (InstallHook(&g_hookLoadXaml, base, imgSize, 0x5DFBB0, expLoadXaml, (void*)&DetourLoadXamlStream, 15)) {
            origLoadXamlStream = (LoadXamlStream_t)g_hookLoadXaml.cave;
        }
        if (InstallHook(&g_hookSettingsInit, base, imgSize, 0x466060, expSettingsInit, (void*)&DetourGameSettingsOnInit, 15)) {
            origGameSettingsOnInit = (GameSettingsOnInit_t)g_hookSettingsInit.cave;
        }
        if (InstallHook(&g_hookSelectorGetIndex, base, imgSize, 0x474C10, expGetIndex, (void*)&DetourOptionSelectorGetIndex, 16)) {
            origOptionSelectorGetIndex = (OptionSelectorGetIndex_t)g_hookSelectorGetIndex.cave;
        }
    }

#ifdef ENABLE_LOG
    LogMsg("Rubberbanding init done");
#endif
}
