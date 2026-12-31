package org.mixxx;

import android.Manifest;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanRecord;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.content.pm.PackageManager;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.os.SystemClock;
import android.util.Log;
import java.io.IOException;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.UUID;

/// DJ controllers over Bluetooth LE MIDI. Android does not connect them by
/// itself, not even paired ones: the app has to search for the controller and ask
/// MidiManager to open it. From then on it is a MIDI device like the USB ones
/// and the rest of the app (MidiHelper, AndroidMidiEnumerator) finds it there.
///
/// Everything runs on the main thread; the native side polls getStatus().
public class BluetoothMidi {
    private static final String TAG = "UborosBleMidi";
    private static final UUID MIDI_SERVICE =
            UUID.fromString("03B80E5A-EDE8-4B33-A751-6CE34EC4C700");

    /// A search started by hand
    private static final long SCAN_MS = 20000;
    /// The automatic search for the controller used last: a scan takes air time
    /// from a Bluetooth speaker, so it ends. At the start of the app, and after a
    /// lost link (out of range, its power bank changed)
    private static final long AUTO_START_MS = 120000;
    private static final long AUTO_LOST_MS = 600000;
    /// Before an automatic attempt that failed is made again: Android refuses
    /// more than 5 scans in 30 s
    private static final long RETRY_MS = 7000;
    private static final long CONNECT_TIMEOUT_MS = 20000;
    /// From the link to a working MIDI device: Android still has to read the
    /// services and agree on the packet size, what is sent before may be lost
    private static final long SETTLE_MS = 1500;
    /// The last messages (lights off) go over the air before the link is closed
    private static final long GOODBYE_MS = 500;
    private static final long TICK_MS = 300;

    private static final Handler sMain = new Handler(Looper.getMainLooper());
    private static final Map<String, BluetoothDevice> sFound = new LinkedHashMap<>();
    private static final Map<String, String> sNames = new LinkedHashMap<>();

    // "idle", "scanning", "waiting" (searching the last controller), "connecting", "connected"
    private static String sState = "idle";
    // "", "off", "notfound", "failed", "lost", "cable" (the same one is on USB)
    private static String sError = "";
    private static String sAddress = "";
    private static String sName = "";
    private static MidiDevice sDevice = null;
    private static ScanCallback sScan = null;
    private static long sDeadline = 0;
    // End of the automatic search, from its start until the controller is connected;
    // 0 = what runs was started by hand
    private static long sAutoUntil = 0;
    private static long sLinkedAt = 0;
    // Grows at every attempt: an answer to an old one is thrown away
    private static int sAttempt = 0;
    // The controller that is ours but does not take messages yet, or no more
    private static volatile String sNotReadyAddress = "";

    public static boolean isSupported(Context context) {
        PackageManager pm = context.getPackageManager();
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.S
                && pm.hasSystemFeature(PackageManager.FEATURE_BLUETOOTH_LE)
                && pm.hasSystemFeature(PackageManager.FEATURE_MIDI);
    }

