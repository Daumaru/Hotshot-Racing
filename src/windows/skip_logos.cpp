#define WIN32_LEAN_AND_MEAN
#include <windows.h>

BOOL PatchBytes(BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected, const BYTE* patch, DWORD len);
#ifdef ENABLE_LOG
void LogMsg(const char* msg);
#endif

void InitSkipLogos(BYTE* base, DWORD imgSize, BOOL enabled) {
    if (!enabled) {
#ifdef ENABLE_LOG
        LogMsg("skip_logos disabled");
#endif
        return;
    }

    static const BYTE expected[5] = { 0xE8, 0x2D, 0x00, 0xEE, 0xFF };
    static const BYTE patch[5]    = { 0xE9, 0x00, 0x01, 0x00, 0x00 };
    PatchBytes(base, imgSize, 0x1A1F4E, expected, patch, 5);
}
