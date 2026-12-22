package com.bo1zombies.port;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

/** Fullscreen surface that the engine renders into. Until the engine is linked it shows the reason instead. */
public final class GameActivity extends Activity implements SurfaceHolder.Callback {
    private SurfaceView surface;
    private TextView message;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        FrameLayout root = new FrameLayout(this);
        surface = new SurfaceView(this);
        surface.getHolder().addCallback(this);
        root.addView(surface);
        message = new TextView(this);
        message.setTextColor(Ui.TEXT);
        message.setTextSize(16);
        message.setGravity(Gravity.CENTER);
        int pad = Ui.dp(this, 32);
        message.setPadding(pad, pad, pad, pad);
        root.addView(message);
        setContentView(root);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (!hasFocus) return;
        View decor = getWindow().getDecorView();
        WindowInsetsController c = decor.getWindowInsetsController();
        if (c != null) {
            c.hide(WindowInsets.Type.systemBars());
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        AppSettings s = new AppSettings(this);
        // Render at a fraction of the panel resolution; the Android compositor scales it up.
        int w = surface.getWidth(), h = surface.getHeight();
        if (w > 0 && h > 0 && s.resolutionPercent() < 100) {
            holder.setFixedSize(NativeBridge.renderSizeWidth(w, h, s.resolutionPercent()),
                    NativeBridge.renderSizeHeight(w, h, s.resolutionPercent()));
        }
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        NativeBridge.surfaceChanged(holder.getSurface());
        if (NativeBridge.engineRunning()) return;
        AppSettings s = new AppSettings(this);
        int code = NativeBridge.engineStart(s.renderer(), s.resolutionPercent(), s.fpsLimit(), s.shaderCache(),
                s.volumePercent() / 100f, s.lowLatencyAudio(), getCacheDir().getAbsolutePath());
        message.setText(code == 0 ? "" : NativeBridge.engineMessage());
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        NativeBridge.surfaceChanged(null);
    }

    @Override
    protected void onDestroy() {
        NativeBridge.engineStop();
        super.onDestroy();
    }
}
