package org.wwhdrecomp.wwhd;

import java.util.HashMap;
import java.util.HashSet;
import java.util.Locale;
import java.util.Map;

/** The on-screen pad on the game app's touch model (TouchLayout overrides, TouchStick), laid out as a Wii U
 *  GamePad in the picture's side bars so the middle 70 % of the width stays clear. */
public final class PadControls {
    public static final int LEFT_STICK = 0, RIGHT_STICK = 1, A = 2, B = 3, X = 4, Y = 5, UP = 6, DOWN = 7,
            LEFT = 8, RIGHT = 9, ZL = 10, L = 11, R = 12, ZR = 13, MINUS = 14, PLUS = 15, COUNT = 16;
    public static final int KIND_STICK = 0, KIND_FACE = 1, KIND_DPAD = 2, KIND_SHOULDER = 3, KIND_SMALL = 4;
    public static final String[] LABELS = {"Left stick", "Right stick", "A", "B", "X", "Y", "Up", "Down", "Left",
        "Right", "ZL", "L", "R", "ZR", "-", "+"};
    static final String[] KEYS = {TouchLayout.KEY_LEFT_STICK, TouchLayout.KEY_RIGHT_STICK, TouchLayout.KEY_A,
        TouchLayout.KEY_B, TouchLayout.KEY_X, TouchLayout.KEY_Y, TouchLayout.KEY_UP, TouchLayout.KEY_DOWN,
        TouchLayout.KEY_LEFT, TouchLayout.KEY_RIGHT, TouchLayout.KEY_ZL, TouchLayout.KEY_L, TouchLayout.KEY_R,
        TouchLayout.KEY_ZR, TouchLayout.KEY_MINUS, TouchLayout.KEY_PLUS};
    public static final float WIDE = 1.6f, TALL = 0.8f;
    static final float BIG_TOUCH_DP = 60, TOUCH_DP = 48;
    /** the game's button prompts fill the picture's top-right corner down to this much of the view's height
     *  (on a screen wider than the picture, the picture's) */
    static final float PROMPTS = .18f;
    /** PadView's outline width as a fraction of the short side (its dark under-stroke is 3 times as wide), and
     *  the d-pad arms' half-width as a fraction of a d-pad button's radius */
    public static final float STROKE = .004f, ARM = .89f;
    /** the space kept between the drawn controls and the view's edges (a curved screen edge bends them) */
    static final float MARGIN = .015f;

    private final TouchLayout layout;
    private final TouchStick[] sticks = {new TouchStick(), new TouchStick()};
    private final float[] x = new float[COUNT], y = new float[COUNT], r = new float[COUNT], reach = new float[COUNT];
    private final Map<Integer, Integer> owner = new HashMap<>();
    private boolean hidden;
    private float outline;

    public PadControls() {
        HashSet<String> keys = new HashSet<>();
        for (String k : KEYS) keys.add(k);
        layout = new TouchLayout(keys);
    }

    TouchLayout layout() { return layout; }

    public static int kind(int c) {
        return c <= RIGHT_STICK ? KIND_STICK : c <= Y ? KIND_FACE : c <= RIGHT ? KIND_DPAD : c <= ZR ? KIND_SHOULDER : KIND_SMALL;
    }

    /** Worked out in pixels so the face diamond and the d-pad stay square on any screen; radii are the game app's,
     *  as a fraction of the short side. Each side is a column from below the game's prompts to a bottom corner. */
    static TouchLayout.Placement home(int c, float w, float h, float side, float top, float bottom) {
        final float s = Math.min(w, h), sw = .05f * s * WIDE, sh = .05f * s * TALL, d = .085f * s, e = .075f * s,
                face = .055f * s, small = .04f * s, ls = .13f * s, rs = .105f * s, bot = h - bottom;
        final float column = 4 * sh + 2 * (d + face) + 2 * small + 2 * rs;  // the right one, the taller
        final float y0 = Math.max(top, Math.min(PROMPTS * h, bot - column - .02f * s)), gap = Math.max(0, (bot - y0 - column) / 4);
        final float shoulder = y0 + sh, trigger = shoulder + 2 * sh + gap, below = trigger + sh + gap;
        final float fx = w - side - d - face, fy = below + d + face, lx = side + ls, ly = below + ls;
        final float minus = ly + ls + gap + small, dy = minus + small + gap + e + small;
        final float[] p = switch (c) {
            case LEFT_STICK -> new float[] {lx, ly, .13f};
            case RIGHT_STICK -> new float[] {w - side - rs, bot - rs, .105f};
            case A -> new float[] {fx + d, fy, .055f};
            case B -> new float[] {fx, fy + d, .055f};
            case X -> new float[] {fx, fy - d, .055f};
            case Y -> new float[] {fx - d, fy, .055f};
            case UP -> new float[] {lx, dy - e, .04f};
            case DOWN -> new float[] {lx, dy + e, .04f};
            case LEFT -> new float[] {lx - e, dy, .04f};
            case RIGHT -> new float[] {lx + e, dy, .04f};
            case L -> new float[] {side + sw, shoulder, .05f};
            case ZL -> new float[] {side + sw, trigger, .05f};
            case R -> new float[] {w - side - sw, shoulder, .05f};
            case ZR -> new float[] {w - side - sw, trigger, .05f};
            case MINUS -> new float[] {lx, minus, .04f};
            default -> new float[] {fx, fy + d + face + gap + small, .04f};
        };
        return new TouchLayout.Placement(p[0] / w, p[1] / h, p[2], kind(c) == KIND_SHOULDER
                ? TouchLayout.SHAPE_ROUNDED : TouchLayout.SHAPE_CIRCLE, TouchLayout.OPACITY_DEFAULT, true);
    }

