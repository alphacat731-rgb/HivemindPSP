# HivemindVita

A PS Vita homebrew port of the Hivemind intro player.

## Playback

- Uses the Vita-native SceAvPlayer MP4 playback stack.
- Packages intro.mp4 unchanged. The PSP PMF conversion, ATRAC3+ encoder and reduced-resolution PSP settings are not used by this target.
- Uses the Vita hardware video surface and GPU presentation path.
- Audio is pulled from SceAvPlayer and sent to a native BGM AudioOut port.
- The intro begins automatically after a two-second black screen. When playback ends, the menu appears. Press Cross to replay or Circle to exit.

## Build and install

The GitHub Actions workflow builds HivemindVita.vpk with VitaSDK. It downloads the pinned reAvPlayer.suprx compatibility module, verifies its Git blob SHA-1, and packages the module's MIT license with the VPK.

Install HivemindVita.vpk using VitaShell. Copying an MP4 separately is not required because intro.mp4 is packaged inside the VPK.

The first version uses the original source MP4 without transcoding. The Vita hardware decoder must still be tested with the actual file on physical hardware; source resolution and frame rate are not altered by the build.
