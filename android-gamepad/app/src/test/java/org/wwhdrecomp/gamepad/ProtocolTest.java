package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.junit.Test;

/** The phone's packets byte for byte as the game's encoder writes them (runtime/src/remote_pad/protocol.cpp).
 *  The hex literals are ios/WWHDGamePadTests/ProtocolTests.swift's, so Android and iOS agree; the constants are read
 *  from protocol.h itself. */
public final class ProtocolTest {
    static byte[] hex(String s) {
        byte[] out = new byte[s.length() / 2];
        for (int i = 0; i < out.length; i++) out[i] = (byte) Integer.parseInt(s.substring(2 * i, 2 * i + 2), 16);
        return out;
    }

    static byte[] seq(int first) {
        byte[] b = new byte[16];
        for (int i = 0; i < 16; i++) b[i] = (byte) (first + i);
        return b;
    }

    /** Gradle runs unit tests in the module directory */
    static String protocolH() throws Exception {
        return new String(Files.readAllBytes(Paths.get("../../runtime/src/remote_pad/protocol.h")), StandardCharsets.UTF_8);
    }

    static int constant(String h, String name) {
        Matcher m = Pattern.compile("constexpr \\w+ " + name + " = (\\d+);").matcher(h);
        assertTrue("no " + name + " in protocol.h", m.find());
        return Integer.parseInt(m.group(1));
    }

    /** one enum's values, by their Java names: kBootImageWant is BOOT_IMAGE_WANT, kDUp is D_UP */
    static Map<String, Integer> enumValues(String h, String name) {
        int at = h.indexOf("enum " + name + " :");
        assertTrue("no enum " + name + " in protocol.h", at >= 0);
        Matcher m = Pattern.compile("k(\\w+) = (1u << )?(\\d+)").matcher(h.substring(h.indexOf('{', at), h.indexOf('}', at)));
        Map<String, Integer> out = new LinkedHashMap<>();
        while (m.find()) {
            String java = m.group(1).replaceAll("(?<=[a-z])(?=[A-Z])|(?<=[A-Z])(?=[A-Z][a-z])", "_").toUpperCase(Locale.ROOT);
            int v = Integer.parseInt(m.group(3));
            out.put(java, m.group(2) != null ? 1 << v : v);
        }
        return out;
    }

    @Test public void constantsMatchProtocolH() throws Exception {
        String h = protocolH();
        assertEquals(constant(h, "kVersion"), Protocol.VERSION);
        assertEquals(constant(h, "kDefaultPort"), Protocol.DEFAULT_PORT);
        assertEquals(constant(h, "kHeaderSize"), Protocol.HEADER_SIZE);
        assertEquals(constant(h, "kMaxName"), Protocol.MAX_NAME);
        assertEquals(constant(h, "kMaxDatagram"), Protocol.MAX_DATAGRAM);
        int[] least = {18, 2, 3, 16};  // what each enum holds today: a parse that finds fewer has gone wrong
        String[] enums = {"Type", "HelloFlag", "PairState", "Button"};
        for (int e = 0; e < enums.length; e++) {
            Map<String, Integer> values = enumValues(h, enums[e]);
            assertTrue(enums[e] + " " + values, values.size() >= least[e]);
            for (Map.Entry<String, Integer> v : values.entrySet())
                assertEquals(enums[e] + " " + v.getKey(), (int) v.getValue(), Protocol.class.getDeclaredField(v.getKey()).getInt(null));
        }
        Matcher in = Pattern.compile("kInputSize = kHeaderSize((?: \\+ \\d+)+);").matcher(h);
        assertTrue("no kInputSize in protocol.h", in.find());
        int size = Protocol.HEADER_SIZE;
        for (String part : in.group(1).split("\\+")) if (!part.isBlank()) size += Integer.parseInt(part.trim());
        assertEquals(size, Protocol.INPUT_SIZE);
    }

    @Test public void hello() {
        assertArrayEquals(hex("575747500100010000000000040302010b54657374206950686f6e650c4261636b626f6e65204f6e650000000000000000000000000000000000000000000000000000000000000000"),
                Protocol.hello(0x01020304, "Test iPhone", "Backbone One", false, false, new byte[16], new byte[16]));
        // VideoTests.swift testPacketsMatchTheGame: the same Hello asking for the picture
        assertArrayEquals(hex("575747500100010100000000040302010b54657374206950686f6e650c4261636b626f6e65204f6e650000000000000000000000000000000000000000000000000000000000000000"),
                Protocol.hello(0x01020304, "Test iPhone", "Backbone One", true, false, new byte[16], new byte[16]));
    }

