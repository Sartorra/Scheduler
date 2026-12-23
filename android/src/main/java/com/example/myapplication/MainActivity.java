package com.example.myapplication;

import android.app.NativeActivity;
import android.content.res.Configuration;
import android.os.Build;
import android.os.Bundle;
import android.system.ErrnoException;
import android.system.Os;
import android.view.WindowInsetsController;

public class MainActivity extends NativeActivity {
    static {
        System.loadLibrary("c++_shared");
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // The native code's working directory is "/", which it can't write to.
        try {
            Os.setenv("SCHEDULER_DATA_DIR", getFilesDir().getAbsolutePath(), true);
        } catch (ErrnoException e) {
            throw new RuntimeException(e);
        }
        passSystemColors();
        super.onCreate(savedInstanceState);
        matchSystemBars(getResources().getConfiguration());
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
