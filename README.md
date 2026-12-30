# Hotshot Racing (Steam) - Apex.asi

Adds offline play, startup logo skipping, and an in-game rubberbanding setting to Hotshot Racing.

## Features

- **Offline Mode** - Allows playing without an active internet connection.
- **Skip Startup Logos** - Skips the startup logo movies and goes straight to the title screen.
- **Rubberbanding Control** - Adds a **Rubberbanding** setting under **Options -> Game Settings**.

## Install

1. Download the 64-bit (x64) `Ultimate-ASI-Loader_x64.zip` from [Ultimate ASI Loader Releases](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases).
2. Extract `dinput8.dll` into your `Hotshot Racing` folder (next to `HotshotRacing.exe`).
3. Download `Hotshot Racing.zip` from [Releases](../../releases) and copy `Apex.asi` and `Apex.ini` into the same folder.

**Note for Linux / Steam Deck:** If the mod doesn't load under Proton, set Steam Launch Options to:
```
WINEDLLOVERRIDES="dinput8=n,b" %command%
```

## Supported Version

- `HotshotRacing.exe` (Steam, 64-bit x64, 20,651,008 bytes)
- SHA-256: `0d2e6b69bf0986f988490a7a4eb649f4e1e40ac9dc1cbf71d12e721e761e13a2`

## Configuration (`Apex.ini`)

If `Apex.ini` is missing, a default one is created automatically when the game starts.

```ini
[Settings]
; 0 = Default online requirement
; 1 = Allow playing offline without an internet connection
offline=1

; 0 = Play startup logo movies normally
; 1 = Skip startup logo movies
skip_logos=1

; Can also be toggled in-game under Options -> Game Settings
; 0 = Default game rubberbanding
; 1 = Off (CPU Only): disables AI rubberbanding while keeping player catchup
; 2 = Off (All Cars): disables rubberbanding for both CPU and player cars
rubberbanding=0

; Custom menu title and option text in Options -> Game Settings
rubberbanding_label=RUBBERBANDING
rubberbanding_default=Default
rubberbanding_off_cpu=Off (CPU Only)
rubberbanding_off_all=Off (All Cars)
```

## Building from Source

Builds `release/Apex.asi` with no extra runtime dependencies (`KERNEL32.dll` only).

### Linux (MinGW-w64)

Install 64-bit `mingw-w64` (`mingw-w64-gcc` on Arch, `g++-mingw-w64-x86-64` on Debian/Ubuntu, `mingw64-gcc-c++` on Fedora) and `make`, then run:

```bash
make win
```

### Windows (MSYS2 MINGW64)

Install [MSYS2](https://www.msys2.org/), open the **MSYS2 MINGW64** terminal, install the compiler (`pacman -S mingw-w64-x86_64-gcc make`), and run:

```bash
make WIN_CXX=g++ win
```

Or compile directly with 64-bit MinGW-w64 `g++` without `make`:

```cmd
g++ -Os -fno-builtin -fno-exceptions -fno-rtti -fno-ident -s -nostdlib -nodefaultlibs -shared -e DllMain -Wl,--no-insert-timestamp src/windows/main.cpp src/windows/offline.cpp src/windows/skip_logos.cpp src/windows/rubberbanding.cpp -lkernel32 -o release/Apex.asi
```
