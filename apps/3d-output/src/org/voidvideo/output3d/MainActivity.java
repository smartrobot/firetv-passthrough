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
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import java.io.FileDescriptor;
import java.io.InterruptedIOException;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Global MVC output selection; the kernel applies it at the next session start. */
public final class MainActivity extends Activity {
    private static final String DEVICE = "/dev/mvc3dhw";
    private static final String[] MODES = { "frame_packing", "void3d", "tab", "sbs" };
    private static final String[] LABELS = { "HDMI frame packing", "Void3D", "Top-and-bottom (TAB)", "Side-by-side (SBS)" };
    private static final String[] DETAILS = {
        "For a display with HDMI 3D support.",
        "Two full-resolution eyes and metadata in a normal 4K frame.",
        "Half-height eyes stacked in a normal 1080p frame.",
        "Half-width eyes beside each other in a normal 1080p frame."
    };
    private static int modeIndex(String value) {
        for (int i = 0; i < MODES.length; i++) if (MODES[i].equals(value)) return i;
        return -1;
    }
    private static String modeLabel(String value) { return LABELS[modeIndex(value)]; }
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
        for (int i = 0; i < MODES.length; i++) choices.addView(option(101 + i, LABELS[i], DETAILS[i]));
        content.addView(choices);
        String mode = preferences.getString("requested_mode", "");
        if (modeIndex(mode) >= 0) choices.check(101 + modeIndex(mode));
        saved = text(savedLabel(mode), 16, 0xffa2e4d2);
        content.addView(saved);
        LinearLayout actions = new LinearLayout(this);
        save = new Button(this);
        save.setText("Apply selection");
        save.setEnabled(choices.getCheckedRadioButtonId() != -1);
        choices.setOnCheckedChangeListener((group, id) -> save.setEnabled(id >= 101 && id < 101 + MODES.length));
        save.setOnClickListener(v -> {
            int index = choices.getCheckedRadioButtonId() - 101;
            if (index < 0 || index >= MODES.length) return;
            String value = MODES[index];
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
        choices.getChildAt(Math.max(0, modeIndex(mode))).requestFocus();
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
        if (modeIndex(mode) >= 0) return "Requested: " + modeLabel(mode);
        return "No output preference saved.";
    }

    private void checkHelper() { runHelper(null); }

    /** "output=<name>" from the helper's status line; null from a helper without output control. */
    static String outputOf(String status) {
        for (String field : status.trim().split(" ")) if (field.startsWith("output=")) return field.substring(7);
        return null;
    }

    static String errorMessage(int errno, boolean writing) {
        if (errno == OsConstants.ENOENT || errno == OsConstants.ENODEV)
            return "The MVC 3D helper is not loaded. Turn on MVC 3D in Magisk \u2192 Modules \u2192 Fire TV AV, then restart.";
        if (errno == OsConstants.EACCES || errno == OsConstants.EPERM)
            return "This app cannot open the MVC 3D helper. Restart the Cube so the module can set up its access.";
        if (errno == OsConstants.EBUSY)
            return "3D playback is active. Stop playback, then try again.";
        if (writing && errno == OsConstants.EINVAL)
            return "The installed helper does not support changing the output from apps. Update the Fire TV AV module.";
        return "Output control failed (" + OsConstants.errnoName(errno) + "). Check the current selection.";
    }

    private void runHelper(String requested) {
        // Only the listed mode names are sent to the helper.
        if (requested != null && modeIndex(requested) < 0) return;
        check.setEnabled(false);
        save.setEnabled(false);
        choices.setEnabled(false);
        status.setText("Checking output control\u2026");
        worker.execute(() -> {
            String result;
            String selected = null;
            FileDescriptor fd = null;
            boolean writing = false;
            try {
                // The module opens this device to apps (its own SELinux type, mode 0666): no root needed.
                fd = Os.open(DEVICE, OsConstants.O_RDWR, 0);
                if (requested != null) {
                    writing = true;
                    byte[] command = ("output=" + requested + "\n").getBytes(StandardCharsets.US_ASCII);
                    Os.write(fd, command, 0, command.length);
                    writing = false;
                }
                byte[] buffer = new byte[256];
                int n = Os.read(fd, buffer, 0, buffer.length);
                String value = outputOf(new String(buffer, 0, Math.max(n, 0), StandardCharsets.US_ASCII));
                if (value == null) {
                    result = "The installed helper does not support output selection. Update the Fire TV AV module.";
                } else if (modeIndex(value) < 0) {
                    result = "The helper returned an unknown selection. Output state could not be verified.";
                } else if (requested != null && !requested.equals(value)) {
                    selected = value;
                    result = "The helper kept " + modeLabel(value) + ". Check the current selection.";
                } else {
                    selected = value;
                    result = "Selected: " + modeLabel(value) +
                        "\nTakes effect when an MVC 3D playback session starts. The module keeps it after a restart.";
                }
            } catch (ErrnoException error) {
                result = errorMessage(error.errno, writing);
            } catch (InterruptedIOException | RuntimeException error) {
                result = "Output control failed. Check the current selection.";
            } finally {
                if (fd != null) try { Os.close(fd); } catch (ErrnoException ignored) { }
            }
            final String message = result, actual = selected;
            runOnUiThread(() -> {
                if (!isDestroyed()) {
                    if (actual != null) {
                        preferences.edit().putString("requested_mode", actual).apply();
                        choices.check(101 + modeIndex(actual));
                        saved.setText("Current selection: " + modeLabel(actual));
                    }
                    status.setText(message);
                    check.setEnabled(true);
                    choices.setEnabled(true);
                    save.setEnabled(choices.getCheckedRadioButtonId() != -1);
                }
            });
        });
    }

    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    @Override public void onDestroy() { worker.shutdownNow(); super.onDestroy(); }
}
