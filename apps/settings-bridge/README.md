# Fire TV Settings button repair

This APK routes `android.settings.SETTINGS` to Amazon's existing `com.amazon.tv.launcher.ui.MainSettingsActivity`. It needs no root access or third-party libraries. It does not replace the settings screen.

On PS7718, both Amazon `SettingsActivity` and `CTSDummySettingsHandler` redirect through HOME. With Couchy as Home, that returns to Couchy instead of opening settings. The full settings grid is in the launcher package, so disabling that entire package also removes the grid.

Build with `python3 build.py --tools /path/to/build-tools/35.0.0 --android-jar /path/to/platforms/android-28/android.jar`. Install `.build/fire-tv-settings-bridge.apk`, then apply the device configuration:

```sh
adb shell pm enable com.amazon.tv.launcher
adb shell pm disable com.amazon.tv.launcher/.ui.HomeActivity_vNext
adb shell pm disable com.amazon.tv.launcher/.ui.SettingsActivity
adb shell pm disable com.amazon.tv.settings.v2/.compliance.CTSDummySettingsHandler
adb shell cmd package set-home-activity com.conreo.couchytv/.MainActivity
```

Keep `MainSettingsActivity` enabled. Use `pm disable`, not `pm disable-user`, for these components: this Fire OS build did not disable the Home component with the latter command.

Verify that `adb shell am start -a android.settings.SETTINGS` opens Amazon's settings grid and that the remote's Home button returns to Couchy. To remove the routing repair, re-enable the two Settings handler components before uninstalling `org.voidvideo.settingsbridge`. Restoring Amazon Home is a separate choice.
