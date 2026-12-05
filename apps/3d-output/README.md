# Build and use 3D Output

The experimental APK selects HDMI frame packing, Void3D, half-TAB, or half-SBS through the rooted Cube's MVC helper. It has no third-party runtime libraries or network permission. It does not need root access: it uses the helper's app interface on `/dev/mvc3dhw` (see `docs/MVC3D-INTERFACE.md`, Output format), which players can use the same way. It needs a Fire TV AV module with MVC 3D switched on and a helper that supports output selection from apps.

Use JDK 17 or newer, Android SDK platform 28, and Android build-tools 35.0.0:

```sh
python3 build.py --tools /path/to/build-tools/35.0.0 --android-jar /path/to/platforms/android-28/android.jar
adb install -r .build/3d-output-0.4-experimental.apk
```

The build aligns, signs, and verifies the APK. It creates a local signing key under `local/` on the first build. Retain that key for updates. Build output and keys are ignored by Git.

Open **3D Output**, choose a format, and select **Apply selection**. The app reads the value back from the helper before reporting a change. The module's root service saves it to `/data/adb/modules/firetv_passthrough/mvc3d-output-mode` for the next boot (`video/mvc3d-output-status.txt` reports `SAVED` or `SAVE_FAILED`). **Check helper** reads the current selection without changing it.

The kernel rejects selection changes during an MVC session. Stop playback before changing the selection. Selection from the app and restart persistence require the matching PS7718 helper, `video/mvc3d-service.sh`, and `scripts/mvc3d-compositor.sh` from the same module release; an older helper reports that it does not support output selection.

TAB places two 1920×540 eye images in a normal 1920×1080 frame. SBS places two 960×1080 eye images beside each other in the same frame size. These modes do not send HDMI frame-packing signalling or the Void3D marker. Select the corresponding 3D mode on the display.

Each eye in TAB and SBS has half the resolution of the source, so the picture is softer than with frame packing or Void3D. TAB loses vertical detail and SBS loses horizontal detail. Use them for a display that does not accept HDMI frame packing.

Tested on PS7718 hardware: all four modes, with 1080p sources (1080p24 output for TAB/SBS) and 720p sources (1080p60 output for TAB/SBS), including the player's stereo UI in both eyes. Version 0.4 was tested on PS7718.5826N with helper 2026.12.04.7: reading and applying a selection without root or a Magisk prompt, the playback-active refusal, and the saved selection after a reboot.

Output selection does not add MVC decoding to a player. The player must feed the MVC helper. Wholphin FEL 1.1.2-fel.4 has been used for hardware playback tests on PS7718.5826N. Felzy's MVC integration remains unfinished.