    @Test public void input() {
        Protocol.Input i = new Protocol.Input();
        i.seq = 7; i.timeNs = 0x0102030405060708L;
        i.controller = true; i.buttons = Protocol.A | Protocol.RB | Protocol.D_LEFT | Protocol.HOME;
        i.lx = -1; i.ly = 0.5f; i.rx = 0.25f; i.ry = 0; i.lt = 1; i.rt = 0.5f;
        i.touch = true; i.tx = 0.25f; i.ty = 0.75f;
        i.motion = true; i.quarterTurns = 1; i.motionNs = 123_456_789;
        i.gyro[0] = 1.5f; i.gyro[1] = -0.25f; i.gyro[2] = 3;
        i.accel[0] = 0; i.accel[1] = -9.80665f; i.accel[2] = 0.5f;
        byte[] bytes = Protocol.input(0xA1B2C3D4, i);
        assertEquals(Protocol.INPUT_SIZE, bytes.length);
        assertArrayEquals(hex("5757475001000300d4c3b2a10701070000000807060504030201212400000180004000200000ffff00800040ffbf15cd5b07000000000000c03f000080be00004040000000000ae81cc10000003f"),
                bytes);
    }

    @Test public void pairingPacketsMatchTheGame() {
        byte[] id = seq(0), token = seq(0xF0);
        assertArrayEquals(hex("57574750010001030000000001000000015000000102030405060708090a0b0c0d0e0ff0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"),
                Protocol.hello(1, "P", "", true, true, id, token));
        assertArrayEquals(hex("5757475001000a000000000004030201000102030405060708090a0b0c0d0e0f40e20100"),
                Protocol.pair(0x01020304, id, 123_456));
        Protocol.PairingReply p = Protocol.pairing(hex("575747500100090000000000040302010202"));
        assertEquals(new Protocol.PairingReply(0x01020304, Protocol.WRONG_CODE, 2), p);
        Protocol.Paired q = Protocol.paired(hex("5757475001000b000000000004030201f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"));
        assertEquals(0x01020304, q.nonce());
        assertArrayEquals(token, q.token());
        assertNull(Protocol.paired(hex("5757475001000b000000000004030201f0f1")));  // short
        assertNull(Protocol.pairing(hex("575747500100090000000000040302010402")));  // no such state
    }

    /** VideoTests.swift testPacketsMatchTheGame (its Hello is in hello()) */
    @Test public void videoPacketsMatchTheGame() {
        assertArrayEquals(hex("5757475001000600d4c3b2a1"), Protocol.keyframeRequest(0xA1B2C3D4));
        byte[] packet = hex("5757475001000500d4c3b2a14433221100000100010008070605040302015603e001000000026588");
        Protocol.VideoPiece v = Protocol.video(packet);
        assertEquals(0xA1B2C3D4, v.session());
        assertEquals(0x11223344, v.frame());
        assertEquals(0, v.index());
        assertEquals(1, v.count());
        assertTrue(v.key());
        assertEquals(0x0102030405060708L, v.timeNs());
        assertEquals(854, v.width());
        assertEquals(480, v.height());
        assertArrayEquals(new byte[] {0, 0, 0, 2, 0x65, (byte) 0x88}, v.payload());
        packet[16] = 1;  // index 1 of 1
        assertNull(Protocol.video(packet));
        packet[16] = 0;
        packet[18] = 0;  // 0 pieces
        assertNull(Protocol.video(packet));
        packet[18] = 1;
        assertNull(Protocol.video(Arrays.copyOf(packet, Protocol.VIDEO_HEADER_SIZE - 1)));
        // a frame that would take more than ~2 MiB to assemble: 65535 pieces, or pieces above the game's size
        assertEquals(1536, Protocol.MAX_VIDEO_PIECES);
        packet[18] = (byte) 0xFF; packet[19] = (byte) 0xFF;
        assertNull(Protocol.video(packet));
        packet[18] = 0x00; packet[19] = 0x06;  // 1536
        assertEquals(1536, Protocol.video(packet).count());
        packet[18] = 0x01; packet[19] = 0x06;
        assertNull(Protocol.video(packet));
        packet[18] = 1; packet[19] = 0;
        assertEquals(Protocol.MAX_VIDEO_PAYLOAD,
                Protocol.video(Arrays.copyOf(packet, Protocol.MAX_DATAGRAM)).payload().length);
        assertNull(Protocol.video(Arrays.copyOf(packet, Protocol.MAX_DATAGRAM + 1)));
        assertNull(Protocol.video(Protocol.bye(1)));
    }

