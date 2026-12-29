package org.wwhdrecomp.wwhd;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;
import org.wwhdrecomp.gamepad.PictureView;

/** W, H, DP: a Galaxy S23's 2222 x 1080 view at 2.625 px per dp. */
public final class PadControlsTest {
    static final int W = 2222, H = 1080;
    static final float DP = 2.625f;

    static PadControls laidOut() {
        PadControls p = new PadControls();
        p.layout(W, H, DP, 0, 0, 0, 0);
        return p;
    }
    static float halfW(PadControls p, int c) { return p.radius(c) * (PadControls.kind(c) == PadControls.KIND_SHOULDER ? PadControls.WIDE : 1); }
    static float halfH(PadControls p, int c) { return p.radius(c) * (PadControls.kind(c) == PadControls.KIND_SHOULDER ? PadControls.TALL : 1); }

    static boolean apart(PadControls p, int c, int o) {
        boolean round = PadControls.kind(c) != PadControls.KIND_SHOULDER && PadControls.kind(o) != PadControls.KIND_SHOULDER;
        if (round) return Math.hypot(p.x(c) - p.x(o), p.y(c) - p.y(o)) >= p.radius(c) + p.radius(o);
        return Math.abs(p.x(c) - p.x(o)) >= halfW(p, c) + halfW(p, o) || Math.abs(p.y(c) - p.y(o)) >= halfH(p, c) + halfH(p, o);
    }

    @Test public void middleStaysClear() {
        PadControls p = laidOut();
        for (int c = 0; c < PadControls.COUNT; c++) {
            boolean leftBar = p.x(c) + halfW(p, c) <= 0.15f * W, rightBar = p.x(c) - halfW(p, c) >= 0.85f * W;
            assertTrue(PadControls.LABELS[c] + " outside the middle 70 %", leftBar || rightBar);
        }
    }

    @Test public void arrangedAsOnAGamePad() {
        PadControls p = laidOut();
        assertTrue(p.x(PadControls.LEFT_STICK) < W / 2f && p.y(PadControls.LEFT_STICK) < p.y(PadControls.UP));
        assertTrue(p.x(PadControls.RIGHT_STICK) > W / 2f && p.y(PadControls.RIGHT_STICK) > p.y(PadControls.B));
        assertTrue(p.y(PadControls.L) < p.y(PadControls.ZL) && p.y(PadControls.ZL) < p.y(PadControls.LEFT_STICK));
        assertTrue(p.y(PadControls.R) < p.y(PadControls.ZR) && p.y(PadControls.ZR) < p.y(PadControls.X));
        assertTrue(p.x(PadControls.MINUS) < W / 2f && p.x(PadControls.PLUS) > W / 2f);
        assertEquals(p.y(PadControls.LEFT), p.y(PadControls.RIGHT), 0.01f);
        assertEquals(p.x(PadControls.UP), p.x(PadControls.DOWN), 0.01f);
        assertEquals(p.x(PadControls.UP) - p.x(PadControls.LEFT), (p.y(PadControls.DOWN) - p.y(PadControls.UP)) / 2, 0.5f);
        assertEquals(0.055f * H, p.radius(PadControls.A), 0.01f);
        assertEquals(0.13f * H, p.radius(PadControls.LEFT_STICK), 0.01f);
        for (int c = 0; c < PadControls.COUNT; c++) {
            assertTrue(PadControls.LABELS[c], p.x(c) - halfW(p, c) >= 0 && p.x(c) + halfW(p, c) <= W);
            assertTrue(PadControls.LABELS[c], p.y(c) - halfH(p, c) >= 0 && p.y(c) + halfH(p, c) <= H);
            for (int o = c + 1; o < PadControls.COUNT; o++)
                assertTrue(PadControls.LABELS[c] + " on " + PadControls.LABELS[o], apart(p, c, o));
        }
    }

    @Test public void touchAreasAreLargerThanTheShapes() {
        PadControls p = laidOut();
        for (int c = 0; c < PadControls.COUNT; c++) assertEquals(PadControls.LABELS[c], c, p.hit(p.x(c), p.y(c)));
        // faces and shoulders reach 60 dp across, d-pad arms 48 dp
        assertEquals(PadControls.A, p.hit(p.x(PadControls.A) + 30 * DP - 1, p.y(PadControls.A)));
        assertEquals(-1, p.hit(p.x(PadControls.A) + 30 * DP + 2, p.y(PadControls.A)));
        assertEquals(PadControls.L, p.hit(p.x(PadControls.L), p.y(PadControls.L) - 30 * DP + 1));
        assertEquals(PadControls.LEFT, p.hit(p.x(PadControls.LEFT) - 24 * DP + 1, p.y(PadControls.LEFT)));
        assertTrue(30 * DP > p.radius(PadControls.A) * 1.3f);
        float mx = (p.x(PadControls.A) + p.x(PadControls.X)) / 2, my = (p.y(PadControls.A) + p.y(PadControls.X)) / 2;
        assertEquals(PadControls.A, p.hit(mx + 2, my + 2));
        assertEquals(PadControls.X, p.hit(mx - 2, my - 2));
        assertEquals(-1, p.hit(W / 2f, H / 2f));
    }

