======================
Hotshot Racing (Steam)
======================

Adds offline play, startup logo skipping, and in-game rubberbanding
control to Hotshot Racing.

Features:
- Offline Mode: allows playing without an active internet connection.
- Skip Startup Logos: skips the startup logo movies on launch.
- Rubberbanding Control: adds a Rubberbanding setting under Options -> Game Settings.

Install:
1. Download the 64-bit (x64) Ultimate-ASI-Loader_x64.zip from:
   https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases
2. Extract dinput8.dll into your Hotshot Racing folder (next to
   "HotshotRacing.exe").
3. Copy Apex.asi and Apex.ini into the same folder.

Note for Linux / Steam Deck:
If the mod doesn't load under Proton, set Steam Launch Options to:
  WINEDLLOVERRIDES="dinput8=n,b" %command%

Supported Version:
  HotshotRacing.exe (Steam, 64-bit x64, 20,651,008 bytes)
  SHA-256: 0d2e6b69bf0986f988490a7a4eb649f4e1e40ac9dc1cbf71d12e721e761e13a2

Configuration:
Edit Apex.ini to toggle any feature or customize menu text. If Apex.ini
is deleted, a default one is created automatically when the game starts.
