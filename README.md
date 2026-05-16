# MeterTalk

MeterTalk is a VST3 loudness and peak metering plug-in with speech feedback support.

CTRLSpeech is a screen-reader abstraction library for Windows. It communicates with screen readers installed on the system and is developed by Burak Bozteke.

MeterTalk is designed for accessible audio metering workflows. It passes audio through unchanged while measuring peak level, short-term LUFS, and integrated LUFS, then announces the selected meter values through CTRLSpeech. This makes level checking usable from a DAW without needing to visually inspect a meter.

This repository is the clean source distribution intended for GitHub. It contains only the C++ source, headers, CMake files, the LUFS reference-check utility source, and the required `CTRLSpeech.lib` library. Build folders, installer packages, generated Visual Studio files, documentation exports, binary releases, and audio test files are intentionally excluded.

## Features

- VST3 audio effect/analyzer plug-in
- Stereo and mono bus support
- Transparent audio passthrough
- Peak level measurement
- Short-term LUFS measurement
- Integrated LUFS measurement with reset and manual readout controls
- Speech output through CTRLSpeech and installed Windows screen readers
- Manual, periodic, or significant-change based announcements
- Automation-friendly parameters for DAW control surfaces and shortcuts

## Parameters

| Parameter | Values / Range | Default | Purpose |
| --- | --- | --- | --- |
| Announcement Mode | Off, Periodic, On Significant Change | Off | Controls when MeterTalk speaks meter values. |
| Announcement Interval | 1 s to 300 s | 10 s | Time between periodic announcements. |
| Readout Content | LUFS only, Peak only, Peak and LUFS | Peak and LUFS | Selects which meter values are spoken. |
| Speak Now | Off / On trigger | Off | Immediately speaks the current selected readout, then resets. |
| Peak Change Threshold | 0.1 dB to 12 dB | 3 dB | Minimum peak-level change needed for significant-change announcements. |
| Peak Silence Below | -100 dB to 0 dB | -60 dB | Ignores peak-change announcements below this level. |
| Integrated Measure | Off / On | Off | Starts or stops integrated LUFS measurement. |
| Speak Integrated LUFS | Off / On trigger | Off | Speaks the current integrated LUFS result, then resets. |
| Reset Integrated LUFS | Off / On trigger | Off | Clears the integrated LUFS measurement and announces the reset. |

## Contents

```text
MeterTalk-Github/
  CMakeLists.txt
  source/      VST3 plug-in source files
  include/     Public CTRLSpeech header used by the plug-in
  lib/         CTRLSpeech static library for Windows builds
  fft/         Header-only filter helpers
  tools/       LUFS reference-check command-line utility source
```

## Requirements

- Windows with Visual Studio 2022 C++ tools
- CMake 3.15 or newer
- Steinberg VST3 SDK
- `lib/CTRLSpeech.lib`, included in this repository

## Build

From a Developer PowerShell or Visual Studio command prompt:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DVST3_SDK_ROOT="C:/path/to/vst3sdk"

cmake --build build --config Release
```

If this folder is placed directly inside the VST3 SDK root, `VST3_SDK_ROOT` can be omitted because the default path is `..`.

By default, CMake links `lib/CTRLSpeech.lib`. To use a different build of CTRLSpeech, pass `-DCTRLSPEECH_LIB="C:/path/to/CTRLSpeech.lib"`.

The built plug-in is written under:

```text
build/VST3_Local/Release/MeterTalk.vst3
```

Depending on the VST3 SDK version and generator, CMake may also place generated artifacts under `build/VST3` or the generator-specific output folder.

## Utility

The CMake project also builds `MeterTalkLufsCheck`, a small command-line LUFS reference checker:

```powershell
cmake --build build --config Release --target MeterTalkLufsCheck
```

## Notes

- Generated build files should stay out of version control.
- Installer files and release packages belong in GitHub Releases, not in the source tree.
