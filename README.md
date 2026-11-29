# HivemindPSP

A PSP homebrew video-player foundation for the **PSP-1000 / PSP-1004** family. This project reuses the native PSP video path from the working LBPPSP2008 PSP-1000 build, while keeping Hivemind's own media and icon separate.

## Startup

1. The application displays a plain black screen briefly.
2. It automatically starts `INTRO.PMF`.
3. When playback ends, the HivemindPSP menu appears.

There is **no loading-screen image**, no `LOADING.RGBA`, no XMB `PIC0.PNG` overlay and no `PIC1.PNG` background. The repository's `ICON0.png` is used as the XMB game icon.

## Video playback technique

The PSP does not play an ordinary MP4 directly through `sceMpeg`. The build converts the source movie to a PSP-compatible intermediate MP4, then creates one Sony PSMF/PMF movie containing both streams:

- AVC/H.264 video on stream `0xE0`, at 480×272.
- ATRAC3+ audio on stream `0xBD`, 44.1 kHz stereo, retail 128 kbit/s frame size.
- 2048-byte MPEG packs, PSMF stream descriptors, timestamps, GOP access-unit indexes and ATRAC3+ frame wrappers.

The PSP application uses the native `sceMpeg` mode-0 path, AVC and ATRAC3+ stream registration, `sceMpegMallocAvcEsBuf`, `sceMpegGetAvcAu` / `sceMpegAvcDecode`, and `sceMpegGetAtracAu` / `sceMpegAtracDecode`. Video is presented through eDRAM, and audio is fed through four aligned buffers. These are the same core techniques as the PSPRelay-style LBPPSP2008 PSP-1000 build that was tested successfully.

## Source assets

- `intro.mp4`: source video and soundtrack. Replace this file with the Hivemind video you want to play, keeping the filename.
- `ICON0.png`: 144×80 XMB game icon.

The workflow checks the input tracks, transcodes a clean H.264/AAC MP4, encodes the soundtrack to ATRAC3+, multiplexes the PMF, extracts both tracks for byte-level checks and fully decodes the recovered streams before compiling the PSP app.

## Build with GitHub Actions

Push to `main` or run **Build HivemindPSP for PSP-1000** manually from the Actions tab. The workflow:

1. Validates `intro.mp4` and `ICON0.png`.
2. Creates `build/HIVEMIND_VIDEO_CLEAN.mp4`.
3. Builds the patched ATRACDEnc encoder with 744-byte ATRAC3+ frames.
4. Creates and validates `build/INTRO.PMF`.
5. Compiles `psp/EBOOT.PBP` with PSPSDK.
6. Packages a Memory Stick ZIP.

Download `HivemindPSP_MemoryStick.zip` from the successful workflow artifact and extract its contents to the Memory Stick root.

The installed folder is:

```
ms0:/PSP/GAME/HivemindPSP/
    EBOOT.PBP
    INTRO.PMF
```

If playback fails, retrieve `PLAYBACK.LOG` from the game folder or `ms0:/PLAYBACK.LOG`.

## Local build dependencies

- FFmpeg and ffprobe
- CMake and a C++ build toolchain
- Docker with the `pspdev/pspdev:latest` image

The ATRACDEnc 744-byte-frame patch is included in `scripts/atracdenc-744.patch`; its upstream project remains under LGPL-2.1-or-later. The encoder license is included in the CI artifact.

## Scope

This repository contains the PSP boot shell, video/audio playback implementation and reproducible media/build scripts. It does not contain the original LittleBigPlanet gameplay engine or any other complete commercial game engine.
