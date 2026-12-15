package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import java.util.Arrays;
import org.junit.Test;

/** ios/WWHDGamePadTests/SpeakerTests.swift: audio packets as the game writes them (runtime/src/remote_pad/protocol.cpp)
 *  and the jitter buffer's rules. Samples come out as int16 here, not floats. */
public final class SpeakerTest {
    static final byte[] NONE = new byte[16];

    @Test public void packetsMatchTheGame() {
        assertArrayEquals(ProtocolTest.hex("575747500100010300000000010000000150000000000000000000000000000000000000000000000000000000000000000000"),
                Protocol.hello(1, "P", "", true, true, NONE, NONE));
        Protocol.AudioPiece a = Protocol.audio(ProtocolTest.hex("5757475001000800d4c3b2a109000000000002000100feff2c0170fe"));
        assertEquals(0xA1B2C3D4, a.session());
        assertEquals(9, a.seq());
        assertEquals(2, a.frames());
        assertArrayEquals(new short[] {1, -2, 300, -400}, a.samples());
        Protocol.AudioPiece s = Protocol.audio(ProtocolTest.hex("5757475001000800d4c3b2a10a00000001009000"));
        assertEquals(144, s.frames());
        assertNull(s.samples());
        assertNull(Protocol.audio(ProtocolTest.hex("5757475001000800d4c3b2a109000000000002000100feff2c01")));  // short
        // the game's kMaxAudioFrames: 345 frames, silent or not, and no more
        assertEquals(345, Protocol.audio(ProtocolTest.hex("5757475001000800d4c3b2a10a00000001005901")).frames());
        assertNull(Protocol.audio(ProtocolTest.hex("5757475001000800d4c3b2a10a00000001005a01")));
        assertNull(Protocol.audio(ProtocolTest.hex("5757475001000800d4c3b2a10a0000000100ffff")));
        assertNull(Protocol.audio(Protocol.bye(1)));
    }

    static Protocol.AudioPiece piece(int seq, Integer value) {
        short[] s = null;
        if (value != null) {
            s = new short[288];
            Arrays.fill(s, (short) (int) value);
        }
        return new Protocol.AudioPiece(1, seq, 144, s);
    }

    static Protocol.AudioPiece piece(int seq) { return piece(seq, 1000); }

    static short[] pull(JitterBuffer b, int n) {
        short[] out = new short[2 * n];
        Arrays.fill(out, (short) -1);
        b.pull(n, out);
        return out;
    }

    static boolean silent(short[] out) {
        for (short v : out) if (v != 0) return false;
        return true;
    }

    @Test public void fillsToTheTargetBeforePlaying() {
        JitterBuffer b = new JitterBuffer(480, 1440);
        b.push(piece(1));  // 144 frames: not enough yet
        assertTrue(silent(pull(b, 100)));
        assertFalse(b.playing());
        for (int s = 2; s <= 4; s++) b.push(piece(s));  // 576 frames
        short[] out = pull(b, 100);
        assertTrue(b.playing());
        assertEquals(1000, out[0]);
        assertEquals(476, b.buffered());
    }

    @Test public void runningOutFillsUpAgain() {
        JitterBuffer b = new JitterBuffer(288, 1440);
        b.push(piece(1));
        b.push(piece(2));
        pull(b, 288);
        assertTrue(b.playing());
        assertTrue(silent(pull(b, 10)));  // empty: silence, and wait for the target again
        assertFalse(b.playing());
        assertEquals(1, b.underruns);
        b.push(piece(3));
        assertTrue(silent(pull(b, 10)));  // 144 < 288: still filling
        b.push(piece(4));
        assertNotEquals(0, pull(b, 10)[0]);
    }

    @Test public void tooMuchIsDroppedToTheTarget() {
        JitterBuffer b = new JitterBuffer(288, 720);
        for (int s = 1; s <= 6; s++) b.push(piece(s));  // 864 > 720: down to 288
        assertEquals(288, b.buffered());
        assertEquals(576, b.dropped);
        assertEquals(1, b.trims);
        b.push(piece(7));
        b.trim();  // the output opening: what came meanwhile goes down to the target too
        assertEquals(288, b.buffered());
        b.trim();
        assertEquals(2, b.trims);
        assertEquals(288, b.buffered());
    }

    @Test public void silenceKeepsTimeAndOrderIsKept() {
        JitterBuffer b = new JitterBuffer(144, 1440);
        b.push(piece(1, null));
        b.push(piece(1));  // repeated: dropped
        b.push(piece(0));  // older: dropped
        assertEquals(144, b.buffered());
        assertTrue(silent(pull(b, 144)));
        b.push(piece(2, 16384));
        assertEquals(16384, pull(b, 1)[0]);
        b.reset();
        b.push(piece(1));  // a new session: any number is next
        assertEquals(144, b.buffered());
    }

    @Test public void sequenceNumbersWrap() {
        JitterBuffer b = new JitterBuffer(144, 1440);
        b.push(piece(0xFFFFFFFF));
        b.push(piece(0));  // after 2^32 - 1: next, not older
        assertEquals(288, b.buffered());
        b.push(piece(0xFFFFFFFE));
        assertEquals(288, b.buffered());
        b.reset();
        b.push(piece(0x7FFFFFFF));
        b.push(piece(0x80000000));  // past the signed limit: next
        assertEquals(288, b.buffered());
    }
}
