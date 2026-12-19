package org.klamsy.app;

import android.app.Activity;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;

// Raw pixel insets for the system bars and display cutout. Used so QML can keep
// controls clear of the status and navigation bars once the app targets API 35+.
public class SystemBars {
    private SystemBars() {}

    // Turns off the translucent scrim Android draws behind the navigation and status bars
    // in edge-to-edge mode, so the app's own background shows there.
    public static void clearBarScrims(final Activity activity) {
        if (activity == null || Build.VERSION.SDK_INT < 29) {
            return;
        }
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                activity.getWindow().setNavigationBarContrastEnforced(false);
                activity.getWindow().setStatusBarContrastEnforced(false);
            }
        });
    }

    // Returns {left, top, right, bottom} in raw pixels; zeros when unavailable.
    public static int[] systemBarInsetsPx(Activity activity) {
        final int[] empty = new int[] {0, 0, 0, 0};
        if (activity == null) {
            return empty;
        }
        final View decor = activity.getWindow().getDecorView();
        final WindowInsets insets = decor.getRootWindowInsets();
        if (insets == null) {
            return empty;
        }
        if (Build.VERSION.SDK_INT >= 30) {
            final android.graphics.Insets bars = insets.getInsets(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            return new int[] {bars.left, bars.top, bars.right, bars.bottom};
        }
        return new int[] {
            insets.getSystemWindowInsetLeft(),
            insets.getSystemWindowInsetTop(),
            insets.getSystemWindowInsetRight(),
            insets.getSystemWindowInsetBottom()
        };
    }
}
