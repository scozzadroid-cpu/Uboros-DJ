package org.mixxx;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Build;
import android.os.PowerManager;

/**
 * Heat and battery of the phone, for a notice in the interface. Nothing is held back because of
 * it: the user decides.
 */
public final class PowerState {
    private static final int kMinBatteryPercent = 30;

    private PowerState() {
    }

    /** 0: nothing to tell, 1: the phone is hot, 2: battery low (not charging) or battery saver on. */
    public static int powerWarning(Context context) {
        try {
            PowerManager power = (PowerManager) context.getSystemService(Context.POWER_SERVICE);
            if (power != null) {
                if (Build.VERSION.SDK_INT >= 29
                        && power.getCurrentThermalStatus()
                                >= PowerManager.THERMAL_STATUS_MODERATE) {
                    return 1;
                }
                if (power.isPowerSaveMode()) {
                    return 2;
                }
            }
            Intent battery = context.registerReceiver(
                    null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            if (battery != null) {
                int level = battery.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
                int scale = battery.getIntExtra(BatteryManager.EXTRA_SCALE, -1);
                boolean plugged = battery.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0;
                if (!plugged && level >= 0 && scale > 0
                        && level * 100 / scale < kMinBatteryPercent) {
                    return 2;
                }
            }
        } catch (Throwable t) {
            // Not known: go on
        }
        return 0;
    }
}
