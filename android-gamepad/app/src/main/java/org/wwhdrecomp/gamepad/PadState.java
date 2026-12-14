package org.wwhdrecomp.gamepad;

import android.view.KeyEvent;

final class PadState implements GamePadLink.Source {
    /** protocol.h's south, east, west, north: the letters the game prompts with (attached: Xbox, on-screen: GamePad).
     *  No vendor: a Nintendo one would make the game swap the faces as for a Switch pad on a Mac. */
    static final String[] FACES = {"Button A", "Button B", "Button X", "Button Y"};
    static final String[] TOUCH_FACES = {"Button B", "Button A", "Button Y", "Button X"};

    private int keys, hat, touchButtons;
    private boolean screen;
    private float screenX, screenY;
    private float lx, ly, rx, ry, lt, rt, keyLt, keyRt;
    private float tlx, tly, trx, tryy, tlt, trt;
    private String device = "";
    private volatile Runnable changed = () -> {};

    /** run on the thread that made each change */
    void onChange(Runnable r) { changed = r; }

    static int buttonFor(int keyCode) {
        return switch (keyCode) {
            case KeyEvent.KEYCODE_BUTTON_A -> Protocol.A;
            case KeyEvent.KEYCODE_BUTTON_B -> Protocol.B;
            case KeyEvent.KEYCODE_BUTTON_X -> Protocol.X;
            case KeyEvent.KEYCODE_BUTTON_Y -> Protocol.Y;
            case KeyEvent.KEYCODE_BUTTON_L1 -> Protocol.LB;
            case KeyEvent.KEYCODE_BUTTON_R1 -> Protocol.RB;
            case KeyEvent.KEYCODE_BUTTON_THUMBL -> Protocol.L3;
            case KeyEvent.KEYCODE_BUTTON_THUMBR -> Protocol.R3;
            case KeyEvent.KEYCODE_BUTTON_START -> Protocol.MENU;
            case KeyEvent.KEYCODE_BUTTON_SELECT -> Protocol.OPTIONS;
            case KeyEvent.KEYCODE_BUTTON_MODE -> Protocol.HOME;
            case KeyEvent.KEYCODE_DPAD_UP -> Protocol.D_UP;
            case KeyEvent.KEYCODE_DPAD_DOWN -> Protocol.D_DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT -> Protocol.D_LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT -> Protocol.D_RIGHT;
            default -> 0;
        };
    }

    /** false: not a key the pad uses */
    synchronized boolean key(int keyCode, boolean down, String deviceName) {
        int bit = buttonFor(keyCode);
        if (keyCode == KeyEvent.KEYCODE_BUTTON_L2) keyLt = down ? 1 : 0;
        else if (keyCode == KeyEvent.KEYCODE_BUTTON_R2) keyRt = down ? 1 : 0;
        else if (bit == 0) return false;
        else keys = down ? keys | bit : keys & ~bit;
        device = deviceName;
        changed.run();
        return true;
    }

    /** a physical controller's axes: sticks -1..1 with +y up, triggers 0..1, the hat as -1/0/1 */
    synchronized void axes(float lx, float ly, float rx, float ry, float lt, float rt, float hatX, float hatY,
                           String deviceName) {
        this.lx = lx; this.ly = ly; this.rx = rx; this.ry = ry; this.lt = lt; this.rt = rt;
        hat = (hatX < -0.5f ? Protocol.D_LEFT : hatX > 0.5f ? Protocol.D_RIGHT : 0)
            | (hatY < -0.5f ? Protocol.D_UP : hatY > 0.5f ? Protocol.D_DOWN : 0);
        device = deviceName;
        changed.run();
    }

    synchronized void touch(int buttons, float lx, float ly, float rx, float ry, float lt, float rt) {
        touchButtons = buttons;
        tlx = lx; tly = ly; trx = rx; tryy = ry; tlt = lt; trt = rt;
        changed.run();
    }

    /** x, y: 0..1 from the GamePad picture's top left */
    synchronized void screen(boolean on, float x, float y) {
        screen = on;
        screenX = on ? x : 0;
        screenY = on ? y : 0;
        changed.run();
    }

    /** lets go of what the controller holds, still as the GamePad's controller */
    synchronized void releasePhysical() {
        keys = hat = 0;
        lx = ly = rx = ry = lt = rt = keyLt = keyRt = 0;
        changed.run();
    }

    synchronized void clearPhysical() {
        device = "";
        releasePhysical();
    }

    @Override public synchronized void read(Protocol.Input in) {
        in.controller = true;  // the on-screen pad is always there
        in.buttons = keys | hat | touchButtons;
        boolean touchLeft = tlx * tlx + tly * tly > lx * lx + ly * ly;
        in.lx = touchLeft ? tlx : lx;
        in.ly = touchLeft ? tly : ly;
        boolean touchRight = trx * trx + tryy * tryy > rx * rx + ry * ry;
        in.rx = touchRight ? trx : rx;
        in.ry = touchRight ? tryy : ry;
        in.lt = Math.max(Math.max(lt, keyLt), tlt);
        in.rt = Math.max(Math.max(rt, keyRt), trt);
        in.touch = screen;
        in.tx = screenX;
        in.ty = screenY;
    }

    @Override public synchronized Protocol.ControllerInfo info() {
        return device.isEmpty() ? new Protocol.ControllerInfo("Touch controls", "", "Android", TOUCH_FACES)
                                : new Protocol.ControllerInfo(device, "", "Android", FACES);
    }

    synchronized String deviceName() { return device; }
}
