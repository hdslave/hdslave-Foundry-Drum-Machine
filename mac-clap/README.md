# hdslave Foundry — macOS (and Windows) Desktop CLAP Plug-in

**Desktop 0.7.3** · Mac [CLAP](https://github.com/hdslave/hdslave-Foundry-Drum-Machine/releases/download/desktop-v0.7.3/Foundry-0.7.3-macOS-universal-CLAP.zip) · Windows [CLAP](https://github.com/hdslave/hdslave-Foundry-Drum-Machine/releases/download/desktop-v0.7.3/Foundry-0.7.3-Windows-x64-CLAP.zip)

Separate desktop CLAP build of **hdslave Foundry** for **FL Studio** (2024+) and any other CLAP host on macOS (Apple Silicon / Intel) and Windows (x64).

![Foundry drum pads and voice controls during a drum pattern](assets/desktop-preview.webp)

- **Multi-Screen MPC Dashboard:** displays all of hdslave Foundry's native MPC screens simultaneously on one resizable Retina/HiDPI panel (with the hardware `K1`–`K3` footer panels removed) and direct mouse, trackpad, and touch control over every parameter, plot, sequencer, and pad.
- **Shared audio engine.** Starting with 0.7.1, CMake compiles the same [source](../src) as the MPC and SP-16 plug-ins. Build from the complete checkout. This directory owns the desktop shell, panel artwork and MIDI Learn mappings. The desktop pad range stays at notes 36–51 when Keys Voice is off.
- **Bounces.** The plug-in reports how long its Delay and Reverb can ring after the last hit (`clap.tail`, as the MPC build does), so a host that ends a bounce by that length keeps the repeats. No DAW was tried.
- **Host checks.** Both build scripts run offscreen panel, automation, controller, preset and state tests plus the [audio checks](../README.md#audio-checks). A failed test stops the script.

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](../LICENSE.txt).

## Build & Install (macOS)

Requires Xcode Command Line Tools and CMake 3.20+ (Ninja optional):

```bash
cd mac-clap
./build-macos.sh
./install-macos.sh
```

`install-macos.sh` builds, ad-hoc signs, tests, and installs `Foundry.clap` to `/Library/Audio/Plug-Ins/CLAP/` (pass `--user` to install to `~/Library/Audio/Plug-Ins/CLAP/`). Quit and reopen FL Studio after reinstalling so macOS reloads the updated bundle.

## Build (Windows x64)

The PowerShell build uses Visual Studio with the ClangCL toolset for the shared vector DSP code. Install the C++ Clang tools component and CMake before building.

```powershell
cd mac-clap
.\build-windows.ps1
```

Copy `build\windows\clap\Release\Foundry.clap` to `C:\Program Files\Common Files\CLAP\`.
