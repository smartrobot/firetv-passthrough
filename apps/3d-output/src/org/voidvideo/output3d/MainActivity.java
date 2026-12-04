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

/** Standalone preference UI. It never claims an unimplemented helper mode is active. */
public final class MainActivity extends Activity {
    private static final int FP = 101, VOID = 102;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private SharedPreferences preferences;
    private RadioGroup choices;
    private TextView saved, status;
    private Button check;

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
        Button save = new Button(this);
        save.setText("Save preference");
        save.setEnabled(choices.getCheckedRadioButtonId() != -1);
        choices.setOnCheckedChangeListener((group, id) -> save.setEnabled(id == FP || id == VOID));
        save.setOnClickListener(v -> {
            String value = choices.getCheckedRadioButtonId() == VOID ? "void3d" : "frame_packing";
            if (preferences.edit().putString("requested_mode", value).commit()) {
                saved.setText(savedLabel(value));
            } else saved.setText("Could not save the preference. Try again.");
        });
        actions.addView(save);
        check = new Button(this);
        check.setText("Check helper");
        check.setOnClickListener(v -> checkHelper());
        actions.addView(check);
        content.addView(actions);
        status = text("Not applied. This preview saves your preference only.\nThe helper still needs selectable Void3D output and its metadata marker.", 16, 0xffe6c58e);
        status.setPadding(0, dp(10), 0, 0);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        content.addView(status);
        setContentView(scroll);
        choices.getChildAt(mode.equals("void3d") ? 1 : 0).requestFocus();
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
        if ("frame_packing".equals(mode)) return "Saved preference: HDMI frame packing · Not applied";
        if ("void3d".equals(mode)) return "Saved preference: Void3D · Not applied";
        return "No output preference saved.";
    }

    private void checkHelper() {
        check.setEnabled(false);
        status.setText("Checking helper… Allow Magisk access if prompted on the TV.");
        worker.execute(() -> {
            String result;
            Process process = null;
            try {
                // Fixed read-only command; no user text enters the root shell.
                process = new ProcessBuilder("su", "-c",
                    "test \"$(id -u)\" = 0 || exit 10; " +
                    "test -d /sys/module/mvc3d || exit 11; " +
                    "cat /sys/module/mvc3d/version").redirectErrorStream(true).start();
                if (!process.waitFor(25, TimeUnit.SECONDS)) {
                    process.destroyForcibly();
                    result = "Root check timed out. Allow Magisk access, then check again.\nNo output change was made.";
                } else if (process.exitValue() == 0) {
                    String version = readSmall(process.getInputStream()).trim();
                    result = "MVC helper detected: " + version + "\nNot applied. Output switching is not implemented in this preview.";
                } else if (process.exitValue() == 11) {
                    result = "MVC helper is not loaded. Enable it in Fire TV AV and reboot.\nNo output change was made.";
                } else {
                    result = "Root access failed. Allow 3D Output in Magisk, then check again.\nNo output change was made.";
                }
            } catch (Exception error) {
                result = "Could not check the helper. Check Magisk installation and access.\nNo output change was made.";
            } finally {
                if (process != null) process.destroy();
            }
            final String message = result;
            runOnUiThread(() -> {
                if (!isDestroyed()) { status.setText(message); check.setEnabled(true); }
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
