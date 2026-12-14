package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;

import org.junit.Test;

public final class PictureViewTest {
    @Test public void letterboxed() {
        assertArrayEquals(new float[] {150.25f, 0, 1921.5f, 1080}, PictureView.fit(2222, 1080), 0.01f);
        assertArrayEquals(new float[] {0, 50.35f, 1600, 899.3f}, PictureView.fit(1600, 1000), 0.01f);
    }
}
