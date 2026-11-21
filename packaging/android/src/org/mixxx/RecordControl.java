package org.mixxx;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.util.Log;

import java.util.concurrent.atomic.AtomicInteger;

/**
 * Starts and stops the recording of the main mix from adb, for the demo
 * videos:
 *   adb shell am broadcast -a org.mixxx.action.RECORD --es cmd start
 * cmd: start, stop, toggle or status. The reply ("data=") is the state.
 * Only the adb shell can send it: the receiver requires
 * android.permission.DUMP. The command is picked up by
 * AndroidRecordingRemote (C++) within 100 ms.
 */
public class RecordControl {
    private static final String TAG = "MixxxRecordControl";
    public static final String ACTION = "org.mixxx.action.RECORD";

    private static final AtomicInteger sCommand = new AtomicInteger(0);
    private static volatile String sStatus = "idle";
    private static boolean sRegistered = false;

    public static synchronized void register(Context context) {
        if (sRegistered) {
            return;
        }
        BroadcastReceiver receiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context c, Intent intent) {
                String cmd = intent.getStringExtra("cmd");
                int code = 0;
                if ("start".equals(cmd)) {
                    code = 1;
                } else if ("stop".equals(cmd)) {
                    code = 2;
                } else if ("toggle".equals(cmd)) {
                    code = 3;
                }
                if (code > 0) {
                    sCommand.set(code);
                    setResultData("queued " + cmd + "; was: " + sStatus);
                } else if ("status".equals(cmd)) {
                    setResultData(sStatus);
                } else {
                    setResultData("unknown cmd '" + cmd + "' (start, stop, toggle, status)");
                }
                setResultCode(code > 0 || "status".equals(cmd) ? 1 : 0);
                Log.i(TAG, "cmd " + cmd + " at " + System.currentTimeMillis());
            }
        };
        IntentFilter filter = new IntentFilter(ACTION);
        context.getApplicationContext().registerReceiver(receiver,
                filter,
                "android.permission.DUMP",
                null,
                Context.RECEIVER_EXPORTED);
        sRegistered = true;
    }

    public static int takeCommand() {
        return sCommand.getAndSet(0);
    }

    public static void setStatus(String status) {
        sStatus = status;
    }
}
