package org.klamsy.app;

import android.app.Activity;
import android.content.Context;
import android.content.pm.ActivityInfo;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.util.Log;
import android.view.OrientationEventListener;
import android.view.Window;
import android.view.WindowManager;

// Portrait lock for the camera and photo screens, plus a snapped device-rotation
// listener (0 / 90 / 180 / 270) with hysteresis so near-45° readings do not flicker.
// When the phone lies flat, gravity is mostly along Z; the last snap is kept so the
// chrome does not jump to landscape.
public class DeviceOrientation {
    private DeviceOrientation() {}

    private static int sSavedOrientation = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
    private static boolean sPortraitLocked = false;
    private static OrientationEventListener sListener = null;
    private static SensorManager sSensorManager = null;
    private static Sensor sAccelerometer = null;
    private static boolean sAccelRegistered = false;
    private static int sSnapped = 0;
    // The first reading after enable is always reported, so a stale angle set while not
    // listening is replaced by the phone's real one (unless the phone is flat).
    private static boolean sReportNext = false;
    private static int sSavedRotationAnimation = WindowManager.LayoutParams.ROTATION_ANIMATION_ROTATE;
    private static boolean sJumpCutApplied = false;
    private static boolean sFlat = false;

    // Stay on the current snap until past the 45° midpoint by this many degrees.
    private static final int HYSTERESIS = 20;
    // |gravity Z| above enter → flat; must drop below exit before snaps resume.
    private static final float FLAT_ENTER_Z = 8.0f;
    private static final float FLAT_EXIT_Z = 7.0f;

    private static native void nativeRotationChanged(int degrees);

    private static final SensorEventListener sAccelListener = new SensorEventListener() {
        @Override
        public void onSensorChanged(SensorEvent event) {
            if (event == null || event.values == null || event.values.length < 3) {
                return;
            }
            final float absZ = Math.abs(event.values[2]);
            if (sFlat) {
                if (absZ < FLAT_EXIT_Z) {
                    sFlat = false;
                }
            } else if (absZ > FLAT_ENTER_Z) {
                sFlat = true;
            }
        }

        @Override
        public void onAccuracyChanged(Sensor sensor, int accuracy) {}
    };

    // Instant window orientation changes while camera/photo screens hold the portrait lock.
    private static void applyJumpCutRotation(Activity activity, boolean jumpCut) {
        final Window window = activity.getWindow();
        if (window == null) {
            return;
        }
        final WindowManager.LayoutParams lp = window.getAttributes();
        if (jumpCut) {
            if (!sJumpCutApplied) {
                sSavedRotationAnimation = lp.rotationAnimation;
                sJumpCutApplied = true;
            }
            lp.rotationAnimation = WindowManager.LayoutParams.ROTATION_ANIMATION_JUMPCUT;
        } else if (sJumpCutApplied) {
            lp.rotationAnimation = sSavedRotationAnimation;
            sJumpCutApplied = false;
        } else {
            return;
        }
        window.setAttributes(lp);
    }

    // Called from MainActivity.onCreate before Qt draws. Saves UNSPECIFIED so a later
    // setPortraitLocked(false) restores free orientation, not this startup portrait.
    public static void lockPortraitAtStartup(Activity activity) {
        if (activity == null) {
            return;
        }
        sSavedOrientation = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
        sPortraitLocked = true;
        applyJumpCutRotation(activity, true);
        activity.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
    }

    public static void setPortraitLocked(final Activity activity, final boolean locked) {
        if (activity == null) {
            return;
        }
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (locked) {
                    if (!sPortraitLocked) {
                        sSavedOrientation = activity.getRequestedOrientation();
                        sPortraitLocked = true;
                    }
                    applyJumpCutRotation(activity, true);
                    activity.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
                } else if (sPortraitLocked) {
                    activity.setRequestedOrientation(sSavedOrientation);
                    sPortraitLocked = false;
                }
                Log.d("Klamsy", "Rotation: setPortraitLocked locked=" + locked
                        + " requestedOrientation=" + activity.getRequestedOrientation());
            }
        });
    }

    public static void setListening(final Activity activity, final boolean enabled) {
        if (activity == null) {
            return;
        }
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (enabled) {
                    ensureListener(activity);
                    if (sListener != null) {
                        sReportNext = true;
                        sListener.enable();
                    }
                    setAccelListening(activity, true);
                } else {
                    if (sListener != null) {
                        sListener.disable();
                    }
                    setAccelListening(activity, false);
                    // Unknown until the accelerometer reports again
                    sFlat = false;
                }
            }
        });
    }

    private static void setAccelListening(Context context, boolean enabled) {
        if (enabled) {
            ensureAccel(context);
            if (sSensorManager != null && sAccelerometer != null && !sAccelRegistered) {
                sSensorManager.registerListener(sAccelListener, sAccelerometer,
                        SensorManager.SENSOR_DELAY_UI);
                sAccelRegistered = true;
            }
        } else if (sSensorManager != null && sAccelRegistered) {
            sSensorManager.unregisterListener(sAccelListener);
            sAccelRegistered = false;
        }
    }

    private static void ensureAccel(Context context) {
        if (sSensorManager != null) {
            return;
        }
        sSensorManager = (SensorManager) context.getApplicationContext()
                .getSystemService(Context.SENSOR_SERVICE);
        if (sSensorManager != null) {
            sAccelerometer = sSensorManager.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        }
    }

    private static void ensureListener(final Context context) {
        if (sListener != null) {
            return;
        }
        sListener = new OrientationEventListener(context.getApplicationContext()) {
            @Override
            public void onOrientationChanged(int orientation) {
                if (orientation == OrientationEventListener.ORIENTATION_UNKNOWN) {
                    return;
                }
                // Flat on a table: keep the previous snap (0 at start) instead of a
                // spurious landscape reading from the orientation listener. A report forced
                // by setListening waits for the first reading taken off the table.
                if (sFlat) {
                    return;
                }
                final int next = sReportNext ? nearestSnap(orientation)
                                             : snapWithHysteresis(orientation, sSnapped);
                if (sReportNext || next != sSnapped) {
                    sReportNext = false;
                    sSnapped = next;
                    Log.d("Klamsy", "Rotation: raw=" + orientation + " snapped=" + next
                            + " flat=" + sFlat);
                    nativeRotationChanged(next);
                }
            }
        };
        if (!sListener.canDetectOrientation()) {
            sListener = null;
        }
    }

    // orientation: 0 = natural portrait; 90 = tilted left (counter-clockwise).
    static int snapWithHysteresis(int orientation, int current) {
        final int o = ((orientation % 360) + 360) % 360;
        final int distToCurrent = circularDistance(o, current);
        if (distToCurrent <= 45 + HYSTERESIS) {
            return current;
        }
        return nearestSnap(o);
    }

    // Nearest of 0 / 90 / 180 / 270.
    static int nearestSnap(int orientation) {
        final int o = ((orientation % 360) + 360) % 360;
        return ((o + 45) / 90) % 4 * 90;
    }

    private static int circularDistance(int a, int b) {
        final int d = Math.abs(a - b) % 360;
        return Math.min(d, 360 - d);
    }
}
