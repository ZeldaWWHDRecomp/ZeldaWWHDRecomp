package org.wwhdrecomp.gamepad;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;

/** Mirrors runtime/src/remote_pad/protocol.h (the reference) and ios/WWHDGamePad/Protocol.swift: change them together.
 *  Unsigned wire values are held in Java's signed types with the same bits (u32 in int, u64 in long). */
final class Protocol {
    private Protocol() {}

    static final byte[] MAGIC = {'W', 'W', 'G', 'P'};
    static final int VERSION = 1;
    static final int DEFAULT_PORT = 26770;
    static final int HEADER_SIZE = 12;
    static final int INPUT_SIZE = 78;
    static final int VIDEO_HEADER_SIZE = HEADER_SIZE + 22;
    static final int AUDIO_HEADER_SIZE = HEADER_SIZE + 8;
    static final int MAX_NAME = 63;
    static final int MAX_DATAGRAM = 1400;
    static final int MAX_VIDEO_PAYLOAD = MAX_DATAGRAM - VIDEO_HEADER_SIZE;
    static final int MAX_AUDIO_FRAMES = (MAX_DATAGRAM - AUDIO_HEADER_SIZE) / 4;
    /** a frame of more pieces is refused: 2 MiB of AVCC, many times a 1280x720 keyframe */
    static final int MAX_VIDEO_PIECES = ((2 << 20) + MAX_VIDEO_PAYLOAD - 1) / MAX_VIDEO_PAYLOAD;

    static final int HELLO = 1, WELCOME = 2, INPUT = 3, BYE = 4, VIDEO = 5, KEYFRAME = 6, RUMBLE = 7, AUDIO = 8,
            PAIRING = 9, PAIR = 10, PAIRED = 11, PING = 12, PONG = 13, TEXT = 14, TEXT_INPUT = 15,
            BOOT_IMAGE = 16, BOOT_IMAGE_WANT = 17, CONTROLLER_INFO = 18;
    static final int WANTS_VIDEO = 1, WANTS_AUDIO = 2;  // a Hello's header flags
    static final long RUMBLE_STALE_NS = 250_000_000L;  // kRumbleStaleMs
    static final int ENTER_CODE = 1, WRONG_CODE = 2, NO_CODE = 3;  // protocol.h PairState

    // buttons by position (Xbox names: A is the bottom face button)
    static final int A = 1, B = 1 << 1, X = 1 << 2, Y = 1 << 3, LB = 1 << 4, RB = 1 << 5, L3 = 1 << 6, R3 = 1 << 7,
            MENU = 1 << 8, OPTIONS = 1 << 9, HOME = 1 << 10,
            D_UP = 1 << 11, D_DOWN = 1 << 12, D_LEFT = 1 << 13, D_RIGHT = 1 << 14, CAPTURE = 1 << 15;

    static final class Input {
        int seq;
        long timeNs;
        boolean controller;
        int buttons;
        float lx, ly, rx, ry;  // -1..1, +y = up
        float lt, rt;          // 0..1
        boolean touch;
        float tx, ty;          // 0..1 from the top left of the GamePad picture
        boolean motion;
        int quarterTurns;      // counter-clockwise from portrait: top to the left = 1
        long motionNs;
        final float[] gyro = new float[3];   // rad/s, natural phone axes
        final float[] accel = new float[3];  // m/s^2, specific force (+9.81 on z lying face up)
    }

    /** The attached controller (protocol.h kControllerInfo): faces are buttonA, B, X, Y. All empty: none. */
    static final class ControllerInfo {
        final String name, vendor, category;
        final String[] faces;

        ControllerInfo(String name, String vendor, String category, String... faces) {
            this.name = name; this.vendor = vendor; this.category = category; this.faces = faces;
        }
        @Override public boolean equals(Object o) {
            return o instanceof ControllerInfo c && name.equals(c.name) && vendor.equals(c.vendor)
                    && category.equals(c.category) && Arrays.equals(faces, c.faces);
        }
        @Override public int hashCode() { return name.hashCode(); }
    }

    record Welcome(int session, int nonce, String host) {}
    record PairingReply(int nonce, int state, int attempts) {}
    record Paired(int nonce, byte[] token) {}
    record Pong(int session, long phoneNs, long computerNs) {}
    /** One piece of an encoded frame (H.264, AVCC; protocol.h kVideo). frame: +1 per frame, wraps. */
    record VideoPiece(int session, int frame, int index, int count, boolean key, long timeNs, int width, int height,
                      byte[] payload) {}
    /** One game audio frame of the GamePad speaker (protocol.h kAudio), 48 kHz stereo. samples: interleaved left,
     *  right; null: silence. */
    record AudioPiece(int session, int seq, int frames, short[] samples) {}
    /** The GamePad motor's strength (protocol.h kRumble): level 0 (still) to 255 (full). */
    record Rumble(int session, int seq, int level) {}