    @Test public void sticksAndFingers() {
        PadControls p = laidOut();
        float x = p.x(PadControls.LEFT_STICK), y = p.y(PadControls.LEFT_STICK), r = p.radius(PadControls.LEFT_STICK);
        assertEquals(PadControls.LEFT_STICK, p.press(1, x + r / 2, y));
        assertEquals(0.5f, p.stickX(PadControls.LEFT_STICK), 1e-4f);
        assertNotEquals(PadControls.LEFT_STICK, p.press(2, x, y));
        p.move(1, x, y - 3 * r);
        assertEquals(-1, p.stickY(PadControls.LEFT_STICK), 1e-4f);
        assertEquals(PadControls.B, p.press(3, p.x(PadControls.B), p.y(PadControls.B)));
        assertTrue(p.pressed(PadControls.B) && p.pressed(PadControls.LEFT_STICK));
        p.lift(1);
        assertEquals(0, p.stickY(PadControls.LEFT_STICK), 0);
        assertTrue(!p.pressed(PadControls.LEFT_STICK) && p.pressed(PadControls.B));
        p.releaseAll();
        assertTrue(!p.pressed(PadControls.B));
    }

    @Test public void staysOffTheGestureEdges() {
        PadControls p = new PadControls();
        p.layout(W, H, DP, 120, 30, 140, 90);
        PadControls free = laidOut();
        assertEquals(free.x(PadControls.A) - free.x(PadControls.Y), p.x(PadControls.A) - p.x(PadControls.Y), 0.01f);
        assertEquals(free.y(PadControls.B) - free.y(PadControls.X), p.y(PadControls.B) - p.y(PadControls.X), 0.01f);
        for (int c = 0; c < PadControls.COUNT; c++) {
            for (int o = c + 1; o < PadControls.COUNT; o++)
                assertTrue(PadControls.LABELS[c] + " on " + PadControls.LABELS[o], apart(p, c, o));
            assertTrue(PadControls.LABELS[c], p.x(c) - halfW(p, c) >= 120 - 0.01f && p.x(c) + halfW(p, c) <= W - 140 + 0.01f);
            assertTrue(PadControls.LABELS[c], p.y(c) - halfH(p, c) >= 30 - 0.01f && p.y(c) + halfH(p, c) <= H - 90 + 0.01f);
        }
    }

    /** the drawn controls' distance from the view's left and right edges */
    static float[] margins(PadControls p, int w) {
        float left = w, right = w;
        for (int c = 0; c < PadControls.COUNT; c++) {
            left = Math.min(left, p.x(c) - halfW(p, c));
            right = Math.min(right, w - p.x(c) - halfW(p, c));
        }
        return new float[] {left, right};
    }

    /** w, h, dp and the edges no control may cover (left, top, right, bottom). The first is measured: a Galaxy S23
     *  Ultra with 3-button navigation (camera cutout band left, hidden status and navigation bars' mandatory gesture
     *  edges top and right); the others are typical: it with gesture navigation, a 20:9 phone, a 16:10 tablet. */
    static final float[][] SCREENS = {{2316, 1080, 2.625f, 94, 79, 126, 0}, {2316, 1080, 2.625f, 94, 0, 0, 63},
        {2400, 1080, 2.625f, 80, 70, 126, 0}, {2560, 1600, 2, 0, 48, 0, 96}};

    static PadControls on(float[] d) {
        PadControls p = new PadControls();
        p.layout((int) d[0], (int) d[1], d[2], d[3], d[4], d[5], d[6]);
        return p;
    }

    /** whether a control's drawn shape (its bounding box) covers any of the area {left, top, right, bottom}, given
     *  as fractions of the 854 x 480 picture laid out in the screen's w x h, letterboxed or zoomed in */
    static boolean covers(PadControls p, int c, float w, float h, boolean zoom, float[] area) {
        float[] f = PictureView.fit(w, h, zoom);
        float px = f[0], py = f[1], pw = f[2], ph = f[3];
        return p.x(c) + halfW(p, c) > px + area[0] * pw && p.x(c) - halfW(p, c) < px + area[2] * pw
            && p.y(c) + halfH(p, c) > py + area[1] * ph && p.y(c) - halfH(p, c) < py + area[3] * ph;
    }

