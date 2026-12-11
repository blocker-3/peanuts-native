package dev.nxnative.android;

import android.app.Activity;
import android.content.Context;
import android.widget.Toast;

import java.util.Collections;
import java.util.List;

/**
 * LAN play (Minecraft Dungeons; the game option LAN play, dm/host/hle_lan_join.c): what the launcher does for it. Its place in the quick menu is upstream's Players tab
 * (dev.peanuts.ingame.PlayersTab, which takes this as its {@link dev.peanuts.ingame.PlayersTab.Lan}): the hosts heard, the game joined last and a field for an address.
 * The address is the one DM_COOP=join:<IPv4>[:port] takes, the setting Link Play and Peanuts Local use: the game joined last is passed at the start as that line ({@link #lines}), and the
 * host reads it as the host this run prefers; a join while the game runs goes through Native.lanJoin. The co-op module itself stays off with LAN play (hle_coop.c).
 */
final class LanPlay implements dev.peanuts.ingame.PlayersTab.Lan {
    private static final String JOIN_FAIL = "Can't join yet. Wait for the title menu to finish loading.";

    private final Activity act;
    private final String titleId;
    private final Runnable close;

    LanPlay(Activity a, Runnable close) {
        this.act = a;
        this.titleId = String.valueOf(a.getIntent().getStringExtra("title_id"));
        this.close = close;
    }

    /** Whether the run has LAN play on (the host answers its address then) */
    static boolean on() { return Native.lanInfo() != null; }

    @Override public String info() { return Native.lanInfo(); }
    @Override public String last() { return Prefs.lanJoin(act, titleId); }
    @Override public void join(String address) { close.run(); join(act, address); }

    /**
     * The start's DM_COOP lines for LAN play: the game joined last as DM_COOP=join:<it>, written by LinkPlayConfig as it writes Link Play's, when the game's option LAN play is on and
     * Link Play has no lines of its own. A line the player typed (env.txt, the game's extra environment) comes later and wins, as for Link Play
     */
    static List<String> lines(Context c, String titleId, List<String> linkPlay) {
        if (!linkPlay.isEmpty() || !Prefs.gameOption(c, titleId, "DM_LAN")) return Collections.emptyList();
        String last = Prefs.lanJoin(c, titleId);
        return last.isEmpty() || !LinkPlayConfig.valid(last, false, "") ? Collections.emptyList() : LinkPlayConfig.env(true, last, false, "");
    }

    /** The host part of "<ip>[:port]": the game's port is the host's own (7777), so only the address is kept as the game joined last */
    static String ipOnly(String a) { int i = a.indexOf(':'); return i < 0 ? a : a.substring(0, i); }

    /** Asks the host to join "<ip>[:port]" and says how it went: not an address of this network, the game not ready, or no game at that address within about 10 seconds. The address is kept as the game joined last only once a game there answered */
    static void join(Activity act, String a) {
        Context c = act.getApplicationContext();
        android.os.Handler ui = new android.os.Handler(android.os.Looper.getMainLooper());
        String ip = ipOnly(a);
        int r = Native.lanJoin(a);
        if (r == -1) { Toast.makeText(c, "Check the address. It must be on your Wi-Fi.", Toast.LENGTH_LONG).show(); return; }
        if (r != 1) { Toast.makeText(c, JOIN_FAIL, Toast.LENGTH_LONG).show(); return; }
        Toast.makeText(c, "Joining " + ip + "\u2026", Toast.LENGTH_SHORT).show();
        int[] tries = {0};
        Runnable look = new Runnable() {
            @Override public void run() {
                int st = Native.lanJoinState();
                if (st == 4) { Prefs.lanJoin(act, String.valueOf(act.getIntent().getStringExtra("title_id")), ip); return; }   // the game answered: the one joined last from now on
                if (st == 5) { Toast.makeText(c, "No game answered at " + ip + ".", Toast.LENGTH_LONG).show(); return; }
                if (st == 3 || ++tries[0] > 30) { Toast.makeText(c, JOIN_FAIL, Toast.LENGTH_LONG).show(); return; }
                ui.postDelayed(this, 500);
            }
        };
        ui.postDelayed(look, 500);
    }
}