    /** VideoTests.swift testRumblePacketMatchesTheGame: encode_rumble(0xA1B2C3D4, 77, 200) */
    @Test public void rumble() {
        assertEquals(new Protocol.Rumble(0xA1B2C3D4, 77, 200), Protocol.rumble(hex("5757475001000700d4c3b2a14d000000c8")));
        assertNull(Protocol.rumble(hex("5757475001000700d4c3b2a14d000000")));  // short
        assertNull(Protocol.rumble(Protocol.bye(1)));
    }

    @Test public void bye() {
        assertArrayEquals(hex("5757475001000400d4c3b2a1"), Protocol.bye(0xA1B2C3D4));
    }

    @Test public void pingAndPong() {
        assertArrayEquals(hex("5757475001000c00d4c3b2a10807060504030201"), Protocol.ping(0xA1B2C3D4, 0x0102030405060708L));
        byte[] pong = hex("5757475001000d00d4c3b2a108070605040302011817161514131211");
        assertEquals(new Protocol.Pong(0xA1B2C3D4, 0x0102030405060708L, 0x1112131415161718L), Protocol.pong(pong));
        assertNull(Protocol.pong(Arrays.copyOf(pong, pong.length - 1)));
        assertNull(Protocol.pong(Protocol.ping(1, 2)));
    }

    @Test public void controllerInfo() {
        Protocol.ControllerInfo info = new Protocol.ControllerInfo("Pad", "V", "C", "a.circle", "", "x", "y");
        assertArrayEquals(hex("575747500100120005000000035061640156014308612e636972636c650001780179"),
                Protocol.controllerInfo(5, info));
    }

    @Test public void welcome() {
        assertEquals(new Protocol.Welcome(0xA1B2C3D4, 0x01020304, "Test-Mac"),
                Protocol.welcome(hex("5757475001000200d4c3b2a10403020108546573742d4d6163")));
        assertNull(Protocol.welcome(hex("5757475001000200d4c3b2a1040302010854657374")));  // truncated name
        assertNull(Protocol.welcome(hex("5857475001000200d4c3b2a10403020108546573742d4d6163")));  // magic
        assertNull(Protocol.welcome(hex("5757475002000200d4c3b2a10403020108546573742d4d6163")));  // version
        assertNull(Protocol.welcome(Protocol.bye(1)));  // another type
    }

    @Test public void unknownTypesAreOursButIgnored() {
        assertEquals(200, Protocol.type(hex("575747500100c80000000000")));
        assertEquals(-1, Protocol.type(hex("5757475001000200")));  // short header
    }

    @Test public void anotherVersionIsSeenFromMagicAndVersionAlone() {
        assertEquals(2, Protocol.version(hex("575747500200")));
        assertEquals(0xFFFF, Protocol.version(hex("57574750ffff0200d4c3b2a1")));
        assertEquals(-1, Protocol.type(hex("5757475002000200d4c3b2a1")));
        assertEquals(-1, Protocol.version(hex("5857475002000200d4c3b2a1")));  // magic
        for (String cut : new String[] {"", "57", "57574750", "5757475002"}) assertEquals(-1, Protocol.version(hex(cut)));
    }

    @Test public void namesAreCutOnCharacterBoundaries() {
        String name = "a".repeat(62) + "\u00e9";  // 64 bytes
        assertEquals(62, Protocol.hello(1, name, "", false, false, new byte[16], new byte[16])[16]);
        String fits = "a".repeat(61) + "\u00e9";  // 63 bytes: whole
        assertEquals(63, Protocol.hello(1, fits, "", false, false, new byte[16], new byte[16])[16]);
    }

    @Test public void clamping() {
        assertEquals(32767, Protocol.toI16(7));
        assertEquals(-32767, Protocol.toI16(-7));
        assertEquals(0, Protocol.toI16(Float.NaN));
        assertEquals(0, Protocol.toI16(Float.POSITIVE_INFINITY));
        assertEquals(-16384, Protocol.toI16(-0.5f));  // half away from zero, as std::lround
        assertEquals(0, Protocol.toU16(-1));
        assertEquals(-1, Protocol.toU16(2));  // 65535
        assertEquals(0, Protocol.toU16(Float.NaN));
    }
}
