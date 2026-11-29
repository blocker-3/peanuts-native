package dev.nxnative.android;

import java.util.Arrays;
import java.util.List;

/** The persisted choice to launch-environment boundary (the co-op module's DM_COOP settings). Values are synthetic, never private peers. */
public final class LinkPlayJvmTest {
    private static int checks;
    private static void equal(Object expected, Object actual) {
        checks++;
        if (!java.util.Objects.equals(expected, actual)) throw new AssertionError("expected " + expected + ", got " + actual);
    }
    private static void ok(boolean condition) {
        checks++;
        if (!condition) throw new AssertionError("condition failed");
    }
    public static void main(String[] args) {
        String[] fields = new String[28];
        Arrays.fill(fields, "");
        fields[0] = "0000000000000001"; fields[1] = "Test"; fields[2] = "0";
        equal(false, Profile.parse(String.join("\t", fields)).get(0).linkPlay);
        fields[27] = "1";
        equal(true, Profile.parse(String.join("\t", fields)).get(0).linkPlay);
        fields[27] = "0";
        equal(false, Profile.parse(String.join("\t", fields)).get(0).linkPlay);
        equal(false, Profile.parse(String.join("\t", Arrays.copyOf(fields, 27))).get(0).linkPlay);
        String[] tod = Arrays.copyOf(fields, 30);   // time_of_day is the 30th column (index 29); an older row without it means no row
        Arrays.fill(tod, 28, 30, "");
        equal(false, Profile.parse(String.join("\t", tod)).get(0).timeOfDay);
        tod[29] = "1";
        equal(true, Profile.parse(String.join("\t", tod)).get(0).timeOfDay);
        equal(false, Profile.parse(String.join("\t", Arrays.copyOf(fields, 29))).get(0).timeOfDay);
        List<String> off = LinkPlayConfig.OFF;
        equal(Arrays.asList("DM_COOP=off", "DM_COOP_INTERNET=0", "DM_COOP_ROOM=", "DM_COOP_NICK="), off);
        equal(off, LinkPlayConfig.env("off", "localhost", false, "", "", ""));
        equal(off, LinkPlayConfig.env("", "192.168.1.5", false, "", "", ""));
        // join: Eden's default port is the module's, so an address without one passes none
        equal(Arrays.asList("DM_COOP=join:localhost", "DM_COOP_INTERNET=0", "DM_COOP_ROOM=", "DM_COOP_NICK="),
                LinkPlayConfig.env("join", "localhost", false, "", "", ""));
        equal(Arrays.asList("DM_COOP=join:203.0.113.8:65535", "DM_COOP_INTERNET=1", "DM_COOP_ROOM=pa ss=word", "DM_COOP_NICK=Test Player"),
                LinkPlayConfig.env("join", " 203.000.113.008:65535 ", true, "", " Test Player ", "pa ss=word"));
        equal("localhost:1", LinkPlayConfig.address("localhost:00001"));
        equal("127.0.0.1", LinkPlayConfig.address("127.0.0.1"));
        equal("192.168.1.5:24872", LinkPlayConfig.address("192.168.1.5:24872"));
        // an earlier build saved the old module's port with every address
        equal("192.168.1.5", LinkPlayConfig.migrateAddress("192.168.1.5:47600"));
        equal("192.168.1.5:5000", LinkPlayConfig.migrateAddress("192.168.1.5:5000"));
        equal("", LinkPlayConfig.migrateAddress(null));
        for (String invalid : new String[] {"", "localhost:0", "localhost:65536", "localhost:", "localhost:1:2", "localhost:-1",
                "host.example", "::1", "256.0.0.1", "127.0.0", "127.0..1", "127.0.0.0001", "127.0.0.1\nDM_COOP=auto",
                "127.0.0.1:1\nDM_COOP=auto"}) {
            ok(LinkPlayConfig.addressError(invalid, true) != null);
            equal(off, LinkPlayConfig.env("join", invalid, true, "", "", ""));
        }
        for (String invalid : new String[] {"0.0.0.0", "0.1.2.3", "255.255.255.255", "224.0.0.1", "239.255.255.254"})
            ok(LinkPlayConfig.addressError(invalid, true) != null);
        for (String local : new String[] {"127.0.0.1", "10.0.0.1", "172.16.0.1", "172.31.255.254", "192.168.1.1", "169.254.1.1"})
            equal(null, LinkPlayConfig.addressError(local, false));
        for (String outside : new String[] {"172.15.255.254", "172.32.0.1", "100.64.0.1", "100.127.255.254", "203.0.113.8"}) {
            ok(LinkPlayConfig.addressError(outside, false) != null);
            equal(null, LinkPlayConfig.addressError(outside, true));
        }
        equal(off, LinkPlayConfig.env("join", "203.0.113.8", false, "", "", ""));
        // host: on Eden's port unless one is given; never internet (the module reads it only for joining)
        equal(Arrays.asList("DM_COOP=host", "DM_COOP_INTERNET=0", "DM_COOP_ROOM=", "DM_COOP_NICK=Host1"),
                LinkPlayConfig.env("host", "", true, "", "Host1", ""));
        equal(Arrays.asList("DM_COOP=host:5000", "DM_COOP_INTERNET=0", "DM_COOP_ROOM=x", "DM_COOP_NICK="),
                LinkPlayConfig.env("host", "not used", false, " 05000 ", "", "x"));
        for (String bad : new String[] {"0", "65536", "-1", "12a", "1 2"}) {
            ok(LinkPlayConfig.portError(bad) != null);
            equal(off, LinkPlayConfig.env("host", "", false, bad, "", ""));
        }
        equal(null, LinkPlayConfig.portError(""));
        // nicknames: Eden's rule; empty lets the module make one up
        for (String nick : new String[] {"", "Abcd", "a.b_c-d e", "12345678901234567890"}) equal(null, LinkPlayConfig.nickError(nick));
        for (String nick : new String[] {"abc", "123456789012345678901", "bad!", "\u00e9t\u00e9s", "tab\tname"}) {
            ok(LinkPlayConfig.nickError(nick) != null);
            equal(off, LinkPlayConfig.env("join", "192.168.1.5", false, "", nick, ""));
        }
        // passwords: exact, at most 63 bytes, no control characters (each setting is one environment line)
        String p63 = String.join("", java.util.Collections.nCopies(63, "p"));
        equal(null, LinkPlayConfig.passwordError(p63));
        ok(LinkPlayConfig.passwordError(p63 + "p") != null);
        ok(LinkPlayConfig.passwordError(String.join("", java.util.Collections.nCopies(32, "\u00e9"))) != null);   // 64 bytes in UTF-8
        for (String bad : new String[] {"a\nDM_COOP=host", "a\0", "\r"}) {
            ok(LinkPlayConfig.passwordError(bad) != null);
            equal(off, LinkPlayConfig.env("join", "192.168.1.5", false, "", "", bad));
        }
        System.out.println(checks + " Multiplayer (Link Play) configuration checks passed");
    }
}
