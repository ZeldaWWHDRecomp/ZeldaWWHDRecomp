package org.wwhdrecomp.gamepad;

import android.content.SharedPreferences;
import java.security.SecureRandom;

/** This phone's pairing id and the tokens it got from games (runtime/src/remote_pad/pairing.h), by the
 *  address the game was reached by, as ios/WWHDGamePad/Pairing.swift. Kept as hex in SharedPreferences. */
final class Pairing {
    private Pairing() {}

    static byte[] phoneId(SharedPreferences prefs) {
        byte[] id = bytes(prefs.getString("phoneID", ""));
        if (id != null && id.length == 16) return id;
        id = new byte[16];
        new SecureRandom().nextBytes(id);
        prefs.edit().putString("phoneID", hex(id)).apply();
        return id;
    }

    static byte[] token(SharedPreferences prefs, String game) {
        byte[] t = bytes(prefs.getString("token." + game, ""));
        return t != null && t.length == 16 ? t : new byte[16];
    }

    static void save(SharedPreferences prefs, String game, byte[] token) {
        prefs.edit().putString("token." + game, hex(token)).apply();
    }

    /** the code typed so far: the 6 digits as a number, or -1 until they are all there */
    static int code(CharSequence typed) {
        String t = typed.toString().trim();
        return t.matches("[0-9]{6}") ? Integer.parseInt(t) : -1;
    }

    static String hex(byte[] b) {
        StringBuilder s = new StringBuilder();
        for (byte x : b) s.append(String.format("%02x", x & 0xFF));
        return s.toString();
    }

    static byte[] bytes(String s) {
        if (s == null || s.length() % 2 != 0) return null;
        byte[] out = new byte[s.length() / 2];
        for (int i = 0; i < out.length; i++) {
            int hi = Character.digit(s.charAt(2 * i), 16), lo = Character.digit(s.charAt(2 * i + 1), 16);
            if (hi < 0 || lo < 0) return null;
            out[i] = (byte) (hi << 4 | lo);
        }
        return out;
    }
}
