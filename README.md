<h1 align="center">Great-One</h1>

<p align="center">
  <b>Bloodborne on Android</b>, with the Brazilian dub, a sturdier online sign-in and work on speed and heat.<br>
  Played and tested on the Galaxy S25 Ultra.
</p>

<p align="center"><b>English</b> · <a href="README.pt-BR.md">Português (Brasil)</a></p>

<p align="center">
  <a href="https://github.com/Thiago86/Great-One/releases/latest"><img src="https://img.shields.io/github/v/release/Thiago86/Great-One?label=download&color=8b1e1e" alt="Download the latest version"></a>
  <img src="https://img.shields.io/badge/tested-Galaxy%20S25%20Ultra-d6a64a" alt="Tested on the Galaxy S25 Ultra">
  <img src="https://img.shields.io/badge/Android-9%2B-3ddc84?logo=android&logoColor=white" alt="Android 9 or newer">
  <img src="https://img.shields.io/badge/GPU-Adreno%206xx%20%7C%207xx%20%7C%208xx-lightgrey" alt="Adreno 6xx, 7xx and 8xx">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue" alt="GPL-3.0-or-later"></a>
</p>

Bloodborne (PS4, **v1.09**) runs here as native ARM64 code: it is a port, not an emulator. It is experimental. You need your own copy of the game; none of its files are in this repository.