    static byte[] hello(int nonce, String device, String controller, boolean video, boolean audio, byte[] id, byte[] token) {
        Writer w = new Writer(HELLO, 0, (video ? WANTS_VIDEO : 0) | (audio ? WANTS_AUDIO : 0));
        w.u32(nonce); w.name(device); w.name(controller);
        w.bytes16(id); w.bytes16(token);
        return w.bytes();
    }

    static byte[] pair(int nonce, byte[] id, int code) {
        Writer w = new Writer(PAIR, 0, 0);
        w.u32(nonce); w.bytes16(id); w.u32(code);
        return w.bytes();
    }

    static byte[] input(int session, Input i) {
        Writer w = new Writer(INPUT, session, 0);
        w.u8((i.controller ? 1 : 0) | (i.touch ? 2 : 0) | (i.motion ? 4 : 0));
        w.u8(i.quarterTurns & 3);
        w.u32(i.seq); w.u64(i.timeNs); w.u32(i.buttons);
        for (float v : new float[] {i.lx, i.ly, i.rx, i.ry}) w.u16(toI16(v));
        w.u16(toU16(i.lt)); w.u16(toU16(i.rt));
        w.u16(toU16(i.tx)); w.u16(toU16(i.ty));
        w.u64(i.motionNs);
        for (float v : i.gyro) w.u32(Float.floatToRawIntBits(v));
        for (float v : i.accel) w.u32(Float.floatToRawIntBits(v));
        return w.bytes();
    }

    static byte[] bye(int session) { return new Writer(BYE, session, 0).bytes(); }

    static byte[] keyframeRequest(int session) { return new Writer(KEYFRAME, session, 0).bytes(); }

    static byte[] ping(int session, long phoneNs) {
        Writer w = new Writer(PING, session, 0);
        w.u64(phoneNs);
        return w.bytes();
    }

    static byte[] controllerInfo(int session, ControllerInfo c) {
        Writer w = new Writer(CONTROLLER_INFO, session, 0);
        w.name(c.name); w.name(c.vendor); w.name(c.category);
        for (String f : c.faces) w.name(f);
        return w.bytes();
    }

    // each decoder: null for anything that is not that packet

    /** The version of anything that starts with our magic, else -1 (magic and version keep their place in any version) */
    static int version(byte[] b) {
        if (b.length < 6 || !Arrays.equals(b, 0, 4, MAGIC, 0, 4)) return -1;
        return new Reader(b, 4).u16();
    }

    /** The type of one of our packets (any value, known or not), else -1. */
    static int type(byte[] b) {
        return b.length >= HEADER_SIZE && version(b) == VERSION ? b[6] & 0xFF : -1;
    }

    static int session(byte[] b) { return new Reader(b, 8).u32(); }

    static Welcome welcome(byte[] b) {
        if (type(b) != WELCOME) return null;
        Reader r = new Reader(b, HEADER_SIZE);
        int nonce = r.u32();
        String host = r.name();
        return r.ok ? new Welcome(session(b), nonce, host) : null;
    }

    static PairingReply pairing(byte[] b) {
        if (type(b) != PAIRING) return null;
        Reader r = new Reader(b, HEADER_SIZE);
        int nonce = r.u32(), state = r.u8(), attempts = r.u8();
        return r.ok && state >= ENTER_CODE && state <= NO_CODE ? new PairingReply(nonce, state, attempts) : null;
    }

    static Paired paired(byte[] b) {
        if (type(b) != PAIRED) return null;
        Reader r = new Reader(b, HEADER_SIZE);
        int nonce = r.u32();
        byte[] token = r.bytes16();
        return r.ok ? new Paired(nonce, token) : null;
    }

    static Pong pong(byte[] b) {
        if (type(b) != PONG) return null;
        Reader r = new Reader(b, HEADER_SIZE);
        long phone = r.u64(), computer = r.u64();
        return r.ok ? new Pong(session(b), phone, computer) : null;
    }

