# Build and use 3D Output

The experimental APK selects HDMI frame packing or Void3D through the rooted Cube's MVC helper. It has no third-party runtime libraries or network permission. It requires Magisk root access and a helper with `/sys/module/mvc3d/parameters/output_mode`.

Use JDK 17 or newer, Android SDK platform 28, and Android build-tools 35.0.0:

```sh
python3 build.py --tools /path/to/build-tools/35.0.0 --android-jar /path/to/platforms/android-28/android.jar
adb install -r .build/3d-output-0.2-experimental.apk
```

The build aligns, signs, and verifies the APK. It creates a local signing key under `local/` on the first build. Retain that key for updates. Build output and keys are ignored by Git.

Open **3D Output**, allow Magisk access, choose a format, and select **Apply selection**. The app verifies the kernel value before reporting a change. It then saves the preference to `/data/adb/modules/firetv_passthrough/mvc3d-output-mode`. **Check helper** reads the current selection without changing it. A root denial is reported separately from a failure to save an already-applied selection.

The kernel rejects selection changes during an MVC session. Stop playback before changing the selection. Restart persistence requires the matching PS7718 helper and updated `video/mvc3d-service.sh`; saving the file alone does not upgrade the boot-installed helper.

Selecting Void3D does not add MVC decoding to a player. The player must feed the MVC helper. Felzy's MVC integration and end-to-end movie output are still unfinished.
