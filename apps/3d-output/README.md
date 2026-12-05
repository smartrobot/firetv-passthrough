# Build and use 3D Output

The experimental APK selects HDMI frame packing, Void3D, half-TAB, or half-SBS through the rooted Cube's MVC helper. It has no third-party runtime libraries or network permission. It requires Magisk root access and a helper with `/sys/module/mvc3d/parameters/output_mode`.

Use JDK 17 or newer, Android SDK platform 28, and Android build-tools 35.0.0:

```sh
python3 build.py --tools /path/to/build-tools/35.0.0 --android-jar /path/to/platforms/android-28/android.jar
adb install -r .build/3d-output-0.3-experimental.apk
```

The build aligns, signs, and verifies the APK. It creates a local signing key under `local/` on the first build. Retain that key for updates. Build output and keys are ignored by Git.

Open **3D Output**, allow Magisk access, choose a format, and select **Apply selection**. The app verifies the kernel value before reporting a change. It then saves the preference to `/data/adb/modules/firetv_passthrough/mvc3d-output-mode`. **Check helper** reads the current selection without changing it. A root denial is reported separately from a failure to save an already-applied selection.

The kernel rejects selection changes during an MVC session. Stop playback before changing the selection. Restart persistence requires the matching PS7718 helper and updated `video/mvc3d-service.sh`; saving the file alone does not upgrade the boot-installed helper.

TAB places two 1920×540 eye images in a normal 1920×1080 frame. SBS places two 960×1080 eye images beside each other in the same frame size. These modes do not send HDMI frame-packing signalling or the Void3D marker. Select the corresponding 3D mode on the display.

Output selection does not add MVC decoding to a player. The player must feed the MVC helper. Wholphin FEL 1.1.2-fel.4 has been used for hardware playback tests on PS7718.5826N. Felzy's MVC integration remains unfinished.
