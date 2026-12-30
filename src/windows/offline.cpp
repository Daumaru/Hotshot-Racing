#define WIN32_LEAN_AND_MEAN
#include <windows.h>

BOOL PatchBytes(BYTE* base, DWORD imgSize, DWORD rva, const BYTE* expected, const BYTE* patch, DWORD len);
#ifdef ENABLE_LOG
void LogMsg(const char* msg);
#endif

void InitOffline(BYTE* base, DWORD imgSize, BOOL enabled) {
    if (!enabled) {
#ifdef ENABLE_LOG
        LogMsg("offline disabled");
#endif
        return;
    }

    static const BYTE expected[5] = { 0x75, 0x4B, 0x48, 0x8D, 0x0D };
    static const BYTE patch[5]    = { 0xEB, 0x4B, 0x48, 0x8D, 0x0D };
    PatchBytes(base, imgSize, 0x03971E, expected, patch, 5);
}
