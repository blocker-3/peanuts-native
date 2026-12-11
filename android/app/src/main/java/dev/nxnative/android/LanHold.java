package dev.nxnative.android;

import android.content.Context;
import android.net.wifi.WifiManager;
import android.util.Log;

import java.util.List;

/**
 * What the phone's Wi-Fi is held to while a game with LAN play runs (DM_LAN=1): a multicast lock and a low-latency Wi-Fi lock, taken at the game's start
 * and released when its screen goes. An idle Wi-Fi chip in power save drops the broadcast frames that find a host (they come only at the access point's
 * beacon interval, and many chips filter them); a device that is sending itself is awake and hears them, which is what the first device test showed
 * (hosts heard nearly always while the phone was announcing, 2% of the time while it was only listening). Both locks are not reference counted:
 * one acquire, one release.
 */
final class LanHold {
    private static final String TAG = "NxLan";
    private static WifiManager.MulticastLock multicast;
    private static WifiManager.WifiLock wifi;

    private LanHold() {}

    /** Takes both locks when the game's environment has LAN play on; returns "multicast=1,wifi=1" (0 for one not held), "off" when LAN play is off. */
    static String start(Context c, List<String> env) {
        boolean on = false;
        for (String kv : env) if (kv.startsWith("DM_LAN=")) on = GameActivity.envOn(kv.substring(7));
        if (!on) return "off";
        WifiManager wm = c.getApplicationContext().getSystemService(WifiManager.class);
        if (wm == null) return "multicast=0,wifi=0";
        if (multicast == null) {
            try {
                multicast = wm.createMulticastLock(TAG);
                multicast.setReferenceCounted(false);
                multicast.acquire();
            } catch (RuntimeException e) {   // a refused lock costs reach, never the game
                Log.w(TAG, "multicast lock: " + e);
                multicast = null;
            }
        }
        if (wifi == null) {
            try {
                wifi = wm.createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, TAG);
                wifi.setReferenceCounted(false);
                wifi.acquire();
            } catch (RuntimeException e) {
                Log.w(TAG, "Wi-Fi lock: " + e);
                wifi = null;
            }
        }
        return "multicast=" + (multicast != null && multicast.isHeld() ? 1 : 0) + ",wifi=" + (wifi != null && wifi.isHeld() ? 1 : 0);
    }

    static void stop() {
        try { if (multicast != null && multicast.isHeld()) multicast.release(); } catch (RuntimeException e) { Log.w(TAG, "multicast release: " + e); }
        try { if (wifi != null && wifi.isHeld()) wifi.release(); } catch (RuntimeException e) { Log.w(TAG, "Wi-Fi release: " + e); }
        multicast = null;
        wifi = null;
    }
}