    public void layout(int w, int h, float dp, float left, float top, float right, float bottom) {
        if (w <= 0 || h <= 0) return;
        final float s = Math.min(w, h), keep = (1.5f * STROKE + MARGIN) * s;
        outline = 1.5f * STROKE * s;
        for (int c = 0; c < COUNT; c++) {
            TouchLayout.Placement p = layout.get(KEYS[c]);
            // the default layout keeps both sides as far in as the wider edge, so the pad stays symmetric
            if (p == null) p = home(c, w, h, Math.max(keep, Math.max(left, right)), Math.max(keep, top), Math.max(keep, bottom));
            final float px = p.x * w, py = p.y * h;
            final boolean wide = kind(c) == KIND_SHOULDER;
            final float rad = TouchLayout.clamp(p.radius, TouchLayout.MIN_RADIUS, TouchLayout.MAX_RADIUS) * s;
            final float hw = wide ? rad * WIDE : rad, hh = wide ? rad * TALL : rad;
            x[c] = TouchLayout.clamp(px, left + hw, w - right - hw);
            y[c] = TouchLayout.clamp(py, top + hh, h - bottom - hh);
            r[c] = rad;
            final int k = kind(c);
            reach[c] = k == KIND_STICK ? 0 : (k == KIND_FACE || k == KIND_SHOULDER ? BIG_TOUCH_DP : TOUCH_DP) * dp / 2;
            if (c <= RIGHT_STICK) sticks[c].home(x[c], y[c], rad);
        }
    }

    /** how far the drawn shape reaches from the centre, outline included (a stick's knob pokes out of its ring) */
    float drawnX(int c) { return outline + r[c] * (kind(c) == KIND_SHOULDER ? WIDE : c <= RIGHT_STICK ? 1.02f : 1); }
    float drawnY(int c) { return outline + r[c] * (kind(c) == KIND_SHOULDER ? TALL : c <= RIGHT_STICK ? 1.02f : 1); }

    public float x(int c) { return x[c]; }
    public float y(int c) { return y[c]; }
    public float radius(int c) { return r[c]; }

    public void setHidden(boolean on) {
        hidden = on;
        if (on) releaseAll();
    }

    public boolean hidden() { return hidden; }

    public float reachX(int c) { return Math.max(r[c] * (c <= RIGHT_STICK ? 1.4f : 1.3f) * (kind(c) == KIND_SHOULDER ? WIDE : 1), reach[c]); }
    public float reachY(int c) { return Math.max(r[c] * (c <= RIGHT_STICK ? 1.4f : 1.3f) * (kind(c) == KIND_SHOULDER ? TALL : 1), reach[c]); }

    /** Of the controls whose touch area holds the point, the nearest relative to its area's size; -1: none. */
    int hit(float px, float py) {
        int best = -1;
        if (hidden) return best;
        float bestD = Float.MAX_VALUE;
        for (int c = 0; c < COUNT; c++) {
            if (c <= RIGHT_STICK && sticks[c].held()) continue;
            final float dx = (px - x[c]) / reachX(c), dy = (py - y[c]) / reachY(c), dd = dx * dx + dy * dy;
            if (dd <= 1 && dd < bestD) { best = c; bestD = dd; }
        }
        return best;
    }

    public int press(int pointer, float px, float py) {
        final int c = hit(px, py);
        if (c < 0) return -1;
        owner.put(pointer, c);
        if (c <= RIGHT_STICK) sticks[c].press(px, py, false);
        return c;
    }

    public void move(int pointer, float px, float py) {
        final Integer c = owner.get(pointer);
        if (c != null && c <= RIGHT_STICK) sticks[c].move(px, py, false);
    }

    public void lift(int pointer) {
        final Integer c = owner.remove(pointer);
        if (c != null && c <= RIGHT_STICK) sticks[c].release();
    }

    public void releaseAll() {
        owner.clear();
        for (TouchStick s : sticks) s.release();
    }

    public boolean pressed(int c) { return owner.containsValue(c); }

    public float stickX(int stick) { return sticks[stick].sx; }
    public float stickY(int stick) { return sticks[stick].sy; }
    public float stickCx(int stick) { return sticks[stick].cx; }
    public float stickCy(int stick) { return sticks[stick].cy; }

    public String json() {
        StringBuilder b = new StringBuilder("[");
        for (int c = 0; c < COUNT; c++)
            b.append(c > 0 ? "," : "").append(String.format(Locale.ROOT,
                "{\"label\":\"%s\",\"key\":\"%s\",\"x\":%.1f,\"y\":%.1f,\"r\":%.1f}", LABELS[c], KEYS[c], x[c], y[c], r[c]));
        return b.append(']').toString();
    }
}
