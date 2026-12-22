package com.bo1zombies.port;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Positions of the on-screen controls, as fractions of the screen. Pure Java so it can be tested on a host.
 * Button ids must match enum GameButton in src/main/cpp/bo1/touch_input.h.
 */
public final class ControlsLayout {
    public static final String[] BUTTON_NAMES = {
        "FIRE", "AIM", "JUMP", "CROUCH", "RELOAD", "MELEE", "NADE", "USE", "SWAP", "RUN", "PAUSE"
    };

    public static final class Button {
        public final int id;
        public float cx, cy, radius;

        Button(int id, float cx, float cy, float radius) {
            this.id = id;
            this.cx = cx;
            this.cy = cy;
            this.radius = radius;
        }
    }

    public final List<Button> buttons = new ArrayList<>();
    public float joyX = 0.15f, joyY = 0.72f, joyRadius = 0.16f, joyDeadzone = 0.12f, joyZone = 0.45f;
    public boolean joyFloating = true;

    public static ControlsLayout defaults() {
        ControlsLayout l = new ControlsLayout();
        float[][] d = {
            // id, x, y, radius (fraction of the shorter screen side)
            {0, 0.90f, 0.62f, 0.095f}, {1, 0.92f, 0.36f, 0.075f}, {2, 0.80f, 0.86f, 0.070f}, {3, 0.70f, 0.88f, 0.060f},
            {4, 0.78f, 0.62f, 0.060f}, {5, 0.80f, 0.42f, 0.060f}, {6, 0.68f, 0.70f, 0.055f}, {7, 0.62f, 0.54f, 0.055f},
            {8, 0.93f, 0.16f, 0.055f}, {9, 0.24f, 0.40f, 0.060f}, {10, 0.50f, 0.08f, 0.045f}
        };
        for (float[] b : d) l.buttons.add(new Button((int) b[0], b[1], b[2], b[3]));
        return l;
    }

    public Button find(int id) {
        for (Button b : buttons) if (b.id == id) return b;
        return null;
    }

    /** {cx, cy, radius, deadzone, floating, zoneWidth} for NativeBridge.touchConfigure. */
    public float[] joystickArray() {
        return new float[] {joyX, joyY, joyRadius, joyDeadzone, joyFloating ? 1f : 0f, joyZone};
    }

    /** Flat {id, cx, cy, radius}* for NativeBridge.touchConfigure. */
    public float[] buttonArray() {
        float[] a = new float[buttons.size() * 4];
        for (int i = 0; i < buttons.size(); i++) {
            Button b = buttons.get(i);
            a[i * 4] = b.id;
            a[i * 4 + 1] = b.cx;
            a[i * 4 + 2] = b.cy;
            a[i * 4 + 3] = b.radius;
        }
        return a;
    }

    public String serialize() {
        StringBuilder s = new StringBuilder();
        s.append(String.format(Locale.ROOT, "joy,%f,%f,%f,%f,%d,%f", joyX, joyY, joyRadius, joyDeadzone,
                joyFloating ? 1 : 0, joyZone));
        for (Button b : buttons) s.append(String.format(Locale.ROOT, ";%d,%f,%f,%f", b.id, b.cx, b.cy, b.radius));
        return s.toString();
    }

    /** Starts from the defaults and applies every well-formed item; damaged items are ignored. */
    public static ControlsLayout parse(String text) {
        ControlsLayout l = defaults();
        if (text == null) return l;
        for (String item : text.split(";")) {
            String[] f = item.split(",");
            try {
                if (f.length == 7 && f[0].equals("joy")) {
                    l.joyX = clamp(f[1], 0f, 1f);
                    l.joyY = clamp(f[2], 0f, 1f);
                    l.joyRadius = clamp(f[3], 0.05f, 0.4f);
                    l.joyDeadzone = clamp(f[4], 0f, 0.6f);
                    l.joyFloating = f[5].trim().equals("1");
                    l.joyZone = clamp(f[6], 0.2f, 0.7f);
                } else if (f.length == 4) {
                    Button b = l.find(Integer.parseInt(f[0].trim()));
                    if (b == null) continue;
                    float x = clamp(f[1], 0f, 1f), y = clamp(f[2], 0f, 1f), r = clamp(f[3], 0.02f, 0.25f);
                    b.cx = x;
                    b.cy = y;
                    b.radius = r;
                }
            } catch (NumberFormatException ignored) {
                // keep the default for a damaged item
            }
        }
        return l;
    }

    private static float clamp(String s, float lo, float hi) {
        float v = Float.parseFloat(s.trim());
        if (Float.isNaN(v)) throw new NumberFormatException("NaN");
        return Math.max(lo, Math.min(hi, v));
    }
}
