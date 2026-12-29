package org.wwhdrecomp.gamepad;

import android.content.Context;
import android.util.AttributeSet;
import android.view.SurfaceView;

public final class PictureView extends SurfaceView {
    static final float ASPECT = 854f / 480f;
    /** zoomed in, at most this much of the picture is cut off at each edge (the game's prompts sit near them) */
    static final float CROP = .035f;
    private boolean zoom;

    public PictureView(Context context, AttributeSet attrs) { super(context, attrs); }

    /** the picture in a w x h area: {left, top, width, height}; zoomed it may start before 0 */
    public static float[] fit(float w, float h, boolean zoom) {
        float pw = Math.min(w, h * ASPECT);
        if (zoom) pw = Math.min(Math.max(w, h * ASPECT), pw / (1 - 2 * CROP));
        float ph = pw / ASPECT;
        return new float[] {(w - pw) / 2, (h - ph) / 2, pw, ph};
    }

    void setZoom(boolean on) {
        zoom = on;
        requestLayout();
    }

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        float[] r = fit(MeasureSpec.getSize(widthSpec), MeasureSpec.getSize(heightSpec), zoom);
        setMeasuredDimension(Math.round(r[2]), Math.round(r[3]));
    }
}
