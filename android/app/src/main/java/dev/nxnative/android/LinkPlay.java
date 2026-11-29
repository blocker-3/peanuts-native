package dev.nxnative.android;

import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.text.InputType;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.Toast;

import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * Opt-in local wireless over an Eden-compatible room (dm/peanuts/coop_eden): join a room (Eden on a PC, or another phone that hosts one), or host one on this
 * phone. Applied at the next start, before the game's typed environment lines (which win).
 */
final class LinkPlay {
    private LinkPlay() {}
    static boolean has(String titleId) { Profile p = Profile.of(titleId); return p != null && p.linkPlay; }

    private static SharedPreferences p(Context c) { return Prefs.of(c); }
    private static String k(String key, String id) { return Prefs.gameKey("lp_" + key, id); }
    private static String get(Context c, String key, String id) { return p(c).getString(k(key, id), ""); }

    /** off, join or host; "visit" is an earlier build's join */
    static String mode(Context c, String id) {
        String m = get(c, "mode", id);
        return "visit".equals(m) || "join".equals(m) ? "join" : "host".equals(m) ? "host" : "off";
    }
    private static String addr(Context c, String id) { return LinkPlayConfig.migrateAddress(get(c, "addr", id)); }
    private static boolean internet(Context c, String id) { return p(c).getBoolean(k("internet", id), false); }

    static List<String> env(Context c, String id) {
        if (!has(id)) return Collections.emptyList();
        return LinkPlayConfig.env(mode(c, id), addr(c, id), internet(c, id), get(c, "port", id), get(c, "nick", id), get(c, "pass", id));
    }

    static String label(Context c, String id) {
        String m = mode(c, id);
        if ("off".equals(m)) return "Off";
        boolean ok = LinkPlayConfig.valid(m, addr(c, id), internet(c, id), get(c, "port", id), get(c, "nick", id), get(c, "pass", id));
        if ("host".equals(m)) return ok ? "Host a room" : "Host a room - needs setup";
        if (!ok) return "Join a room - needs setup";
        return internet(c, id) ? "Join a room - Internet / Tailscale" : "Join a room - same Wi-Fi";
    }

    static void dialog(MainActivity a, Game g, Runnable done) {
        String id = g.titleId, m = mode(a, id);
        new PadFocus.Builder(a).setTitle("Multiplayer")
                .setSingleChoiceItems(new String[] {"Off", "Join a room", "Host a room"}, "join".equals(m) ? 1 : "host".equals(m) ? 2 : 0, (x, w) -> {
                    x.dismiss();
                    if (w == 0) {
                        if (p(a).edit().putString(k("mode", id), "off").commit()) done.run();
                        else Toast.makeText(a, "Could not save Multiplayer settings.", Toast.LENGTH_LONG).show();
                    } else settings(a, g, w == 2, done);
                }).setNegativeButton("Cancel", null).show();
    }

    private static EditText field(Context c, String hint, String value, int type) {
        EditText e = new EditText(c);
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS | type);
        e.setSingleLine(true);
        e.setHint(hint);
        e.setText(value);
        return e;
    }

    /** This phone's IPv4 addresses on its networks (Wi-Fi, hotspot, VPN), for the others to join */
    private static String ownAddresses() {
        List<String> out = new ArrayList<>();
        try {
            for (NetworkInterface ni : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!ni.isUp() || ni.isLoopback()) continue;
                for (InetAddress ia : Collections.list(ni.getInetAddresses()))
                    if (ia instanceof Inet4Address && !ia.isLoopbackAddress()) out.add(ia.getHostAddress());
            }
        } catch (Exception ignored) {
            // no list: the hint says where to find the address instead
        }
        return String.join(", ", out);
    }

    private static void settings(MainActivity a, Game g, boolean host, Runnable done) {
        String id = g.titleId;
        LinearLayout box = new LinearLayout(a);
        box.setOrientation(LinearLayout.VERTICAL);
        EditText addr = null, port = null;
        CheckBox inet = null;
        if (host) {
            String own = ownAddresses();
            box.addView(Ui.small(a, "Other players connect to this phone"
                    + (own.isEmpty() ? " at its Wi-Fi address." : " at " + own + ".") + " In Eden, use Multiplayer > Direct Connect to Room. Keep your game open while they play."));
            port = field(a, "Port (empty: " + LinkPlayConfig.PORT + ")", get(a, "port", id), 0);
            port.setInputType(InputType.TYPE_CLASS_NUMBER);
            Ui.add(box, port, 8);
        } else {
            box.addView(Ui.small(a, "Enter the address of the PC or phone hosting the room. In Eden, the host uses Multiplayer > Create Room."));
            addr = field(a, "Host IPv4 address (optional :port, default " + LinkPlayConfig.PORT + ")", addr(a, id), 0);
            Ui.add(box, addr, 8);
            inet = new CheckBox(a);
            inet.setText("Internet / Tailscale");
            inet.setChecked(internet(a, id));
            Ui.add(box, inet, 8);
            box.addView(Ui.small(a, "Turn this on for an address outside your home network. Anyone on the way can read game traffic."));
        }
        EditText nick = field(a, "Nickname (4-20 letters, digits, spaces, . _ -)", get(a, "nick", id), 0);
        Ui.add(box, nick, 8);
        EditText pass = field(a, host ? "Room password (optional)" : "Room password (if the room has one)", get(a, "pass", id),
                InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
        Ui.add(box, pass, 8);
        box.addView(Ui.small(a, "Everyone needs the same game version. Your settings are kept when you turn Multiplayer off. "
                + "Changes take effect next time you start the game. Then pick local play in the game."));
        final EditText fAddr = addr, fPort = port;
        final CheckBox fInet = inet;
        if (fInet != null) fInet.setOnCheckedChangeListener((v, on) -> fAddr.setError(null));
        AlertDialog d = Ui.sheet(a, host ? "Host a room" : "Join a room", box).setPositiveButton("Save", null).setNegativeButton("Cancel", null).create();
        d.setOnShowListener(ignored -> d.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            SharedPreferences.Editor e = p(a).edit();
            if (host) {
                String error = LinkPlayConfig.portError(fPort.getText().toString());
                if (error != null) { fPort.setError(error); fPort.requestFocus(); return; }
                e.putString(k("port", id), LinkPlayConfig.port(fPort.getText().toString()));
            } else {
                String error = LinkPlayConfig.addressError(fAddr.getText().toString(), fInet.isChecked());
                if (error != null) { fAddr.setError(error); fAddr.requestFocus(); return; }
                e.putString(k("addr", id), LinkPlayConfig.address(fAddr.getText().toString())).putBoolean(k("internet", id), fInet.isChecked());
            }
            String nickError = LinkPlayConfig.nickError(nick.getText().toString());
            if (nickError != null) { nick.setError(nickError); nick.requestFocus(); return; }
            String passError = LinkPlayConfig.passwordError(pass.getText().toString());
            if (passError != null) { pass.setError(passError); pass.requestFocus(); return; }
            boolean saved = e.putString(k("nick", id), nick.getText().toString().trim()).putString(k("pass", id), pass.getText().toString())
                    .putString(k("mode", id), host ? "host" : "join").commit();
            if (!saved) { Toast.makeText(a, "Could not save Multiplayer settings.", Toast.LENGTH_LONG).show(); return; }
            d.dismiss();
            done.run();
        }));
        d.show();
    }
}
