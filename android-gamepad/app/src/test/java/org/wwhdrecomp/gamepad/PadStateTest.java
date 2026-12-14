package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.view.KeyEvent;
import org.junit.Test;
import org.wwhdrecomp.wwhd.PadControls;

public final class PadStateTest {
    static Protocol.Input read(PadState p) {
        Protocol.Input in = new Protocol.Input();
        p.read(in);
        return in;
    }

    @Test public void keysMapByPosition() {
        assertEquals(Protocol.A, PadState.buttonFor(KeyEvent.KEYCODE_BUTTON_A));
        assertEquals(Protocol.Y, PadState.buttonFor(KeyEvent.KEYCODE_BUTTON_Y));
        assertEquals(Protocol.MENU, PadState.buttonFor(KeyEvent.KEYCODE_BUTTON_START));
        assertEquals(Protocol.OPTIONS, PadState.buttonFor(KeyEvent.KEYCODE_BUTTON_SELECT));
        assertEquals(Protocol.D_LEFT, PadState.buttonFor(KeyEvent.KEYCODE_DPAD_LEFT));
        assertEquals(0, PadState.buttonFor(KeyEvent.KEYCODE_VOLUME_UP));
    }

    @Test public void merges() {
        PadState p = new PadState();
        assertTrue(p.key(KeyEvent.KEYCODE_BUTTON_A, true, "Pad"));
        assertTrue(p.key(KeyEvent.KEYCODE_BUTTON_L2, true, "Pad"));
        assertFalse(p.key(KeyEvent.KEYCODE_VOLUME_UP, true, "Pad"));
        p.axes(0.2f, 0, 0, -0.9f, 0, 0.3f, -1, 1, "Pad");
        p.touch(Protocol.B, 0, 0.5f, 0.1f, 0, 0, 1);
        Protocol.Input in = read(p);
        assertTrue(in.controller);
        assertEquals(Protocol.A | Protocol.B | Protocol.D_LEFT | Protocol.D_DOWN, in.buttons);
        assertEquals(0, in.lx, 0);  // the touch stick is pushed further
        assertEquals(0.5f, in.ly, 0);
        assertEquals(-0.9f, in.ry, 0);  // the controller's is
        assertEquals(1, in.lt, 0);
        assertEquals(1, in.rt, 0);
        assertEquals("Pad", p.info().name);

        p.key(KeyEvent.KEYCODE_BUTTON_A, false, "Pad");
        assertEquals(Protocol.B | Protocol.D_LEFT | Protocol.D_DOWN, read(p).buttons);
        p.clearPhysical();
        p.touch(0, 0, 0, 0, 0, 0, 0);
        in = read(p);
        assertEquals(0, in.buttons);
        assertEquals(0, in.lt, 0);
        assertEquals(0, in.ry, 0);
        assertEquals("Touch controls", p.info().name);
    }

    @Test public void releasingKeepsTheController() {
        PadState p = new PadState();
        p.key(KeyEvent.KEYCODE_BUTTON_A, true, "Pad");
        p.key(KeyEvent.KEYCODE_DPAD_LEFT, true, "Pad");
        p.releasePhysical();
        assertEquals(0, read(p).buttons);
        assertEquals("Pad", p.info().name);  // the game keeps its labels for this controller
    }

    @Test public void screenTouch() {
        PadState p = new PadState();
        assertFalse(read(p).touch);
        p.screen(true, 0.25f, 0.75f);
        Protocol.Input in = read(p);
        assertTrue(in.touch);
        assertEquals(0.25f, in.tx, 0);
        assertEquals(0.75f, in.ty, 0);
        p.screen(false, 0.5f, 0.5f);
        in = read(p);
        assertFalse(in.touch);
        assertEquals(0, in.tx, 0);
    }

    @Test public void facesNameTheLettersWithoutANintendoSwap() {
        Protocol.ControllerInfo info = new PadState().info();
        assertEquals("", info.vendor);
        assertFalse(info.category.toLowerCase().contains("nintendo"));
        assertArrayEquals(new String[] {"Button B", "Button A", "Button Y", "Button X"}, info.faces);
        PadState pad = new PadState();
        pad.key(KeyEvent.KEYCODE_BUTTON_A, true, "Pad");
        assertArrayEquals(new String[] {"Button A", "Button B", "Button X", "Button Y"}, pad.info().faces);
    }

    /** Each on-screen face button sends the bit of its position, lettered as on a Wii U GamePad. */
    @Test public void onScreenFacesByPosition() {
        PadControls f = new PadControls();
        f.layout(2222, 1080, 2.625f, 0, 0, 0, 0);
        int a = PadControls.A, b = PadControls.B, x = PadControls.X, y = PadControls.Y;
        assertEquals("A", PadControls.LABELS[a]);
        assertTrue(f.y(b) > f.y(a) && f.y(b) > f.y(x) && f.y(b) > f.y(y));  // B at the bottom
        assertTrue(f.x(a) > f.x(b) && f.x(a) > f.x(x) && f.x(a) > f.x(y));  // A on the right
        assertTrue(f.x(y) < f.x(a) && f.x(y) < f.x(b) && f.x(y) < f.x(x));  // Y on the left
        assertTrue(f.y(x) < f.y(a) && f.y(x) < f.y(b) && f.y(x) < f.y(y));  // X at the top
        assertEquals(Protocol.A, PadView.BITS[b]);  // south
        assertEquals(Protocol.B, PadView.BITS[a]);  // east
        assertEquals(Protocol.X, PadView.BITS[y]);  // west
        assertEquals(Protocol.Y, PadView.BITS[x]);  // north
        assertEquals(Protocol.D_UP, PadView.BITS[PadControls.UP]);
        assertEquals(Protocol.LB, PadView.BITS[PadControls.L]);
        assertEquals(Protocol.MENU, PadView.BITS[PadControls.PLUS]);
        assertEquals(Protocol.OPTIONS, PadView.BITS[PadControls.MINUS]);
    }
}
