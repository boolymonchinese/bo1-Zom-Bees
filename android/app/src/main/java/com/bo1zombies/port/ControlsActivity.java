package com.bo1zombies.port;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Try the touch controls, move the buttons, and check what a physical controller sends. */
public final class ControlsActivity extends Activity {
    private ControlsView view;
    private TextView status;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (!NativeBridge.isLoaded()) {
            finish();
            return;
        }
        AppSettings settings = new AppSettings(this);
        view = new ControlsView(this, ControlsLayout.parse(settings.controls()));
        view.setBackgroundColor(Ui.BACKGROUND);

        status = new TextView(this);
        status.setTextColor(Ui.TEXT);
        status.setGravity(Gravity.CENTER_HORIZONTAL);
        status.setText("Touch the controls, or press a controller button.");
        view.setListener(status::setText);

        LinearLayout bar = new LinearLayout(this);
        Button edit = new Button(this);
        edit.setText("Move buttons");
        edit.setOnClickListener(v -> {
            view.setEditing(!view.editing());
            edit.setText(view.editing() ? "Save" : "Move buttons");
            if (!view.editing()) settings.putControls(view.layoutModel().serialize());
            status.setText(view.editing() ? "Drag a button, then tap Save." : "Saved.");
        });
        Button reset = new Button(this);
        reset.setText("Reset");
        reset.setOnClickListener(v -> {
            settings.putControls(null);
            view.setLayoutModel(ControlsLayout.defaults());
            status.setText("Default layout restored.");
        });
        bar.addView(edit);
        bar.addView(reset);

        FrameLayout root = new FrameLayout(this);
        root.addView(view);
        root.addView(status, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM));
        root.addView(bar, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.START));
        setContentView(root);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        boolean fromPad = (event.getSource() & (InputDevice.SOURCE_GAMEPAD | InputDevice.SOURCE_JOYSTICK)) != 0
                && KeyEvent.isGamepadButton(event.getKeyCode());
        if (!fromPad) return super.dispatchKeyEvent(event);
        int b = NativeBridge.gamepadMap(event.getKeyCode());
        status.setText(KeyEvent.keyCodeToString(event.getKeyCode())
                + (event.getAction() == KeyEvent.ACTION_DOWN ? " down" : " up") + " -> "
                + (b >= 0 ? ControlsLayout.BUTTON_NAMES[b] : "not mapped"));
        return true;
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_JOYSTICK) == 0) return super.dispatchGenericMotionEvent(e);
        status.setText(String.format(java.util.Locale.ROOT,
                "left %.2f %.2f   right %.2f %.2f   triggers %.2f %.2f",
                e.getAxisValue(MotionEvent.AXIS_X), e.getAxisValue(MotionEvent.AXIS_Y),
                e.getAxisValue(MotionEvent.AXIS_Z), e.getAxisValue(MotionEvent.AXIS_RZ),
                e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_RTRIGGER)));
        return true;
    }
}
