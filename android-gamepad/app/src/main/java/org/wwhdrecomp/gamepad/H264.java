package org.wwhdrecomp.gamepad;

import java.io.ByteArrayOutputStream;
import java.util.ArrayList;
import java.util.List;

/** The game's H.264 frames (AVCC: each NAL unit after a 4-byte big-endian length; a keyframe starts with its
 *  SPS and PPS, protocol.h) in the form MediaCodec takes: Annex-B start codes, parameter sets apart. */
final class H264 {
    private H264() {}

    static final byte[] START = {0, 0, 0, 1};

    /** sps, pps: each with its start code (csd-0, csd-1), null when the frame has none; picture: the
     *  frame's other NAL units in Annex-B */
    record Access(byte[] sps, byte[] pps, byte[] picture) {}

    /** the NAL units, null when the lengths do not add up to the frame */
    static List<byte[]> nals(byte[] d) {
        List<byte[]> out = new ArrayList<>();
        int at = 0;
        while (at + 4 <= d.length) {
            long n = (d[at] & 0xFFL) << 24 | (d[at + 1] & 0xFF) << 16 | (d[at + 2] & 0xFF) << 8 | (d[at + 3] & 0xFF);
            at += 4;
            if (n <= 0 || n > d.length - at) return null;
            byte[] u = new byte[(int) n];
            System.arraycopy(d, at, u, 0, u.length);
            out.add(u);
            at += u.length;
        }
        return at == d.length ? out : null;
    }

    static Access split(byte[] avcc) {
        List<byte[]> units = nals(avcc);
        if (units == null) return null;
        byte[] sps = null, pps = null;
        ByteArrayOutputStream picture = new ByteArrayOutputStream(avcc.length);
        for (byte[] u : units) {
            switch (u[0] & 0x1F) {
                case 7 -> sps = annexB(u);
                case 8 -> pps = annexB(u);
                default -> { picture.writeBytes(START); picture.writeBytes(u); }
            }
        }
        return new Access(sps, pps, picture.toByteArray());
    }

    /** the decoder's input buffer for a picture of the game's u16 size: at least 1 MiB, at most the largest frame */
    static int maxInputSize(int width, int height) {
        return (int) Math.min(Protocol.MAX_VIDEO_PIECES * Protocol.MAX_VIDEO_PAYLOAD, Math.max(1 << 20, 2L * width * height));
    }

    private static byte[] annexB(byte[] unit) {
        byte[] b = new byte[START.length + unit.length];
        System.arraycopy(START, 0, b, 0, START.length);
        System.arraycopy(unit, 0, b, START.length, unit.length);
        return b;
    }
}