This is our version, changed since December 2026 from another project ([credits](#credits-and-license)).

## What we changed

### Languages

- **Portuguese (Brazil) now plays the Brazilian dub**, not only the texts. Your copy of the game must have the voice files (`sound/*_ptb.fsb`). Sounds without a Brazilian file stay as they were.

### Online play

- **The Hunter's Dream:** the Discord sign-in no longer fails when the phone cuts the app's network while you are in the browser. The app keeps trying until the code expires, and it saves the account even if you closed the window.
- **User name and password** are saved as you type, so they are still there when you come back from the browser.

### Speed and heat

- **Sharpening without copies.** With GSR 2, the whole frame was written to memory four times until it was sharpened and ready. Now it is written once. In 24 frames compared on a computer, with sharpness at 0.60, no color changed by more than 1 level in 255.
- **No empty passes.** The game asks for about 12 draws a frame that go nowhere, and each one cost the GPU a pass that drew nothing. They are gone, and a frame's commands go out in a few blocks instead of 20.
- **Lighter frame generation.** The motion search uses the size the game draws the scene in, not a larger one: the default flow scale went from 0.75 to 0.60.
- **A 60 Hz screen without frame generation.** It used to stay at 120 Hz for nothing.
- **The screen enlarges the picture, not the GPU.** At 720p a finished frame is 1560×720 on the S25 Ultra. The GPU used to enlarge each one to 3120×1440, frame generation included. Those steps now handle a quarter of the pixels.
- **Textures stay loaded.** With little free memory the game kept throwing textures away and loading them again: 7,899 times in one five-minute session. Now only what has been out of use for a while goes.
- **24 FPS limit**, for playing without a cooler: a fifth fewer frames to compute than at 30. With frame generation at 2× the screen gets 48 per second.
- **GPU hang markers are off.** The GPU wrote 1,450 to 2,580 notes per frame, only to investigate hangs.
- **Less memory held.** On phones with up to 12 GB, up to 320 MB of idle upload memory goes back to the system.
- **Turnip Gen8 V37 on Adreno 8xx.** V41 lost the GPU several times on the S25 Ultra; V37 did not in the same place.
- **A notice when the phone is too hot.** Android can hold the GPU at 160 of its 1200 MHz, most of all on the charger, and then no version runs well. The game now says so on the screen, with the temperature and what to do.
- **Power log.** Every 30 seconds the game's log gets the battery power, the temperature, the free memory and the CPU use. Since version 15 it also says what else the phone is spending energy on: other apps, network, screen brightness, USB accessories, screen recording.
- **A ceiling for the CPU's clock: the S25 Ultra refuses it.** For the same 29 FPS it drew 7.1 W with the CPU above 2 GHz and 6.0 W between 1.6 and 2 GHz, so holding the clock down would pay off. But Samsung's system refused every way we tried in versions 13 and 14.

The FPS limit is yours: nothing lowers it by itself.

## Tested on the Galaxy S25 Ultra

Snapdragon 8 Elite (Adreno 830), 12 GB of RAM, Android 17.

| | Result |
|---|---|
| Brazilian dub | Works |
| The Hunter's Dream sign-in | Works |
| Seamless Hunt sign-in | Not confirmed |
| Turnip V37 driver | No GPU loss since the change |
| Speed, with a 30 FPS limit and 2× frame generation | Version 12: 28 to 30 FPS for the first 5 minutes and above 27 up to 7; with the phone hot it fell below 20 |
| The same on the charger, starting at 38 °C | Version 13: 30 FPS for about 3 minutes, then 21 to 27 (43 to 53 on the screen) |
| Off the charger, starting at 37.5 °C | Version 14: about 57 on the screen for 3 and a half minutes, then 26 to 42. The phone drew 7 to 10 W, some 3 W more than the game accounts for. In version 15 they were gone; we do not know what they were |
| Off the charger, starting hot, at 41.7 °C | Version 15: 53 to 59 on the screen for 8 minutes, with small drops all the time. The phone drew 4 to 6 W and stayed below 43 °C |
| Hot phone, without frame generation | Version 13: 25 FPS. Frame generation does not make the game faster: it only hides the drop |
| Heat without a cooler | 5 to 8 W up to version 12, 4 to 6 W in version 15. The phone still lowers the GPU's clock after a few minutes; we are still working on it |
| Returning to a lamp | The game closed once; cause not found |
| Textures with little memory | Fixed in version 12: none reloaded for lack of memory in 8 minutes |
| Version 16 | Worse than 15: slow, with ghosts in the picture. Its new pace made up to three generated frames in a row for a GPU that was already late, and an option with a confusing name made the GPU enlarge the picture again. Both are gone in version 17 |
| Version 17 | Did not open: its APK carried a program that needed a function the APK did not have. Fixed in 18, and the build now checks for it |
| Version 18 | Worse than 15: 52 to 55 on the screen, and glitches in the picture. It carried the memory work of our Dark Souls 3 build in Bonfire and drawing steps in one piece. Neither helped: the GPU needs about 35 ms for a frame here, and 30 FPS leave it 33 |
| Version 19 | Version 15's engine again, and like it: 55 to 58 on the screen, with drops. The GPU was 95% busy at 443 MHz |
| Version 20 | 30 real frames, none generated. Played only on the charger, with the battery at 43 °C: Android held the GPU at 160 to 389 of its 1200 MHz, and it gave 16 to 29 FPS. At 443 MHz the game's own frame takes the GPU 28.5 to 30 ms, so there it should hold 30; not played yet |
| Version 21 | The steadiest so far: 58 to 60 on the screen for 10 minutes, with 2× frame generation and GSR 2 at Performance, off the charger and starting at 32 °C. The battery reached 42 °C. The GPU's work for a frame came out as in version 19, so the credit goes mostly to the cool phone, whose GPU ran at 443 to 837 MHz |
| Version 21, without frame generation | **30 FPS held:** 29.8 to 30.0 for 8 minutes, off the charger and starting hot, at 42 °C. The one dip, to 29.2, was while an area loaded. The GPU was busy 61 to 68% of the time. The battery still warmed up, to 44 °C, close to where Android cuts the GPU's clock |

### The settings we use

A new installation starts with them:

- **Graphics settings:** 720p, GSR 2 Balanced, 30 FPS limit, VSync off, Model detail Game default, Texture quality Auto, effects off.
- **Bloodframe:** off, for a steady 30. With it on (LSFG 3.1 at 2×, flow scale 0.60, performance mode and FP16, your own `Lossless.dll`) the screen gets up to 60, and it holds them only while the phone is cool: once the heat lowers the GPU's clock, the frame and the generated one together take more than the 33 ms there are.

### Playing without a cooler

- **Keep the game out of Samsung's Gaming Hub.** On this phone the game ran slower and much hotter with it.
- **Play off the charger, and start with a cool phone.** Charging heats the battery on top of the game. The same evening, with the same settings: 58 to 60 on the screen off the charger starting at 32 °C, 28 to 46 on the charger at 43 °C.
- **Close floating videos.** They take memory and power while you play.
- **Try the 24 FPS limit** with frame generation at 2× when the counter keeps jumping between 50 and 60: the screen gets an even 48, and the GPU, which cannot hold 30 once the phone lowers its clock, has room to spare.

## How to get the game running

1. **Download the app** from [Releases](https://github.com/Thiago86/Great-One/releases/latest) or [build it](#build). The original project's APK does not have our changes.
2. **Put the game on the phone.** In Menu → **Game folder**, choose the folder with the extracted 1.09 game (`eboot.bin`, `sce_module/`, `sce_sys/` and the rest), or use **Install from PKG** (the base game and the 1.09 update). Use the original `eboot.bin`: those already changed for 60 FPS crash. Tested with **CUSA03173**.
3. **Build the native code**, once. The app says **Native code needed**; tap **Build on this phone** ([details](#native-code)).
4. **Choose the language** in Menu → **Game settings** → **Language**.

Swipe in from the left edge or press Back for the menu.

## Native code

The game's code is translated to ARM64 once, on your phone, from your own files. The result belongs to the game's copyright holders: it cannot be downloaded anywhere, nothing is uploaded, and **you must never share it**.

| | |
|---|---|
| Time | 7 min 43 s on the S25 Ultra |
| Heat | The CPU works at full speed the whole time: take the case off and do not keep the phone on your lap |
| Charger | Keep it connected |
| Memory | About 4 GB free is best; with less than 1.5 GB it does not start |
| Storage | About 1 GB while it works, 130 MB in the end |

If it stops halfway, the app offers **Continue the build** next time. It asks for a new build when an update changes this part or when you change the game's files. Your saves stay.

## What the app has

- **Upscaling:** Snapdragon GSR 2 (default) or FSR 3.1.
- **Frame generation:** Bloodframe, 2× to 4×.
- **Any screen shape**, 4:3 to 32:9, with output from 360p to your screen's own resolution.
- **Real game speed** even when the FPS drops to 20, no slow motion.
- **Controls:** on-screen, physical controllers, button remapping and vibration.
- **Online play:** co-op, PvP, notes and bloodstains through The Hunter's Dream or Seamless Hunt. Cheats and pause are off online.
- **Hunter's Atlas:** a live map on a second screen or as a mini map, with routes.
- **Mods** (.zip, .7z, .pkg), **cheats**, pause and save backups.

## Settings

- **Render resolution** sets the scene's size relative to the output: Quality 67%, Balanced 59%, Performance 50%, Ultra Performance 33%. Smaller is lighter and blurrier.
- **Model detail:** the game's default is the most faithful. "Lowest" draws distant models more simply and gives the GPU less to do; up to version 22 it bends the scenery, which the 2.5.2 code fixes.
- **Above 1080p** the game uses much more memory: avoid it with 12 GB of RAM or less.

### Frame generation

- **Lossless Scaling (LSFG 3.1)**, the default, uses your own `Lossless.dll`.
- **MAKO-FG** (experimental) needs no file.

If you use it: 2×, performance mode and FP16 on. **8-bit images** halves what frame generation copies; it is new and starts off.

### GPU drivers

On **Automatic** the app picks the driver it carries:

| GPU | Driver |
|---|---|
| Adreno 8xx | Turnip Gen8 V37 by StevenMXZ |
| Adreno 6xx / 7xx | Turnip Gen8 V41 Patched by StevenMXZ |
| Mali | For testing only; the game does not run yet |

The phone's own driver does not run the game yet (black screen). Other drivers can be downloaded or installed from the menu.

## Problems

Menu → **Report a problem** saves a zip with the logs, without saves or game files. Problems with this version are ours: please do not send them to the original project.

## Build

You also need the [original project's](#credits-and-license) 2.5.2 APK, which gives the parts of the app that did not change:

```bash
git clone --recursive https://github.com/Thiago86/Great-One.git
cd Great-One
bash tools/android/build_bionic_deps.sh      # once: NDK and native libraries
bash tools/android/build_bionic.sh           # the game process and tools
bash tools/android/build_nosso_apk.sh Bloodborne-2.5.2.apk 23 out/Great-One.apk
```

It installs beside the original app, with its own settings and saves.

## Problems and ideas

Open an [issue](https://github.com/Thiago86/Great-One/issues), in Portuguese or English. For a problem, attach the zip that Menu → **Report a problem** saves. Use version 22 or later for it: older ones leave your IP address and online account name in the logs.

## Versions

| Version | Date | What changed |
|---|---|---|
| **22** | Dec 29, 2026 | The logs no longer hold your IP address or your online account name; the heat notice only comes when the GPU is held below 30% of its clock. The game runs as in version 21 |
| **21** | Dec 28, 2026 | The GPU driver draws straight into memory instead of in tiles; the picture is the same. A message on the screen when the phone is so hot that Android cut the GPU's clock |
| **20** | Dec 28, 2026 | 30 real frames without frame generation, the way our Dark Souls 3 build stays steady; frame generation is one tap away in Menu → Bloodframe |
| **19** | Dec 28, 2026 | Back to version 15's engine; the options that made version 16 slow are gone from the menu, and the test options are in Portuguese on a phone in Portuguese |
| **18** | Dec 28, 2026 | Version 17, and it opens |
| **17** | Dec 28, 2026 | The pace of the frames is version 15's again, and heat no longer changes the FPS limit; memory work in small steps and the game's code kept in memory, both from our Bonfire build; test options in Portuguese; the log says what each long frame was doing |
| **16** | Dec 28, 2026 | More generated frames when one of the game's is late; drawing steps in one piece from the start. It made the game slow on the S25 Ultra: use 19 |
| **15** | Dec 25, 2026 | 60 on the screen when the phone gets hot (20 × 3), drawing steps in one piece, the log shows what else uses energy |
| **14** | Dec 25, 2026 | Sharpening without copies, no empty passes, a steady 24 FPS when hot, lighter frame generation |
| **13** | Dec 25, 2026 | A try at a ceiling for the CPU's clock (the S25 Ultra refused); the log shows where the GPU's time goes |
| **12** | Dec 25, 2026 | Textures stay loaded when memory is tight; 24 FPS limit; menu without the donation button; more data in the power log |
| **11** | Dec 25, 2026 | The screen enlarges the picture; hang markers off; less memory held; power log |
| **9 and 10** | Dec 22, 2026 | Turnip Gen8 V37 inside the app for Adreno 8xx |
| **1 to 8** | Dec 22, 2026 | Brazilian dub, The Hunter's Dream sign-in, starting settings |

The versions up to 22 are based on 2.5.1 (branches `versao-12` to `versao-22`). The code in the main branch is already on 2.5.2 and has not been tested on the phone yet; once installed, the app asks you to build the native code once.

## Credits and license

Based on bbport by deadinside28 — https://github.com/deadinside28/bloodborne_pc

Android port this version started from: [Bloodborne-Android](https://github.com/ducvd89/Bloodborne-Android) by ducvd89.

We also use [shadPS4](https://github.com/shadps4-emu/shadPS4), [ARM_bloodborne_pc](https://github.com/MaSieS4Fun/ARM_bloodborne_pc), [FEX-Emu](https://github.com/FEX-Emu/FEX), [fexdroid](https://github.com/cobrabm12/fexdroid), [Mesa](https://gitlab.freedesktop.org/mesa/mesa), [mesa-unified](https://github.com/whitebelyash/mesa-unified), [StevenMXZ's Turnip drivers](https://github.com/StevenMXZ/Adreno-Tools-Drivers), [panvk-kbase-android](https://github.com/JICA98/panvk-kbase-android), [Snapdragon GSR](https://github.com/SnapdragonStudios/snapdragon-gsr) (Qualcomm), [FSR-Vulkan](https://github.com/FireBurn/FSR-Vulkan), [Bloodframe](https://github.com/ducvd89/bloodframe), [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) by PancakeTAS and [GameNative's fork](https://github.com/Ragnarok93/lsfg-vk-android), MAKO FG by Eugenio Segala ([CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/), non-commercial use only), [GoldHEN cheats](https://github.com/GoldHEN/GoldHEN_Cheat_Repository), [Hunter's Atlas](https://github.com/MikeTat1988/HuntersAtlas) by MikeTat1988, [BBSC](https://github.com/CLSAMG22/BBSC) and [droogie/bbhost](https://github.com/droogie/bbhost). The online servers belong to [Seamless Hunt](https://seamlesshunt.com) and [The Hunter's Dream](https://thehuntersdream.com), who are not affiliated with this app.

Licensed under [GPL-3.0-or-later](LICENSE), with bbport's [additional terms](ADDITIONAL_TERMS.md) (see [NOTICE](NOTICE)); third-party notices in [THIRD_PARTY_LICENSES.txt](tools/android/frontend/THIRD_PARTY_LICENSES.txt). Not affiliated with Sony Interactive Entertainment, FromSoftware, Samsung, Qualcomm, Valve or the developers of Lossless Scaling.
