package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

/** ios/WWHDGamePadTests/VideoTests.swift's FrameAssembler cases, case for case. */
public final class FrameAssemblerTest {
    static Protocol.VideoPiece piece(int frame, int index, int count, boolean key, int... bytes) {
        byte[] b = new byte[bytes.length == 0 ? 1 : bytes.length];
        if (bytes.length == 0) b[0] = 1;
        for (int i = 0; i < bytes.length; i++) b[i] = (byte) bytes[i];
        return new Protocol.VideoPiece(1, frame, index, count, key, 0, 854, 480, b);
    }

    static Protocol.VideoPiece piece(int frame, int index, int count, int... bytes) {
        return piece(frame, index, count, false, bytes);
    }

    @Test public void framesInOrder() {
        FrameAssembler a = new FrameAssembler();
        assertNull(a.add(piece(1, 0, 2, true, 1, 2)).frame());
        FrameAssembler.Frame f = a.add(piece(1, 1, 2, true, 3)).frame();
        assertArrayEquals(new byte[] {1, 2, 3}, f.data());
        assertTrue(f.key());
        assertArrayEquals(new byte[] {9}, a.add(piece(2, 0, 1, 9)).frame().data());
        // pieces may come out of order within a frame
        assertNull(a.add(piece(3, 1, 2, 5)).frame());
        assertArrayEquals(new byte[] {4, 5}, a.add(piece(3, 0, 2, 4)).frame().data());
        // a repeated piece of a shown frame is ignored
        assertNull(a.add(piece(3, 0, 2, 4)).frame());
    }

    @Test public void duplicatePieceWithinAFrameIsIgnored() {
        FrameAssembler a = new FrameAssembler();
        assertNull(a.add(piece(1, 0, 2, true, 1)).frame());
        FrameAssembler.Result r = a.add(piece(1, 0, 2, true, 7));
        assertNull(r.frame());
        assertFalse(r.needKey());
        assertArrayEquals(new byte[] {1, 2}, a.add(piece(1, 1, 2, true, 2)).frame().data());
    }

    @Test public void firstFrameMustBeAKeyframe() {
        FrameAssembler a = new FrameAssembler();
        FrameAssembler.Result r = a.add(piece(5, 0, 1));
        assertNull(r.frame());
        assertTrue(r.needKey());
        assertNotNull(a.add(piece(6, 0, 1, true)).frame());
        assertNotNull(a.add(piece(7, 0, 1)).frame());
    }

    @Test public void lossDropsFramesUntilTheNextKeyframe() {
        FrameAssembler a = new FrameAssembler();
        assertNotNull(a.add(piece(1, 0, 1, true)).frame());
        // frame 2 loses its second piece: frame 3's first piece gives it up and asks for a keyframe
        assertNull(a.add(piece(2, 0, 2)).frame());
        FrameAssembler.Result r = a.add(piece(3, 0, 1));
        assertTrue(r.needKey());
        assertNull(r.frame());
        assertTrue(a.broken);
        // frame 2's late piece changes nothing
        assertNull(a.add(piece(2, 1, 2)).frame());
        assertNull(a.add(piece(4, 0, 1)).frame());
        assertNotNull(a.add(piece(5, 0, 1, true)).frame());
        assertFalse(a.broken);
        assertNotNull(a.add(piece(6, 0, 1)).frame());
    }

    @Test public void wholeFramesMissed() {
        FrameAssembler a = new FrameAssembler();
        assertNotNull(a.add(piece(1, 0, 1, true)).frame());
        FrameAssembler.Result r = a.add(piece(4, 0, 1));  // frames 2 and 3 never arrived
        assertTrue(r.needKey());
        assertNull(r.frame());
        assertNotNull(a.add(piece(5, 0, 1, true)).frame());
    }

    @Test public void frameNumbersWrap() {
        FrameAssembler a = new FrameAssembler();
        assertNotNull(a.add(piece(0xFFFFFFFF, 0, 1, true)).frame());
        assertNotNull(a.add(piece(0, 0, 1)).frame());
        // across the wrap, the frame before is still older
        assertNull(a.add(piece(0xFFFFFFFF, 0, 1, true)).frame());
        // and across Java's sign change
        FrameAssembler b = new FrameAssembler();
        assertNotNull(b.add(piece(Integer.MAX_VALUE, 0, 1, true)).frame());
        assertNull(b.add(piece(Integer.MIN_VALUE, 1, 2)).frame());
        assertNull(b.add(piece(Integer.MAX_VALUE, 0, 2, true)).frame());  // late: dropped, not a new frame
        assertNotNull(b.add(piece(Integer.MIN_VALUE, 0, 2)).frame());
    }

    @Test public void keyframeRequestsAtMostEvery250Ms() {
        FrameAssembler a = new FrameAssembler();
        long t = -5_000_000_000L;  // System.nanoTime() may be negative
        assertTrue(a.keyRequestDue(t));
        assertFalse(a.keyRequestDue(t + 249_000_000L));
        assertTrue(a.keyRequestDue(t + 250_000_000L));
        assertFalse(a.keyRequestDue(t + 300_000_000L));
    }
}
