package org.mixxx;

import android.content.Context;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Handler;
import android.os.HandlerThread;
import android.util.Log;

/// Helper used by the native SoundManager to notice audio devices being
/// added or removed (e.g. a USB controller with a built-in sound card that
/// drops off a hub and comes back), so the sound devices can be reopened.
/// All methods are static and may be called from any thread attached to the
/// JVM.
public class AudioDeviceHelper {
    private static final String TAG = "MixxxAudioDeviceHelper";

    private static HandlerThread sHandlerThread = null;

    // Incremented whenever an audio device is added or removed. Polled by the
    // native side, which waits for it to settle before rescanning.
    private static volatile int sDeviceGeneration = 0;
    private static boolean sCallbackRegistered = false;

    private static synchronized void ensureDeviceCallback(Context context) {
        if (sCallbackRegistered || context == null) {
            return;
        }
        AudioManager audioManager =
                (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        if (audioManager == null) {
            Log.w(TAG, "No AudioManager available");
            return;
        }
        AudioDeviceCallback callback = new AudioDeviceCallback() {
            @Override
            public void onAudioDevicesAdded(AudioDeviceInfo[] addedDevices) {
                // Also called once right after registering, with the devices
                // already present: the native side ignores a generation
                // change when the device list is the same.
                sDeviceGeneration++;
                for (AudioDeviceInfo info : addedDevices) {
                    Log.i(TAG, "Audio device added: " + describe(info));
                }
            }

            @Override
            public void onAudioDevicesRemoved(AudioDeviceInfo[] removedDevices) {
                sDeviceGeneration++;
                for (AudioDeviceInfo info : removedDevices) {
                    Log.i(TAG, "Audio device removed: " + describe(info));
                }
            }
        };
        try {
            sHandlerThread = new HandlerThread(TAG);
            sHandlerThread.start();
            audioManager.registerAudioDeviceCallback(
                    callback, new Handler(sHandlerThread.getLooper()));
            sCallbackRegistered = true;
        } catch (Exception e) {
            Log.w(TAG, "Unable to register audio device callback: " + e.toString());
        }
    }

    /// Returns a counter that changes whenever audio devices are added or
    /// removed. Registers the device callback on first use.
    public static int getDeviceGeneration(Context context) {
        ensureDeviceCallback(context);
        return sDeviceGeneration;
    }

    /// Returns the current audio devices, one per line: "id|in|name|type" or
    /// "id|out|name|type" (type: AudioDeviceInfo.TYPE_*, e.g. 8 = Bluetooth
    /// A2DP). The id changes when a device is re-enumerated.
    public static String getDeviceList(Context context) {
        if (context == null) {
            return "";
        }
        AudioManager audioManager =
                (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        if (audioManager == null) {
            return "";
        }
        StringBuilder sb = new StringBuilder();
        for (AudioDeviceInfo info : audioManager.getDevices(AudioManager.GET_DEVICES_ALL)) {
            sb.append(info.getId())
                    .append(info.isSink() ? "|out|" : "|in|")
                    .append(info.getProductName())
                    .append("|")
                    .append(info.getType())
                    .append("\n");
        }
        return sb.toString();
    }

    private static String describe(AudioDeviceInfo info) {
        return info.getProductName() + " (id " + info.getId() + ", type " + info.getType()
                + (info.isSink() ? ", output)" : ", input)");
    }
}
