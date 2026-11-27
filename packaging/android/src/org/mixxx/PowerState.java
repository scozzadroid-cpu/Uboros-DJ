package org.mixxx;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Build;
import android.os.PowerManager;

/**
 * Whether the phone has heat and battery to spare for work that can wait (the stem pass at the
 * best quality while no deck plays, saving the stems as FLAC). The stems of a deck that plays
 * are never held back by this.
 */
public final class PowerState {
    private static final int kMinBatteryPercent = 30;

    private PowerState() {
    }

    /** 0: go on, 1: the phone is hot, 2: battery low (not charging) or battery saver on. */
    public static int backgroundBlock(Context context) {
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
