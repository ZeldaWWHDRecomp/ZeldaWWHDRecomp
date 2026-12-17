package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;

import java.util.List;
import org.junit.Test;

/** The first cases are VideoTests.swift testNalUnits. */
public final class H264Test {
    @Test public void nalUnits() {
        List<byte[]> units = H264.nals(new byte[] {0, 0, 0, 2, 7, 8, 0, 0, 0, 1, 5});
        assertEquals(2, units.size());
        assertArrayEquals(new byte[] {7, 8}, units.get(0));
        assertArrayEquals(new byte[] {5}, units.get(1));
        assertNull(H264.nals(new byte[] {0, 0, 0, 9, 1}));  // longer than the frame
        assertNull(H264.nals(new byte[] {0, 0, 0, 0}));     // empty unit
        assertNull(H264.nals(new byte[] {0, 0, 0, 1, 5, 0}));  // a stray byte after the last unit
        assertNull(H264.nals(new byte[] {(byte) 0x80, 0, 0, 1, 5}));  // a length past 2 GiB
    }

    @Test public void keyframeGivesItsParameterSetsApart() {
        byte[] avcc = {0, 0, 0, 3, 0x67, 0x42, 0x1f, 0, 0, 0, 2, 0x68, (byte) 0xce, 0, 0, 0, 2, 0x65, (byte) 0x88,
                       0, 0, 0, 1, 0x06};
        H264.Access a = H264.split(avcc);
        assertArrayEquals(new byte[] {0, 0, 0, 1, 0x67, 0x42, 0x1f}, a.sps());
        assertArrayEquals(new byte[] {0, 0, 0, 1, 0x68, (byte) 0xce}, a.pps());
        assertArrayEquals(new byte[] {0, 0, 0, 1, 0x65, (byte) 0x88, 0, 0, 0, 1, 0x06}, a.picture());
    }

    @Test public void otherFramesHaveNoParameterSets() {
        // the payload of VideoTests.swift's reference video packet
        H264.Access a = H264.split(new byte[] {0, 0, 0, 2, 0x65, (byte) 0x88});
        assertNull(a.sps());
        assertNull(a.pps());
        assertArrayEquals(new byte[] {0, 0, 0, 1, 0x65, (byte) 0x88}, a.picture());
        assertNull(H264.split(new byte[] {0, 0, 1}));
    }

    @Test public void inputSizeIsBoundedForAnySizeTheGameClaims() {
        int largest = Protocol.MAX_VIDEO_PIECES * Protocol.MAX_VIDEO_PAYLOAD;
        assertEquals(1 << 20, H264.maxInputSize(854, 480));
        assertEquals(2 * 1024 * 768, H264.maxInputSize(1024, 768));
        assertEquals(largest, H264.maxInputSize(1920, 1080));
        assertEquals(largest, H264.maxInputSize(65535, 65535));  // 2 * w * h past 2^31 in int math
        assertEquals(1 << 20, H264.maxInputSize(0, 65535));
    }
}
