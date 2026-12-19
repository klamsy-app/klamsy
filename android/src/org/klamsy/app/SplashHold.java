package org.klamsy.app;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.ViewTreeObserver;

// Keeps the Android system splash (API 31+) or window-background icon (older) on screen
// until C++ releases it after the first real QML frame, or until the safety timeout.
public final class SplashHold {
    private SplashHold() {}

    private static final long SAFETY_TIMEOUT_MS = 5000;

    private static volatile boolean sReleased = false;
    private static ViewTreeObserver.OnPreDrawListener sListener = null;
    private static View sContent = null;
    private static final Handler sMainHandler = new Handler(Looper.getMainLooper());

    public static void install(Activity activity) {
        if (activity == null) {
            return;
        }
        sReleased = false;
        final View content = activity.findViewById(android.R.id.content);
        if (content == null) {
            return;
        }
        sContent = content;
        if (sListener != null && content.getViewTreeObserver().isAlive()) {
            content.getViewTreeObserver().removeOnPreDrawListener(sListener);
        }
        sListener = new ViewTreeObserver.OnPreDrawListener() {
            @Override
            public boolean onPreDraw() {
                if (sReleased) {
                    ViewTreeObserver observer = content.getViewTreeObserver();
                    if (observer.isAlive()) {
                        observer.removeOnPreDrawListener(this);
                    }
                    sListener = null;
                    return true;
                }
                return false;
            }
        };
        content.getViewTreeObserver().addOnPreDrawListener(sListener);
        sMainHandler.postDelayed(new Runnable() {
            @Override
            public void run() {
                release();
            }
        }, SAFETY_TIMEOUT_MS);
    }

    // Called from C++ via JNI after the first real screen has been swapped.
    public static void release() {
        if (sReleased) {
            return;
        }
        sReleased = true;
        final View content = sContent;
        if (content == null) {
            return;
        }
        sMainHandler.post(new Runnable() {
            @Override
            public void run() {
                content.invalidate();
            }
        });
    }
}
