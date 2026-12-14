package org.wwhdrecomp.gamepad;

import android.content.Context;
import android.util.AttributeSet;
import android.view.SurfaceView;

public final class PictureView extends SurfaceView {
    static final float ASPECT = 854f / 480f;

    public PictureView(Context context, AttributeSet attrs) { super(context, attrs); }

    /** the picture in a w x h area: {left, top, width, height} */
    public static float[] fit(float w, float h) {
        float pw = Math.min(w, h * ASPECT);
        float ph = pw / ASPECT;
        return new float[] {(w - pw) / 2, (h - ph) / 2, pw, ph};
    }

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        float[] r = fit(MeasureSpec.getSize(widthSpec), MeasureSpec.getSize(heightSpec));
        setMeasuredDimension(Math.round(r[2]), Math.round(r[3]));
    }
}
