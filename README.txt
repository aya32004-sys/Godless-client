Godless Client 0.2 - launcher + mod

GET THE EXE
 A) GitHub, no install needed: create a repo, upload the CONTENTS of this folder
    (including .github), open Actions > build > the latest run, download
    "GodlessClient-exe".
 The same run also gives "GodlessMod-jar". The exe has that jar inside and
 installs it by itself for 26.4 / 26.4.1.
 B) Local: (for the mod first run "gradle -p mod build" with JDK 25 and Gradle 9.8+) Visual Studio with "Desktop development with C++", then run build.bat
    from the x64 Native Tools Command Prompt. First build downloads the WebView2 SDK.
    Output: build\Release\GodlessClient.exe  (needs the WebView2 Runtime to run)

USE
 Close the Minecraft Launcher, open Godless, pick a version, INSTALL, then PLAY.
 Game files: %APPDATA%\.godless\instances\<version>
 Profile backup: %APPDATA%\.minecraft\launcher_profiles*.json.godless.bak

VERSIONS
 Every Mojang release from 1.8 up, read live. Fabric where available, else Legacy
 Fabric, else plain vanilla (no mods). Most mods in the list exist only for newer
 versions; missing ones are skipped and named.

MOD (26.4.x, Fabric)
 Right Shift: menu. Toggle modules, drag boxes, Esc saves (config/godless.properties).
 FPS, CPS, keystrokes, coordinates, speed, ping, clock, memory, armor durability.
 CPS is sampled once per frame.

STATUS
 Tested on Linux: src/core.hpp, mod Core.java.
 Type-checked against hand-written stand-ins only: src/main.cpp and the mod's Minecraft
 code. That does NOT prove the real Windows / Minecraft / Fabric names are right.
 NOT verified: Windows build, Gradle build, live downloads, anything in game.
 Not done: Godless mod for versions other than 26.4.x.
