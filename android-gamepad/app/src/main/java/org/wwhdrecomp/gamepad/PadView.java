package org.wwhdrecomp.gamepad;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.util.AttributeSet;
import android.util.Log;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import org.wwhdrecomp.wwhd.PadControls;

/** A finger on the picture but on no control is the GamePad's touch screen, held at its edge when dragged off
 *  (as ios/WWHDGamePad/Views.swift). */
public final class PadView extends View {
    /** protocol.h's bit for each control (PadControls' order); the face buttons are lettered as on a Wii U
     *  GamePad (A on the right) and each sends the bit for its position (its A is the bottom button) */
    static final int[] BITS = {0, 0, Protocol.B, Protocol.A, Protocol.Y, Protocol.X, Protocol.D_UP, Protocol.D_DOWN,
        Protocol.D_LEFT, Protocol.D_RIGHT, 0, Protocol.LB, Protocol.RB, 0, Protocol.OPTIONS, Protocol.MENU};

    private final PadControls controls = new PadControls();
    private int screenPointer = -1;
    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG), edge = new Paint(Paint.ANTI_ALIAS_FLAG),
            dark = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG),
            glyph = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path(), cross = new Path();
    private final RectF rect = new RectF();
    private float[] picture = {0, 0, 0, 0};
    private int[] edges = {0, 0, 0, 0};
    private boolean zoom;
    private float screenX, screenY;  // the touch, 0..1 on the picture
    private PadState state;
    private boolean haptics = true;
    private Runnable hiddenChanged = () -> {};

    public PadView(Context context, AttributeSet attrs) {
        super(context, attrs);
        edge.setStyle(Paint.Style.STROKE);
        edge.setColor(0x80FFFFFF);
        dark.setStyle(Paint.Style.STROKE);
        dark.setColor(0x70000000);  // an outline that reads on a bright picture
        text.setColor(0xE0FFFFFF);
        text.setTextAlign(Paint.Align.CENTER);
        text.setTypeface(Typeface.DEFAULT_BOLD);
        glyph.setColor(0xE0FFFFFF);
        glyph.setStrokeCap(Paint.Cap.ROUND);
    }

    void setState(PadState s) { state = s; }

    void setHaptics(boolean on) { haptics = on; }

    void setControlsHidden(boolean on) {
        controls.setHidden(on);
        exclude();
        publish();
        hiddenChanged.run();
    }

    void onHiddenChanged(Runnable r) { hiddenChanged = r; }

    boolean controlsHidden() { return controls.hidden(); }

    @Override protected void onSizeChanged(int w, int h, int oldw, int oldh) { relayout(); }

    /** the edges no control may cover (pixels): the system's mandatory gesture edges and the camera cutout */
    void setEdges(int left, int top, int right, int bottom) {
        edges = new int[] {left, top, right, bottom};
        relayout();
    }

    void setZoom(boolean on) {
        zoom = on;
        relayout();
    }

    private void relayout() {
        int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        picture = PictureView.fit(w, h, zoom);
        controls.layout(w, h, getResources().getDisplayMetrics().density, edges[0], edges[1], edges[2], edges[3]);
        float stroke = Math.max(2, Math.min(w, h) * PadControls.STROKE);
        edge.setStrokeWidth(stroke);
        dark.setStrokeWidth(stroke * 3);
        glyph.setShadowLayer(stroke * 1.5f, 0, 0, 0xC0000000);
        text.setShadowLayer(stroke * 1.5f, 0, 0, 0xC0000000);
        dpadCross();
        exclude();
        invalidate();
        if (BuildConfig.DEBUG) Log.i("gamepad-layout", String.format(Locale.ROOT,
                "{\"w\":%d,\"h\":%d,\"edges\":[%d,%d,%d,%d],\"picture\":[%.1f,%.1f,%.1f,%.1f],\"controls\":%s}", w, h,
                edges[0], edges[1], edges[2], edges[3], picture[0], picture[1], picture[2], picture[3], controls.json()));
    }

    void releaseAll() {
        controls.releaseAll();
        screenPointer = -1;
        publish();
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int i = e.getActionIndex();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN -> {
                requestUnbufferedDispatch(e);  // each touch event as it comes, not batched to the next frame
                press(e.getPointerId(i), e.getX(i), e.getY(i));
            }
            case MotionEvent.ACTION_POINTER_DOWN -> press(e.getPointerId(i), e.getX(i), e.getY(i));
            case MotionEvent.ACTION_MOVE -> {
                for (int k = 0; k < e.getPointerCount(); k++) {
                    if (e.getPointerId(k) == screenPointer) screen(e.getX(k), e.getY(k));
                    else controls.move(e.getPointerId(k), e.getX(k), e.getY(k));
                }
            }
            case MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                if (e.getPointerId(i) == screenPointer) screenPointer = -1;
                else controls.lift(e.getPointerId(i));
            }
            case MotionEvent.ACTION_CANCEL -> { releaseAll(); return true; }
            default -> { return true; }
        }
        publish();
        return true;
    }

    private void press(int id, float x, float y) {
        int c = controls.press(id, x, y);
        if (c >= PadControls.A && haptics) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        if (c >= 0) return;
        boolean onPicture = x >= picture[0] && x < picture[0] + picture[2] && y >= picture[1] && y < picture[1] + picture[3];
        if (!onPicture && controls.hidden()) setControlsHidden(false);
        if (screenPointer < 0 && onPicture) {
            screenPointer = id;
            screen(x, y);
        }
    }

    private void screen(float x, float y) {
        screenX = Math.min(Math.max((x - picture[0]) / picture[2], 0), 1);
        screenY = Math.min(Math.max((y - picture[1]) / picture[3], 0), 1);
    }

    private void publish() {
        int buttons = 0;
        for (int c = 0; c < PadControls.COUNT; c++) if (controls.pressed(c)) buttons |= BITS[c];
        if (state != null) {
            state.touch(buttons, controls.stickX(PadControls.LEFT_STICK), -controls.stickY(PadControls.LEFT_STICK),
                    controls.stickX(PadControls.RIGHT_STICK), -controls.stickY(PadControls.RIGHT_STICK),
                    controls.pressed(PadControls.ZL) ? 1 : 0, controls.pressed(PadControls.ZR) ? 1 : 0);
            state.screen(screenPointer >= 0, screenX, screenY);
        }
        invalidate();
    }

    /** the controls' touch areas take touches from the back gesture's side edges (the limit is lifted while
     *  the navigation bar is stickily hidden, as here) */
    private void exclude() {
        List<Rect> rects = new ArrayList<>();
        if (!controls.hidden()) for (int c = 0; c < PadControls.COUNT; c++) {
            float x = controls.x(c), y = controls.y(c), rx = controls.reachX(c), ry = controls.reachY(c);
            rects.add(new Rect((int) (x - rx), (int) (y - ry), (int) Math.ceil(x + rx), (int) Math.ceil(y + ry)));
        }
        setSystemGestureExclusionRects(rects);
    }

    private void dpadCross() {
        cross.reset();
        path.reset();
        float h = armHalf();
        cross.addRoundRect(controls.x(PadControls.UP) - h, controls.y(PadControls.UP) - h, controls.x(PadControls.DOWN) + h,
                controls.y(PadControls.DOWN) + h, h * 0.4f, h * 0.4f, Path.Direction.CW);
        path.addRoundRect(controls.x(PadControls.LEFT) - h, controls.y(PadControls.LEFT) - h, controls.x(PadControls.RIGHT) + h,
                controls.y(PadControls.RIGHT) + h, h * 0.4f, h * 0.4f, Path.Direction.CW);
        cross.op(path, Path.Op.UNION);
    }

    private float armHalf() { return controls.radius(PadControls.UP) * PadControls.ARM; }

    private void paint(Canvas canvas, Path p, int alpha) {
        canvas.drawPath(p, dark);
        fill.setColor(alpha << 24 | 0xFFFFFF);
        canvas.drawPath(p, fill);
        canvas.drawPath(p, edge);
    }

    @Override protected void onDraw(Canvas canvas) {
        if (screenPointer >= 0) {
            path.reset();
            path.addCircle(picture[0] + screenX * picture[2], picture[1] + screenY * picture[3],
                    controls.radius(PadControls.A) * 0.6f, Path.Direction.CW);
            paint(canvas, path, 0x90);
        }
        if (controls.hidden()) return;
        for (int s = PadControls.LEFT_STICK; s <= PadControls.RIGHT_STICK; s++) {
            float cx = controls.stickCx(s), cy = controls.stickCy(s), r = controls.radius(s);
            path.reset();
            path.addCircle(cx, cy, r, Path.Direction.CW);
            paint(canvas, path, 0x38);
            path.reset();
            path.addCircle(cx + controls.stickX(s) * r * 0.6f, cy + controls.stickY(s) * r * 0.6f, r * 0.42f, Path.Direction.CW);
            paint(canvas, path, controls.pressed(s) ? 0xB0 : 0x70);
        }
        paint(canvas, cross, 0x38);
        float h = armHalf();
        float mx = (controls.x(PadControls.LEFT) + controls.x(PadControls.RIGHT)) / 2;
        float my = (controls.y(PadControls.UP) + controls.y(PadControls.DOWN)) / 2;
        for (int c = PadControls.UP; c <= PadControls.RIGHT; c++) {
            float x = controls.x(c), y = controls.y(c);
            if (controls.pressed(c)) {
                fill.setColor(0x90FFFFFF);
                canvas.drawRoundRect(x - h, y - h, x + h, y + h, h * 0.4f, h * 0.4f, fill);
            }
            float dx = Math.signum(x - mx), dy = Math.signum(y - my), t = h * 0.5f;
            path.reset();
            path.moveTo(x + dx * t, y + dy * t);
            path.lineTo(x - dx * t * 0.6f - dy * t, y - dy * t * 0.6f - dx * t);
            path.lineTo(x - dx * t * 0.6f + dy * t, y - dy * t * 0.6f + dx * t);
            path.close();
            canvas.drawPath(path, glyph);
        }
        for (int c = PadControls.ZL; c < PadControls.COUNT; c++) button(canvas, c);
        for (int c = PadControls.A; c <= PadControls.Y; c++) button(canvas, c);
    }

    private void button(Canvas canvas, int c) {
        float x = controls.x(c), y = controls.y(c), r = controls.radius(c);
        path.reset();
        if (PadControls.kind(c) == PadControls.KIND_SHOULDER) {
            rect.set(x - r * PadControls.WIDE, y - r * PadControls.TALL, x + r * PadControls.WIDE, y + r * PadControls.TALL);
            path.addRoundRect(rect, r * 0.45f, r * 0.45f, Path.Direction.CW);
        } else {
            path.addCircle(x, y, r, Path.Direction.CW);
        }
        paint(canvas, path, controls.pressed(c) ? 0x90 : 0x38);
        if (PadControls.kind(c) == PadControls.KIND_SMALL) {
            glyph.setStyle(Paint.Style.STROKE);
            glyph.setStrokeWidth(r * 0.16f);
            canvas.drawLine(x - r * 0.45f, y, x + r * 0.45f, y, glyph);
            if (c == PadControls.PLUS) canvas.drawLine(x, y - r * 0.45f, x, y + r * 0.45f, glyph);
            glyph.setStyle(Paint.Style.FILL);
            return;
        }
        String label = PadControls.LABELS[c];
        text.setTextSize(r * (label.length() > 1 ? 0.8f : 0.9f));
        canvas.drawText(label, x, y - (text.descent() + text.ascent()) / 2, text);
    }
}
