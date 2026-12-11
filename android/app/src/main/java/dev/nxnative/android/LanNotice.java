package dev.nxnative.android;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;

/**
 * What the host tells the player about LAN play when the game's own Online button is pressed (hle_lan_join.c online_gate): no game found, several found, the game not ready.
 * The host calls say() through nxlaunch.c (a thread of the shim attached for the call, as for the controller applet's screen, CtrlScreen.changed); the toast is shown on the UI thread.
 * The codes are the host's NOTICE_* values.
 */
final class LanNotice {
    private LanNotice() {}

    private static final Handler UI = new Handler(Looper.getMainLooper());
    private static volatile Context app;
    private static volatile String titleId = "";

    static void screen(android.app.Activity a) { app = a.getApplicationContext(); titleId = String.valueOf(a.getIntent().getStringExtra("title_id")); }

    /** From nxlaunch.c: 1 no game heard, 2 several heard and none picked, 3 the game cannot join yet, 4 the Online button joined a game (no message: its address is kept as the game joined last) */
    @SuppressWarnings("unused")
    static void say(int code) {
        Context c = app;
        if (c == null) return;
        if (code == 4) {   // the Online button's join: the same memory as a join from the Players tab (Prefs.lanJoin), which the next start passes as DM_COOP=join:<it> (LanPlay.lines)
            String last = Native.lanLast();
            if (last != null && !titleId.isEmpty()) Prefs.lanJoin(c, titleId, last);
            return;
        }
        String t = code == 1 ? "No LAN game found. Start an Offline Game on the other device first."
                : code == 2 ? "Several LAN games found. Pick one in the quick menu's Players tab."
                : "Can't join yet. Wait for the title menu to finish loading.";
        UI.post(() -> Toast.makeText(c, t, Toast.LENGTH_LONG).show());
    }
}
