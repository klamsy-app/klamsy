package org.klamsy.app;

import android.os.Bundle;

import org.qtproject.qt.android.bindings.QtActivity;

// The manifest declares portrait, so the starting window and the first display rotation Qt
// reads are portrait even when the phone is held sideways at launch. onCreate keeps the lock
// at runtime; unlock later restores UNSPECIFIED (see DeviceOrientation.lockPortraitAtStartup).
// SplashHold keeps the launcher-icon system splash until the first real QML frame.
public class MainActivity extends QtActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        DeviceOrientation.lockPortraitAtStartup(this);
        super.onCreate(savedInstanceState);
        SplashHold.install(this);
    }
}