    static VideoPiece video(byte[] b) {
        if (b.length < VIDEO_HEADER_SIZE || type(b) != VIDEO) return null;
        Reader r = new Reader(b, HEADER_SIZE);
        int frame = r.u32(), index = r.u16(), count = r.u16();
        boolean key = (r.u8() & 1) != 0;
        r.u8();
        long time = r.u64();
        int width = r.u16(), height = r.u16();
        if (!r.ok || count == 0 || index >= count || count > MAX_VIDEO_PIECES
                || b.length - VIDEO_HEADER_SIZE > MAX_VIDEO_PAYLOAD) return null;
        return new VideoPiece(session(b), frame, index, count, key, time, width, height,
                Arrays.copyOfRange(b, VIDEO_HEADER_SIZE, b.length));
    }

    static AudioPiece audio(byte[] b) {
        if (b.length < AUDIO_HEADER_SIZE || type(b) != AUDIO) return null;
        Reader r = new Reader(b, HEADER_SIZE);
        int seq = r.u32();
        boolean silent = (r.u8() & 1) != 0;
        r.u8();
        int frames = r.u16();
        if (frames > MAX_AUDIO_FRAMES) return null;
        if (silent) return new AudioPiece(session(b), seq, frames, null);
        if (b.length - AUDIO_HEADER_SIZE < frames * 4) return null;
        short[] samples = new short[frames * 2];
        ByteBuffer.wrap(b, AUDIO_HEADER_SIZE, frames * 4).order(ByteOrder.LITTLE_ENDIAN).asShortBuffer().get(samples);
        return new AudioPiece(session(b), seq, frames, samples);
    }

    static Rumble rumble(byte[] b) {
        if (type(b) != RUMBLE) return null;
        Reader r = new Reader(b, HEADER_SIZE);
        int seq = r.u32(), level = r.u8();
        return r.ok ? new Rumble(session(b), seq, level) : null;
    }

    /** -1..1 to int16 (NaN: 0), rounded half away from zero as the game's std::lround */
    static short toI16(float v) {
        if (!Float.isFinite(v)) return 0;
        return (short) roundHalfAway(Math.min(Math.max(v, -1f), 1f) * 32767f);
    }

    /** 0..1 to uint16 (NaN: 0), its bits in a short */
    static short toU16(float v) {
        if (!Float.isFinite(v)) return 0;
        return (short) roundHalfAway(Math.min(Math.max(v, 0f), 1f) * 65535f);
    }

    private static long roundHalfAway(float x) { return x < 0 ? -Math.round(-x) : Math.round(x); }

    static final class Writer {
        private final ByteArrayOutputStream out = new ByteArrayOutputStream();

        Writer(int type, int session, int flags) {
            out.writeBytes(MAGIC);
            u16(VERSION); u8(type); u8(flags); u32(session);
        }
        void u8(int v) { out.write(v); }
        void u16(int v) { u8(v); u8(v >> 8); }
        void u32(int v) { u16(v); u16(v >>> 16); }
        void u64(long v) { u32((int) v); u32((int) (v >>> 32)); }
        void bytes16(byte[] b) { out.writeBytes(Arrays.copyOf(b, 16)); }
        /** at most MAX_NAME bytes, never cut inside a UTF-8 sequence */
        void name(String s) {
            byte[] utf8 = s.getBytes(StandardCharsets.UTF_8);
            int n = Math.min(utf8.length, MAX_NAME);
            while (n > 0 && n < utf8.length && (utf8[n] & 0xC0) == 0x80) n--;
            u8(n);
            out.write(utf8, 0, n);
        }
        byte[] bytes() { return out.toByteArray(); }
    }

    static final class Reader {
        private final byte[] b;
        private int at;
        boolean ok = true;

        Reader(byte[] b, int at) { this.b = b; this.at = at; }
        int u8() {
            if (at >= b.length) { ok = false; return 0; }
            return b[at++] & 0xFF;
        }
        int u16() { int lo = u8(); return lo | u8() << 8; }
        int u32() { int lo = u16(); return lo | u16() << 16; }
        long u64() { long lo = u32() & 0xFFFFFFFFL; return lo | (long) u32() << 32; }
        byte[] bytes16() {
            if (at + 16 > b.length) { ok = false; return new byte[16]; }
            at += 16;
            return Arrays.copyOfRange(b, at - 16, at);
        }
        String name() {
            int n = u8();
            if (!ok || n > MAX_NAME || at + n > b.length) { ok = false; return ""; }
            at += n;
            return new String(b, at - n, n, StandardCharsets.UTF_8);
        }
    }
}
