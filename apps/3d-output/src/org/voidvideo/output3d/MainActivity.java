package org.voidvideo.output3d;

import android.app.Activity;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.os.Bundle;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;

/** Global MVC output selection; the kernel applies it at the next session start. */
public final class MainActivity extends Activity {
    private static final int FP = 101, VOID = 102;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private SharedPreferences preferences;
    private RadioGroup choices;
    private TextView saved, status;
    private Button check, save;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        preferences = getSharedPreferences("output", MODE_PRIVATE);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.rgb(18, 28, 34));
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(dp(48), dp(24), dp(48), dp(24));
        scroll.addView(content);
        content.addView(text("3D Output", 32, Color.WHITE));
        content.addView(text("Choose how this Cube should send 3D video to your display.", 17, 0xffc2d5db));
        choices = new RadioGroup(this);
        choices.setPadding(0, dp(12), 0, dp(8));
        choices.addView(option(FP, "HDMI frame packing", "For a display with HDMI 3D support."));
        choices.addView(option(VOID, "Void3D", "Two full-resolution eyes and metadata in a normal 4K frame."));
        content.addView(choices);
        String mode = preferences.getString("requested_mode", "");
        if ("frame_packing".equals(mode)) choices.check(FP);
        else if ("void3d".equals(mode)) choices.check(VOID);
        saved = text(savedLabel(mode), 16, 0xffa2e4d2);
        content.addView(saved);
        LinearLayout actions = new LinearLayout(this);
        save = new Button(this);
        save.setText("Apply selection");
        save.setEnabled(choices.getCheckedRadioButtonId() != -1);
        choices.setOnCheckedChangeListener((group, id) -> save.setEnabled(id == FP || id == VOID));
        save.setOnClickListener(v -> {
            String value = choices.getCheckedRadioButtonId() == VOID ? "void3d" : "frame_packing";
            runHelper(value);
        });
        actions.addView(save);
        check = new Button(this);
        check.setText("Check helper");
        check.setOnClickListener(v -> checkHelper());
        actions.addView(check);
        content.addView(actions);
        status = text("Checking the current output selection…", 16, 0xffe6c58e);
        status.setPadding(0, dp(10), 0, 0);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        content.addView(status);
        setContentView(scroll);
        choices.getChildAt(mode.equals("void3d") ? 1 : 0).requestFocus();
        checkHelper();
    }

    private RadioButton option(int id, String name, String detail) {
        RadioButton b = new RadioButton(this);
        b.setId(id);
        b.setText(name + "\n" + detail);
        b.setTextSize(18);
        b.setTextColor(Color.WHITE);
        b.setMinHeight(dp(68));
        b.setPadding(dp(10), dp(6), dp(10), dp(6));
        b.setButtonTintList(ColorStateList.valueOf(0xffa2e4d2));
        b.setOnFocusChangeListener((v, focused) -> v.setBackgroundColor(focused ? 0xff304953 : Color.TRANSPARENT));
        return b;
    }

    private TextView text(String value, int size, int color) {
        TextView t = new TextView(this);
        t.setText(value); t.setTextSize(size); t.setTextColor(color);
        return t;
    }

    private static String savedLabel(String mode) {
        if ("frame_packing".equals(mode)) return "Requested: HDMI frame packing";
        if ("void3d".equals(mode)) return "Requested: Void3D";
        return "No output preference saved.";
    }

    private void checkHelper() { runHelper(null); }

    private void runHelper(String requested) {
        // Only these two constants can enter the root command.
        if (requested != null && !"void3d".equals(requested) && !"frame_packing".equals(requested)) return;
        check.setEnabled(false);
        save.setEnabled(false);
        choices.setEnabled(false);
        status.setText("Checking output control… Allow Magisk access if prompted on the TV.");
        worker.execute(() -> {
            String result;
            String selected = null;
            Process process = null;
            try {
                String command = "test \"$(id -u)\" = 0 || exit 10; " +
                    "printf 'CONTROL_READY\\n'; test -d /sys/module/mvc3d || exit 11; " +
                    "test -f /sys/module/mvc3d/parameters/output_mode || exit 14; ";
                if (requested != null) {
                    command += "printf '%s\\n' '" + requested + "' > /sys/module/mvc3d/parameters/output_mode || exit 12; " +
                        "test \"$(cat /sys/module/mvc3d/parameters/output_mode)\" = '" + requested + "' || exit 15; " +
                        "printf 'SELECTION_WRITTEN\\n'; test -d /data/adb/modules/firetv_passthrough || exit 13; " +
                        "umask 077; printf '%s\\n' '" + requested + "' > /data/adb/modules/firetv_passthrough/mvc3d-output-mode.tmp || exit 13; " +
                        "mv /data/adb/modules/firetv_passthrough/mvc3d-output-mode.tmp /data/adb/modules/firetv_passthrough/mvc3d-output-mode || exit 13; ";
                }
                command += "cat /sys/module/mvc3d/parameters/output_mode";
                process = new ProcessBuilder("su", "-c", command).redirectErrorStream(true).start();
                if (!process.waitFor(25, TimeUnit.SECONDS)) {
                    process.destroyForcibly();
                    result = "The request timed out. Check the current selection before trying again.";
                } else {
                    String response = readSmall(process.getInputStream());
                    if (!response.startsWith("CONTROL_READY\n")) {
                        result = "Magisk did not grant root access. No output change was confirmed.";
                    } else if (process.exitValue() == 0) {
                    String value = response.replace("CONTROL_READY\n", "").replace("SELECTION_WRITTEN\n", "").trim();
                    if (!"void3d".equals(value) && !"frame_packing".equals(value)) {
                        result = "The helper returned an invalid selection. Output state could not be verified.";
                    } else {
                        selected = value;
                        result = "Selected: " + ("void3d".equals(value) ? "Void3D" : "HDMI frame packing") +
                            "\nTakes effect when an MVC 3D playback session starts.";
                    }
                } else if (process.exitValue() == 11) {
                    result = "The MVC helper is not loaded.";
                } else if (process.exitValue() == 12) {
                    result = "The kernel refused the change. Stop 3D playback, then try again.";
                } else if (process.exitValue() == 13) {
                    result = response.contains("SELECTION_WRITTEN\n")
                        ? "The live selection changed, but saving the preference failed."
                        : "The request failed before a selection change could be verified.";
                } else if (process.exitValue() == 14) {
                    result = "The installed helper does not support output selection.";
                } else if (process.exitValue() == 15) {
                    result = "The kernel selection did not match the request. Check the current selection.";
                } else {
                    result = "Output control failed. Check the current selection.";
                }
                }
            } catch (Exception error) {
                result = "Could not reach output control. Check Magisk access and the current selection.";
            } finally {
                if (process != null) process.destroy();
            }
            final String message = result, actual = selected;
            runOnUiThread(() -> {
                if (!isDestroyed()) {
                    if (actual != null) {
                        preferences.edit().putString("requested_mode", actual).apply();
                        choices.check("void3d".equals(actual) ? VOID : FP);
                        saved.setText("Current selection: " + ("void3d".equals(actual) ? "Void3D" : "HDMI frame packing"));
                    }
                    status.setText(message);
                    check.setEnabled(true);
                    choices.setEnabled(true);
                    save.setEnabled(choices.getCheckedRadioButtonId() != -1);
                }
            });
        });
    }

    private static String readSmall(InputStream stream) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] data = new byte[256];
        int n;
        while (out.size() < 1024 && (n = stream.read(data, 0, Math.min(data.length, 1024 - out.size()))) != -1) out.write(data, 0, n);
        return out.toString("UTF-8");
    }

    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    @Override public void onDestroy() { worker.shutdownNow(); super.onDestroy(); }
}
