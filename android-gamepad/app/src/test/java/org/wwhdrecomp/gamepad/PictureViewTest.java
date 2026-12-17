package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public final class PictureViewTest {
    @Test public void letterboxedOrZoomed() {
        assertArrayEquals(new float[] {150.25f, 0, 1921.5f, 1080}, PictureView.fit(2222, 1080, false), 0.01f);
        assertArrayEquals(new float[] {77.94f, -40.65f, 2066.13f, 1161.29f}, PictureView.fit(2222, 1080, true), 0.01f);
        assertArrayEquals(new float[] {0, 50.35f, 1600, 899.3f}, PictureView.fit(1600, 1000, false), 0.01f);
        assertArrayEquals(new float[] {-60.22f, 16.51f, 1720.43f, 966.98f}, PictureView.fit(1600, 1000, true), 0.01f);
    }

    @Test public void zoomCutsAtMostALittleOfEachEdge() {
        float[][] screens = {{2316, 1080}, {2222, 1080}, {2560, 1080}, {1920, 1080}, {1600, 1000}, {1080, 2316}};
        for (float[] d : screens) {
            float[] in = PictureView.fit(d[0], d[1], true), box = PictureView.fit(d[0], d[1], false);
            String at = d[0] + " x " + d[1];
            assertTrue(at, in[2] >= box[2]);
            assertTrue(at, Math.max(0, -in[0]) / in[2] <= PictureView.CROP + 1e-5f);
            assertTrue(at, Math.max(0, -in[1]) / in[3] <= PictureView.CROP + 1e-5f);
        }
        float[] phone = PictureView.fit(2316, 1080, true);  // 19.5:9: as far as it may, still inside the width
        assertEquals(PictureView.CROP, -phone[1] / phone[3], 1e-5f);
        assertTrue(phone[0] > 0);
        float[] tv = PictureView.fit(1920, 1080, true);  // almost the picture's shape: filled, no bars
        assertTrue(tv[0] <= 0 && tv[1] <= 0);
    }
}
