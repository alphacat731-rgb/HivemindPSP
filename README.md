# HivemindPSP

A PSP homebrew video-player foundation with a dedicated **PSP-2000 Slim low-load test profile**. The build reuses the native PSP H.264 + ATRAC3+ PSMF playback path that was confirmed to boot and play on a PSP-1004, then adds a sample-clocked A/V sync fix for the Slim test.

## Startup

1. The application displays a plain black screen briefly.
2. It automatically starts `INTRO.PMF`.
3. When playback ends, the HivemindPSP menu appears.

There is **no loading-screen image**, no `LOADING.RGBA`, no XMB `PIC0.PNG` overlay and no `PIC1.PNG` background. The repository's `ICON0.png` is used as the XMB game icon.

## PSP Slim profile

At startup, this build requests a 333 MHz CPU / 166 MHz bus clock through PSPSDK's power API and records the requested and reported clock values in `PLAYBACK.LOG`. The PSP-2000 Slim has 64 MB of main RAM, compared with 32 MB in the PSP-1000. Both generations support the same 333 MHz maximum CPU clock; the Slim profile uses that clock request and additional memory headroom rather than assuming a faster CPU.

This setting is intended for the PSP-2000 test. It is not a claim that the Slim's CPU has a higher maximum frequency than the PSP-1000.

## Audio/video synchronization

The first player used the PTS of the latest *decoded* ATRAC3+ buffer as its audio clock. That timestamp can lead the sound actually coming out of the speakers by several queued buffers. It also decoded a video frame before checking its PTS, which meant an early frame could be consumed and dropped instead of being held until presentation time.

The Slim sync profile changes that:

- Audio output runs on its own thread through blocking `sceAudioOutputBlocking`, so the video loop never waits for a sound buffer and the audio thread does not busy-poll the hardware every millisecond.
- Each queued PCM buffer carries its own start and end PTS. While the audio driver is playing a buffer, the main thread interpolates the audible sample clock from that buffer's monotonic start time; when the blocking output call returns, the clock advances to the buffer's end PTS.
- AVC access units are retained until their presentation timestamp is due.
- The video decoder processes at most three access units per main-loop pass. The low-load profile uses 368×208 H.264 Constrained Baseline video at 20 FPS with a 550 kbit/s peak bitrate, then scales the decoded image to fill the PSP 480×272 display. A frame is only skipped when it is more than 100 ms late, rather than after a single 50 ms interval.
- The PSMF audio timestamp lead and measured ATRAC3+ encoder delay are accounted for when comparing video PTS to the audible audio clock.
- Logs record skipped late frames, along with video PTS and the estimated played-audio PTS.

The actual A/V smoothness still needs a physical PSP-2000 test. The PC-side build and media checks cannot prove hardware playback timing; this lower-load profile is intended to reduce decoder work, not a guarantee of flawless playback.

## Video playback technique

The PSP does not play an ordinary MP4 directly through `sceMpeg`. The build converts the source movie to a PSP-compatible intermediate MP4, then creates one Sony PSMF/PMF movie containing both streams:

- AVC/H.264 Constrained Baseline video on stream `0xE0`, at 368×208 and 20 FPS, scaled to the 480×272 PSP display.
- ATRAC3+ audio on stream `0xBD`, 44.1 kHz stereo, retail 128 kbit/s frame size.
- 2048-byte MPEG packs, PSMF stream descriptors, timestamps, GOP access-unit indexes and ATRAC3+ frame wrappers.

The PSP application uses the native `sceMpeg` mode-0 path, AVC and ATRAC3+ stream registration, `sceMpegMallocAvcEsBuf`, `sceMpegGetAvcAu` / `sceMpegAvcDecode`, and `sceMpegGetAtracAu` / `sceMpegAtracDecode`. Video is presented through eDRAM.

## Source assets

- `intro.mp4`: source video and soundtrack. Replace this file with the Hivemind video you want to play, keeping the filename.
- `ICON0.png`: 144×80 XMB game icon.

The workflow checks the input tracks, transcodes a low-load H.264/AAC MP4, encodes the soundtrack to ATRAC3+, multiplexes the PMF, extracts both tracks for byte-level checks and fully decodes the recovered streams before compiling the PSP app.

## Build with GitHub Actions

Push to `main` or run **Build HivemindPSP Slim A/V Sync** manually from the Actions tab. The workflow:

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

If playback fails or remains out of sync, retrieve `PLAYBACK.LOG` from the game folder or `ms0:/PLAYBACK.LOG`. The log includes the clock request, video PTS and estimated played-audio PTS.

## Local build dependencies

- FFmpeg and ffprobe
- CMake and a C++ build toolchain
- Docker with the `pspdev/pspdev:latest` image

The ATRACDEnc 744-byte-frame patch is included in `scripts/atracdenc-744.patch`; its upstream project remains under LGPL-2.1-or-later. The encoder license is included in the CI artifact.

## Scope

This repository contains the PSP boot shell, video/audio playback implementation and reproducible media/build scripts. It does not contain the original LittleBigPlanet gameplay engine or any other complete commercial game engine.
