package dev.nxnative.android;

import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.List;

/**
 * Settings for the co-op module (dm/peanuts/coop_eden, an Eden-compatible multiplayer room), as its coop_env_node reads them: join a room at IPv4[:port],
 * or host one on this phone on [port]; a nickname and the room's password. No network I/O.
 */
final class LinkPlayConfig {
    private LinkPlayConfig() {}
    static final int PORT = 24872;   // Eden's default room port
    static final int OLD_PORT = 47600;   // the earlier module's, which earlier builds saved with every address
    static final int PASSWORD_MAX = 63;   // bytes (coop_node.pass)

    private static final class Address {
        final String endpoint;
        final long ip;
        Address(String endpoint, long ip) { this.endpoint = endpoint; this.ip = ip; }
    }

    private static int decimal(String s, int max) {
        if (s.isEmpty()) return -1;
        int n = 0;
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (c < '0' || c > '9') return -1;
            n = n * 10 + c - '0';
            if (n > max) return -1;
        }
        return n;
    }

    /** IPv4 or localhost, with an optional :port; the endpoint keeps the port only when one was given (the module's default is Eden's) */
    private static Address parseAddress(String value) {
        if (value == null) return null;
        String s = value.trim();
        int colon = s.indexOf(':');
        String host = colon < 0 ? s : s.substring(0, colon);
        int port = colon < 0 ? 0 : decimal(s.substring(colon + 1), 65535);
        if (colon >= 0 && port <= 0) return null;
        String suffix = port > 0 ? ":" + port : "";
        if ("localhost".equals(host)) return new Address("localhost" + suffix, 0x7f000001L);
        String[] parts = host.split("\\.", -1);
        if (parts.length != 4) return null;
        StringBuilder canonical = new StringBuilder();
        long ip = 0;
        for (int i = 0; i < parts.length; i++) {
            if (parts[i].length() > 3) return null;
            int octet = decimal(parts[i], 255);
            if (octet < 0) return null;
            ip = (ip << 8) | octet;
            if (i != 0) canonical.append('.');
            canonical.append(octet);
        }
        return new Address(canonical + suffix, ip);
    }

    static String address(String value) {
        Address a = parseAddress(value);
        return a == null ? null : a.endpoint;
    }

    /** A saved address from an earlier build: those appended the old module's port to every address, which is no Eden room's */
    static String migrateAddress(String saved) {
        if (saved == null) return "";
        String suffix = ":" + OLD_PORT;
        return saved.endsWith(suffix) ? saved.substring(0, saved.length() - suffix.length()) : saved;
    }

    /** Match the native module's address scopes, including its localhost spelling. Tailscale needs internet mode. */
    static String addressError(String value, boolean internet) {
        Address a = parseAddress(value);
        if (a == null) return "Enter an IPv4 address, optionally followed by :port (1-65535).";
        long ip = a.ip;
        if (ip == 0 || ip == 0xffffffffL || (ip >>> 28) == 14 || (ip >>> 24) == 0)
            return "Enter a host address, not an unspecified, broadcast or multicast address.";
        boolean lan = (ip >>> 24) == 127 || (ip >>> 24) == 10 || (ip >>> 20) == 0xac1
                || (ip >>> 16) == 0xc0a8 || (ip >>> 16) == 0xa9fe;
        return internet || lan ? null : "This is not a local network address: turn on Internet / Tailscale to join it.";
    }

    /** The port a hosted room listens on: empty means Eden's default */
    static String portError(String value) {
        String s = value == null ? "" : value.trim();
        return s.isEmpty() || decimal(s, 65535) > 0 ? null : "Enter a port from 1 to 65535, or leave it empty for " + PORT + ".";
    }

    static String port(String value) {
        String s = value == null ? "" : value.trim();
        return s.isEmpty() || decimal(s, 65535) <= 0 ? "" : String.valueOf(decimal(s, 65535));
    }

    /** Eden's nickname rule: 4 to 20 of A-Z a-z 0-9 space . _ -; empty lets the module make one up */
    static String nickError(String value) {
        String s = value == null ? "" : value.trim();
        if (s.isEmpty()) return null;
        if (s.length() < 4 || s.length() > 20) return "A nickname has 4 to 20 characters.";
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.' || c == '_' || c == '-'))
                return "A nickname uses only letters, digits, spaces and . _ -";
        }
        return null;
    }

    /** The room's password, as Eden compares it: exact, up to 63 bytes; empty is a room without one. No control characters (each setting is one line) */
    static String passwordError(String value) {
        String s = value == null ? "" : value;
        for (int i = 0; i < s.length(); i++) if (Character.isISOControl(s.charAt(i))) return "A password cannot contain control characters.";
        return s.getBytes(StandardCharsets.UTF_8).length > PASSWORD_MAX ? "A password has at most " + PASSWORD_MAX + " bytes." : null;
    }

    static boolean valid(String mode, String address, boolean internet, String port, String nick, String password) {
        if (nickError(nick) != null || passwordError(password) != null) return false;
        if ("join".equals(mode)) return addressError(address, internet) == null;
        if ("host".equals(mode)) return portError(port) == null;
        return false;
    }

    static final List<String> OFF = Arrays.asList("DM_COOP=off", "DM_COOP_INTERNET=0", "DM_COOP_ROOM=", "DM_COOP_NICK=");

    /** Off or invalid choices clear earlier global settings. The game's later typed environment lines can still override this choice. */
    static List<String> env(String mode, String address, boolean internet, String port, String nick, String password) {
        if (!valid(mode, address, internet, port, nick, password)) return OFF;
        String coop = "join".equals(mode) ? "join:" + address(address) : port(port).isEmpty() ? "host" : "host:" + port(port);
        return Arrays.asList("DM_COOP=" + coop, "DM_COOP_INTERNET=" + ("join".equals(mode) && internet ? "1" : "0"),
                "DM_COOP_ROOM=" + password, "DM_COOP_NICK=" + nick.trim());
    }
}
