package ca.sartorra.scheduler;

import android.Manifest;
import android.app.NativeActivity;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.os.Build;
import android.os.Bundle;
import android.os.FileObserver;
import android.system.ErrnoException;
import android.system.Os;
import android.view.WindowInsetsController;

public class MainActivity extends NativeActivity {
    private FileObserver fileObserver;

    static {
        System.loadLibrary("c++_shared");
        // NativeActivity loads this one without telling it about Java, which
        // src/time needs for time zones.
        System.loadLibrary("scheduler");
    }

    // Tells the native code whether the app is on screen; its timers run either way.
    private static native void setOnScreen(boolean visible);

    @Override
    protected void onStart() {
        super.onStart();
        setOnScreen(true);
    }

    @Override
    protected void onStop() {
        setOnScreen(false);
        super.onStop();
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // Before onStart, as the native code starts with super.onCreate.
        setOnScreen(true);
        // The native code's working directory is "/", which it can't write to.
        try {
            Os.setenv("SCHEDULER_DATA_DIR", getFilesDir().getAbsolutePath(), true);
        } catch (ErrnoException e) {
            throw new RuntimeException(e);
        }
        passSystemColors();
        watchFiles();
        askToNotify();
        super.onCreate(savedInstanceState);
        matchSystemBars(getResources().getConfiguration());
    }

    // The native code writes the pending reminders, and the Background Sync
    // setting, to files, by renaming a complete one over each; this turns them
    // into alarms and a job.
    @SuppressWarnings("deprecation") // The replacement needs API 29.
    private void watchFiles() {
        fileObserver = new FileObserver(getFilesDir().getAbsolutePath(), FileObserver.MOVED_TO) {
            @Override
            public void onEvent(int event, String path) {
                if (Reminders.FILE_NAME.equals(path)) {
                    Reminders.schedule(getApplicationContext());
                } else if (SyncJobService.FILE_NAME.equals(path)) {
                    SyncJobService.apply(getApplicationContext());
                }
            }
        };
        fileObserver.startWatching();
        Reminders.schedule(this);
        SyncJobService.apply(this);
    }

    private void askToNotify() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, 0);
        }
    }

    @Override
    protected void onDestroy() {
        fileObserver.stopWatching();
        super.onDestroy();
    }

    // The Material You palette, which follows the wallpaper. The order is the one
    // src/components/theme reads: the light colors, then the dark ones, each as
    // background, card, card hover, border, text, muted text and accent.
    private void passSystemColors() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
            return;
        }
        int[] ids = {
            android.R.color.system_neutral1_10,
            android.R.color.system_neutral2_50,
            android.R.color.system_neutral2_100,
            android.R.color.system_neutral2_200,
            android.R.color.system_neutral1_900,
            android.R.color.system_neutral2_700,
            android.R.color.system_accent1_600,

            android.R.color.system_neutral1_900,
            android.R.color.system_neutral2_800,
            android.R.color.system_neutral2_700,
            android.R.color.system_neutral2_600,
            android.R.color.system_neutral1_50,
            android.R.color.system_neutral2_200,
            android.R.color.system_accent1_200,
        };
        StringBuilder colors = new StringBuilder();
        for (int id : ids) {
            colors.append(Integer.toHexString(getColor(id))).append(' ');
        }
        try {
            Os.setenv("SCHEDULER_SYSTEM_COLORS", colors.toString(), true);
        } catch (ErrnoException e) {
            throw new RuntimeException(e);
        }
    }

    @Override
    public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        matchSystemBars(configuration);
    }

    // From Android 15 the app draws behind the system bars, so their icons must
    // contrast with it. Older versions give the bars a background of their own.
    private void matchSystemBars(Configuration configuration) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.VANILLA_ICE_CREAM) {
            return;
        }
        boolean night = (configuration.uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
        int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
            | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
        getWindow().getInsetsController().setSystemBarsAppearance(night ? 0 : light, light);
    }
}
