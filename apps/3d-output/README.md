# Build the 3D Output preview

This APK saves an output preference locally and checks the installed MVC helper through Magisk. **It does not switch output modes.** The existing helper has no global Void3D selector; its START ioctl accepts only 2D or frame packing. The display layout, marker, and global selector still need implementation before the APK can apply a choice.

Use JDK 17 or newer, Android SDK platform 28, and Android build-tools 35.0.0:

```sh
python3 build.py --tools /path/to/build-tools/35.0.0 --android-jar /path/to/platforms/android-28/android.jar
```

The build creates `.build/3d-output-0.1-preview.apk`, aligns it, signs it, and verifies its signature. It generates a local preview key under `local/` on the first build. Keep that key for subsequent updates. Build output and signing material are ignored by Git.

Install with `adb install -r .build/3d-output-0.1-preview.apk`. Open **3D Output** from the launcher. **Save preference** stores only the requested mode. **Check helper** requests Magisk access and reads the module version; it makes no output changes.
