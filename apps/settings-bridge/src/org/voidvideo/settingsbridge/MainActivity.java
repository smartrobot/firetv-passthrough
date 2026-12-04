package org.voidvideo.settingsbridge;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.widget.TextView;

/** Route standard Settings requests to the real Fire TV settings menu, not HOME. */
public final class MainActivity extends Activity {
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        try {
            startActivity(new Intent().setClassName("com.amazon.tv.launcher",
                    "com.amazon.tv.launcher.ui.MainSettingsActivity"));
            finish();
        } catch (RuntimeException error) {
            TextView message = new TextView(this);
            message.setText("Cannot open Fire TV Settings. Check that com.amazon.tv.launcher is enabled.\n\n" + error.getMessage());
            message.setTextSize(22);
            message.setPadding(48, 48, 48, 48);
            setContentView(message);
        }
    }
}
