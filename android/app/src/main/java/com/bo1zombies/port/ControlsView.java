package com.bo1zombies.port;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

/**
 * Draws the on-screen controls and forwards pointers to the native touch logic (bo1::TouchControls). In edit mode the
 * buttons can be dragged to new positions.
 */
public final class ControlsView extends View {
    public interface Listener { void onState(String description); }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private ControlsLayout layout;
    private boolean editing;
    private int dragId = -1;
    private Listener listener;
    private float[] state = new float[9];

    public ControlsView(Context context, ControlsLayout layout) {
        super(context);
        this.layout = layout;
    }

    public void setListener(Listener l) { listener = l; }

    public ControlsLayout layoutModel() { return layout; }

    public void setLayoutModel(ControlsLayout l) {
        layout = l;
        configure();
        invalidate();
    }

    public void setEditing(boolean e) {
        editing = e;
        dragId = -1;
        NativeBridge.touchEvent(3, 0, 0, 0);
        state = NativeBridge.touchState();
        invalidate();
    }

    public boolean editing() { return editing; }

    private void configure() {
        if (getWidth() > 0 && getHeight() > 0) {
            NativeBridge.touchConfigure(getWidth(), getHeight(), layout.joystickArray(), layout.buttonArray());
            state = NativeBridge.touchState();
        }
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        configure();
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        if (editing) return editTouch(e, action);
        int i = e.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                NativeBridge.touchEvent(0, e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int k = 0; k < e.getPointerCount(); k++) {
                    NativeBridge.touchEvent(2, e.getPointerId(k), e.getX(k), e.getY(k));
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                NativeBridge.touchEvent(1, e.getPointerId(i), e.getX(i), e.getY(i));
                break;
            case MotionEvent.ACTION_CANCEL:
                NativeBridge.touchEvent(3, 0, 0, 0);
                break;
            default:
                return true;
        }
        state = NativeBridge.touchState();
        report();
        invalidate();
        return true;
    }

    private boolean editTouch(MotionEvent e, int action) {
        float minDim = Math.min(getWidth(), getHeight());
        if (action == MotionEvent.ACTION_DOWN) {
            dragId = -1;
            for (ControlsLayout.Button b : layout.buttons) {
                float dx = e.getX() - b.cx * getWidth(), dy = e.getY() - b.cy * getHeight();
                if (Math.hypot(dx, dy) <= b.radius * minDim * 1.2f) dragId = b.id;
            }
        } else if (action == MotionEvent.ACTION_MOVE && dragId >= 0) {
            ControlsLayout.Button b = layout.find(dragId);
            b.cx = Math.max(0f, Math.min(1f, e.getX() / getWidth()));
            b.cy = Math.max(0f, Math.min(1f, e.getY() / getHeight()));
            invalidate();
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            dragId = -1;
            configure();
            invalidate();
        }
        return true;
    }

    private void report() {
        if (listener == null) return;
        StringBuilder s = new StringBuilder();
        s.append(String.format(java.util.Locale.ROOT, "move x %.2f  y %.2f", state[0], state[1]));
        int bits = (int) state[2];
        for (int b = 0; b < ControlsLayout.BUTTON_NAMES.length; b++) {
            if ((bits & (1 << b)) != 0) s.append("  ").append(ControlsLayout.BUTTON_NAMES[b]);
        }
        listener.onState(s.toString());
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = getWidth(), h = getHeight(), minDim = Math.min(w, h);
        int bits = (int) state[2];
        paint.setTextAlign(Paint.Align.CENTER);
        for (ControlsLayout.Button b : layout.buttons) {
            float x = b.cx * w, y = b.cy * h, r = b.radius * minDim;
            boolean pressed = (bits & (1 << b.id)) != 0;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(pressed ? Color.argb(200, 125, 200, 120) : Color.argb(70, 255, 255, 255));
            canvas.drawCircle(x, y, r, paint);
            paint.setColor(Color.argb(230, 255, 255, 255));
            paint.setTextSize(r * 0.42f);
            canvas.drawText(ControlsLayout.BUTTON_NAMES[b.id], x, y + r * 0.15f, paint);
        }
        boolean active = state[3] != 0f;
        float radius = active ? state[8] : layout.joyRadius * minDim;
        float bx = active ? state[4] : layout.joyX * w, by = active ? state[5] : layout.joyY * h;
        float kx = active ? state[6] : bx, ky = active ? state[7] : by;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(Ui.dp(getContext(), 2));
        paint.setColor(Color.argb(active ? 200 : 90, 255, 255, 255));
        canvas.drawCircle(bx, by, radius, paint);
        paint.setStyle(Paint.Style.FILL);
        canvas.drawCircle(kx, ky, radius * 0.4f, paint);
    }
}