    // measured on the item screen: the A and "B Back" prompts, and the bottom-right item slot, whose frame narrows
    // below its top edge
    static final float[] PROMPT_CORNER = {.86f, 0, 1, .18f};
    static final float[][] ITEM_SLOT = {{.79f, .63f, .917f, .76f}, {.79f, .63f, .91f, .93f}};

    @Test public void keepsTheGamesPromptsAndItemSlotClear() {
        for (int i = 0; i < 3; i++) {  // the phones: wider than the picture, so it is letterboxed into side bars
            float[] d = SCREENS[i];
            PadControls p = on(d);
            for (int c = 0; c < PadControls.COUNT; c++) {
                String at = "screen " + i + ": " + PadControls.LABELS[c];
                assertTrue(at + " on the prompts", !covers(p, c, d[0], d[1], false, PROMPT_CORNER));
                assertTrue(at + " on the prompts zoomed", !covers(p, c, d[0], d[1], true, PROMPT_CORNER));
                for (float[] slot : ITEM_SLOT) assertTrue(at + " on the item slot", !covers(p, c, d[0], d[1], false, slot));
            }
        }
    }

    @Test public void bothSidesSitEquallyFarInAndOffTheEdges() {
        for (int i = 0; i < SCREENS.length; i++) {
            float[] d = SCREENS[i];
            PadControls p = on(d);
            float[] m = margins(p, (int) d[0]);
            assertEquals("screen " + i, m[0], m[1], 1);
            assertTrue("screen " + i, m[0] >= Math.max(d[3], d[5]) - 0.01f);
            for (int c = 0; c < PadControls.COUNT; c++) {
                String at = "screen " + i + ": " + PadControls.LABELS[c];
                assertTrue(at, p.y(c) - halfH(p, c) >= d[4] - 0.01f && p.y(c) + halfH(p, c) <= d[1] - d[6] + 0.01f);
                for (int o = c + 1; o < PadControls.COUNT; o++) assertTrue(at + " on " + PadControls.LABELS[o], apart(p, c, o));
            }
        }
    }

    @Test public void drawnShapesStayInsideTheViewWithAMargin() {
        for (int i = 0; i <= SCREENS.length; i++) {
            float[] d = i < SCREENS.length ? SCREENS[i] : new float[] {W, H, DP, 0, 0, 0, 0};
            PadControls p = on(d);
            float gap = 2 * d[2];
            for (int c = 0; c < PadControls.COUNT; c++) {
                String at = "screen " + i + ": " + PadControls.LABELS[c];
                assertTrue(at, p.x(c) - p.drawnX(c) >= gap && p.x(c) + p.drawnX(c) <= d[0] - gap);
                assertTrue(at, p.y(c) - p.drawnY(c) >= gap && p.y(c) + p.drawnY(c) <= d[1] - gap);
            }
        }
    }

    @Test public void aSavedLayoutMovesAControl() {
        PadControls p = new PadControls();
        assertTrue(p.layout().put(TouchLayout.KEY_A, new TouchLayout.Placement(.5f, .5f, .07f)));
        p.layout(W, H, DP, 0, 0, 0, 0);
        assertEquals(W / 2f, p.x(PadControls.A), 0.01f);
        assertEquals(.07f * H, p.radius(PadControls.A), 0.01f);
        assertEquals(laidOut().x(PadControls.B), p.x(PadControls.B), 0);
        String json = p.json();
        assertEquals(PadControls.COUNT, json.split("\"label\"").length - 1);
        assertTrue(json.contains("\"label\":\"A\",\"key\":\"4:0\",\"x\":1111.0,\"y\":540.0"));
    }

    @Test public void hiddenTakesNoFinger() {
        PadControls p = laidOut();
        assertEquals(PadControls.A, p.press(1, p.x(PadControls.A), p.y(PadControls.A)));
        p.setHidden(true);
        assertTrue(!p.pressed(PadControls.A));
        assertEquals(-1, p.press(2, p.x(PadControls.B), p.y(PadControls.B)));
        assertEquals(-1, p.press(3, p.x(PadControls.LEFT_STICK), p.y(PadControls.LEFT_STICK)));
        p.setHidden(false);
        assertEquals(PadControls.B, p.press(2, p.x(PadControls.B), p.y(PadControls.B)));
    }
}