    public static boolean hasPermission(Context context) {
        return context.checkSelfPermission(Manifest.permission.BLUETOOTH_SCAN)
                        == PackageManager.PERMISSION_GRANTED
                && context.checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT)
                        == PackageManager.PERMISSION_GRANTED;
    }

    /// First line "state|error|address|name", then one "address|name" line per
    /// controller found
    public static synchronized String getStatus() {
        StringBuilder sb = new StringBuilder();
        sb.append(sState).append('|').append(sError).append('|').append(sAddress).append('|').append(sName);
        for (Map.Entry<String, String> found : sNames.entrySet()) {
            sb.append('\n').append(found.getKey()).append('|').append(found.getValue());
        }
        return sb.toString();
    }

    /// True for the device this class is still connecting: MidiHelper hides it
    /// until it is ready, so that the first lights of the mapping are not lost
    static boolean isNotReady(MidiDeviceInfo info) {
        final String address = sNotReadyAddress;
        return !address.isEmpty() && address.equals(addressOf(info));
    }

    /// The name this class connected the device with, or "" if it is not ours.
    /// Android may give a device that comes back without its name, and the
    /// mapping is found by name.
    static String nameOf(MidiDeviceInfo info) {
        final String address = addressOf(info);
        synchronized (BluetoothMidi.class) {
            return !address.isEmpty() && address.equals(sAddress) ? sName : "";
        }
    }

    private static String addressOf(MidiDeviceInfo info) {
        Bundle properties = info.getType() == MidiDeviceInfo.TYPE_BLUETOOTH ? info.getProperties() : null;
        BluetoothDevice device = properties == null
                ? null
                : properties.getParcelable(MidiDeviceInfo.PROPERTY_BLUETOOTH_DEVICE);
        return device == null ? "" : device.getAddress();
    }

    /// Searches for controllers nearby
    public static void scan(final Context context) {
        sMain.post(() -> startScan(context, "", "", 0));
    }

    /// Searches for the controller used last and connects it when it is there.
    /// Not while a controller is connected with the cable.
    public static void reconnect(final Context context, final String address, final String name) {
        sMain.post(() -> {
            synchronized (BluetoothMidi.class) {
                if (!sState.equals("idle")) {
                    return;
                }
            }
            startAutomatic(context, address, name, AUTO_START_MS);
        });
    }

    /// Also stops an automatic attempt to connect
    public static void stopScan(final Context context) {
        sMain.post(() -> {
            if (sScan != null || sAutoUntil != 0) {
                goIdle(context);
            }
        });
    }

    /// The same controller was plugged in with the cable, the better link: the
    /// automatic search ends, and the one over Bluetooth gives way. Called before
    /// the devices are read again, so that the two are never open together.
    static void cableConnected(final Context context, String usbName) {
        final String address;
        synchronized (BluetoothMidi.class) {
            if (!isSameProduct(sName, usbName)) {
                return;
            }
            final boolean open = sState.equals("connected") || sState.equals("connecting");
            address = open ? sAddress : "";
        }
        if (!address.isEmpty()) {
            sNotReadyAddress = address;
        }
        sMain.post(() -> {
            if (!address.isEmpty() || sAutoUntil != 0) {
                Log.i(TAG, "a controller on the cable: Bluetooth stops");
                goIdle(context);
            }
            if (!address.isEmpty()) {
                // Still listed until the native side closes it
                sNotReadyAddress = address;
            }
        });
    }

    /// "DDJ-FLX4" or "DDJ-FLX4_1A2B" in the air, "AlphaTheta Corporation DDJ-FLX4"
    /// on the cable: the last word is the product, as in ControllerManager
    static boolean isSameProduct(String airName, String usbName) {
        final String trimmed = usbName.trim().toLowerCase(Locale.ROOT);
        final String product = trimmed.substring(trimmed.lastIndexOf(' ') + 1);
        return product.length() >= 4 && airName.toLowerCase(Locale.ROOT).contains(product);
    }

    public static void connect(final Context context, final String address) {
        sMain.post(() -> {
            BluetoothDevice device;
            String name;
            synchronized (BluetoothMidi.class) {
                device = sFound.get(address);
                name = sNames.get(address);
            }
            if (device != null) {
                goIdle(context);
                if (MidiHelper.hasUsbDevice(context, name)) {
                    fail("cable");
                } else {
                    open(context, device, name);
                }
            }
        });
    }

    public static void disconnect(final Context context) {
        sMain.post(() -> {
            final MidiDevice device = sDevice;
            sDevice = null;
            goIdle(context);
            if (device != null) {
                sNotReadyAddress = sAddress;
                sMain.postDelayed(() -> close(device), GOODBYE_MS);
            }
            synchronized (BluetoothMidi.class) {
                sAddress = "";
                sName = "";
            }
        });
    }

    private static void goIdle(Context context) {
        endScan(context);
        closeDevice();
        sAutoUntil = 0;
        synchronized (BluetoothMidi.class) {
            sState = "idle";
            sError = "";
        }
    }

    private static BluetoothAdapter adapter(Context context) {
        BluetoothManager manager =
                (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
        return manager == null ? null : manager.getAdapter();
    }

    private static void fail(String error) {
        sAutoUntil = 0;
        synchronized (BluetoothMidi.class) {
            sState = "idle";
            sError = error;
        }
        Log.i(TAG, "idle: " + error);
    }

    private static String clean(String name) {
        return name == null ? "" : name.replace('|', ' ').replace('\n', ' ').trim();
    }

    /// Controllers that do not write the MIDI service in what they announce are
    /// recognized by their name
    private static boolean looksLikeController(ScanRecord record, String name) {
        if (record != null && record.getServiceUuids() != null
                && record.getServiceUuids().contains(new ParcelUuid(MIDI_SERVICE))) {
            return true;
        }
        final String upper = name.toUpperCase(Locale.ROOT);
        return upper.startsWith("DDJ") || upper.contains("MIDI");
    }

    private static void startAutomatic(Context context, String address, String name, long durationMs) {
        // Not any USB device with MIDI: a sound card can have a MIDI port too
        if (!MidiHelper.hasUsbDevice(context, name)) {
            startScan(context, address, name, SystemClock.elapsedRealtime() + durationMs);
        }
    }

    /// The automatic search goes on with the screen off, where Android gives results
    /// only to a scan with filters
    private static List<ScanFilter> filters(String address, String name) {
        final List<ScanFilter> filters = new ArrayList<>();
        filters.add(new ScanFilter.Builder().setDeviceAddress(address).build());
        if (!name.isEmpty()) {
            filters.add(new ScanFilter.Builder().setDeviceName(name).build());
        }
        filters.add(new ScanFilter.Builder().setServiceUuid(new ParcelUuid(MIDI_SERVICE)).build());
        return filters;
    }

    /// By hand, or automatic: for the wanted controller, until autoUntil (else 0)
    private static void startScan(final Context context, final String wantedAddress,
            final String wantedName, final long autoUntil) {
        if (!isSupported(context) || !hasPermission(context)) {
            return;
        }
        final boolean automatic = autoUntil != 0;
        synchronized (BluetoothMidi.class) {
            if (sState.equals("connected") || sState.equals("connecting")) {
                return;
            }
        }
        endScan(context);
        synchronized (BluetoothMidi.class) {
            sFound.clear();
            sNames.clear();
        }
        final BluetoothAdapter adapter = adapter(context);
        final BluetoothLeScanner scanner =
                adapter != null && adapter.isEnabled() ? adapter.getBluetoothLeScanner() : null;
        if (scanner == null) {
            fail("off");
            return;
        }
        synchronized (BluetoothMidi.class) {
            sState = automatic ? "waiting" : "scanning";
            sError = "";
            sName = automatic ? clean(wantedName) : "";
            sAddress = wantedAddress;
        }
        sAutoUntil = autoUntil;
        sScan = new ScanCallback() {
            @Override
            public void onScanResult(int type, ScanResult result) {
                final BluetoothDevice device = result.getDevice();
                String name = "";
                try {
                    name = result.getScanRecord() == null ? "" : clean(result.getScanRecord().getDeviceName());
                    if (name.isEmpty()) {
                        name = clean(device.getName());
                    }
                } catch (SecurityException e) {
                    Log.w(TAG, "no permission for the name: " + e);
                }
                // The address of some controllers changes: the name is good too
                final boolean wanted = automatic
                        && (device.getAddress().equals(wantedAddress)
                                || (!name.isEmpty() && name.equals(clean(wantedName))));
                if (sScan != this || !(wanted || looksLikeController(result.getScanRecord(), name))) {
                    return;
                }
                final boolean isNew;
                synchronized (BluetoothMidi.class) {
                    isNew = !sFound.containsKey(device.getAddress());
                    sFound.put(device.getAddress(), device);
                    if (!name.isEmpty() || isNew) {
                        sNames.put(device.getAddress(), name.isEmpty() ? device.getAddress() : name);
                    }
                }
                if (isNew) {
                    Log.i(TAG, "found " + name);
                }
                if (wanted) {
                    open(context, device, name.isEmpty() ? wantedName : name);
                }
            }

            @Override
            public void onScanFailed(int errorCode) {
                Log.w(TAG, "scan failed: " + errorCode);
                if (sScan == this) {
                    sScan = null;
                    attemptFailed(context);
                }
            }
        };
        final ScanSettings settings = new ScanSettings.Builder()
                .setScanMode(automatic ? ScanSettings.SCAN_MODE_LOW_POWER
                                       : ScanSettings.SCAN_MODE_LOW_LATENCY)
                .build();
        try {
            // By hand no filter: see looksLikeController()
            scanner.startScan(automatic ? filters(wantedAddress, clean(wantedName))
                                        : new ArrayList<ScanFilter>(),
                    settings, sScan);
        } catch (RuntimeException e) {
            Log.w(TAG, "cannot scan: " + e);
            sScan = null;
            fail("failed");
            return;
        }
        final ScanCallback mine = sScan;
        sMain.postDelayed(() -> {
            if (sScan != mine) {
                return;
            }
            endScan(context);
            final boolean none;
            synchronized (BluetoothMidi.class) {
                none = sNames.isEmpty();
            }
            fail(automatic || none ? "notfound" : "");
        }, automatic ? Math.max(0, autoUntil - SystemClock.elapsedRealtime()) : SCAN_MS);
        Log.i(TAG, automatic ? "searching the controller used last" : "searching");
    }

    private static void endScan(Context context) {
        if (sScan == null) {
            return;
        }
        final ScanCallback scan = sScan;
        sScan = null;
        try {
            BluetoothAdapter adapter = adapter(context);
            BluetoothLeScanner scanner = adapter == null ? null : adapter.getBluetoothLeScanner();
            if (scanner != null) {
                scanner.stopScan(scan);
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "cannot stop the scan: " + e);
        }
    }

    private static void open(final Context context, final BluetoothDevice device, String name) {
        endScan(context);
        final MidiManager midi = (MidiManager) context.getSystemService(Context.MIDI_SERVICE);
        if (midi == null) {
            fail("failed");
            return;
        }
        closeDevice();
        final int attempt = ++sAttempt;
        synchronized (BluetoothMidi.class) {
            sState = "connecting";
            sError = "";
            sAddress = device.getAddress();
            sName = clean(name);
        }
        sNotReadyAddress = device.getAddress();
        sLinkedAt = 0;
        sDeadline = SystemClock.elapsedRealtime() + CONNECT_TIMEOUT_MS;
        Log.i(TAG, "connecting " + name);
        try {
            midi.openBluetoothDevice(device, opened -> {
                if (attempt != sAttempt) {
                    close(opened);
                } else if (opened == null) {
                    attemptFailed(context);
                } else {
                    sDevice = opened;
                }
            }, sMain);
        } catch (RuntimeException e) {
            Log.w(TAG, "cannot open: " + e);
            attemptFailed(context);
            return;
        }
        sMain.postDelayed(() -> tick(context, device, attempt), TICK_MS);
    }

    /// The MIDI device is there before the radio link is: follows the link
    private static void tick(final Context context, final BluetoothDevice device, final int attempt) {
        if (attempt != sAttempt) {
            return;
        }
        final long now = SystemClock.elapsedRealtime();
        boolean linked = false;
        try {
            BluetoothManager manager =
                    (BluetoothManager) context.getSystemService(Context.BLUETOOTH_SERVICE);
            linked = sDevice != null && manager.getConnectionState(device, BluetoothProfile.GATT)
                            == BluetoothProfile.STATE_CONNECTED;
        } catch (RuntimeException e) {
            Log.w(TAG, "cannot read the link: " + e);
        }
        final boolean connected;
        synchronized (BluetoothMidi.class) {
            connected = sState.equals("connected");
        }
        if (connected && !linked) {
            // Out of range, switched off or without power
            final String address = sAddress;
            final String name = sName;
            closeDevice();
            fail("lost");
            startAutomatic(context, address, name, AUTO_LOST_MS);
            return;
        }
        if (!connected) {
            if (linked && sLinkedAt == 0) {
                sLinkedAt = now;
            } else if (linked && now - sLinkedAt >= SETTLE_MS) {
                synchronized (BluetoothMidi.class) {
                    sState = "connected";
                }
                sAutoUntil = 0;
                sNotReadyAddress = "";
                Log.i(TAG, "connected");
                MidiHelper.deviceListChanged();
            } else if (!linked && (sLinkedAt != 0 || now > sDeadline)) {
                attemptFailed(context);
                return;
            }
        }
        sMain.postDelayed(() -> tick(context, device, attempt), connected ? 1000 : TICK_MS);
    }

    /// An automatic attempt is made again after a while, until the end of the search
    private static void attemptFailed(final Context context) {
        closeDevice();
        final long autoUntil = sAutoUntil;
        if (SystemClock.elapsedRealtime() + RETRY_MS >= autoUntil) {
            fail("failed");
            return;
        }
        final String address;
        final String name;
        synchronized (BluetoothMidi.class) {
            sState = "waiting";
            address = sAddress;
            name = sName;
        }
        final int attempt = sAttempt;
        Log.i(TAG, "not connected, trying again");
        sMain.postDelayed(() -> {
            // Stopped, or something else started meanwhile
            if (attempt == sAttempt && sAutoUntil == autoUntil) {
                startScan(context, address, name, autoUntil);
            }
        }, RETRY_MS);
    }

    private static void closeDevice() {
        ++sAttempt;
        sNotReadyAddress = "";
        final MidiDevice device = sDevice;
        sDevice = null;
        close(device);
    }

    private static void close(MidiDevice device) {
        if (device == null) {
            return;
        }
        try {
            device.close();
        } catch (IOException e) {
            Log.w(TAG, "cannot close: " + e);
        }
    }
}
