package com.bo1zombies.port;

/** Host-JVM tests for the control layout model (no Android classes involved). */
public final class ControlsLayoutTest {
    private static int checks, failures;

    private static void check(boolean cond, String what) {
        checks++;
        if (!cond) {
            failures++;
            System.err.println("  FAIL: " + what);
        }
    }

    public static void main(String[] args) {
        ControlsLayout d = ControlsLayout.defaults();
        check(d.buttons.size() == ControlsLayout.BUTTON_NAMES.length, "one default per button id");
        for (int id = 0; id < ControlsLayout.BUTTON_NAMES.length; id++) check(d.find(id) != null, "button " + id);
        for (ControlsLayout.Button b : d.buttons) check(b.cx >= 0 && b.cx <= 1 && b.cy >= 0 && b.cy <= 1, "on screen");
        check(d.joystickArray().length == 6, "joystick array");
        check(d.buttonArray().length == d.buttons.size() * 4, "button array");

        d.find(0).cx = 0.5f;
        d.joyFloating = false;
        d.joyRadius = 0.2f;
        ControlsLayout r = ControlsLayout.parse(d.serialize());
        check(Math.abs(r.find(0).cx - 0.5f) < 1e-5, "moved button survives a round trip");
        check(!r.joyFloating && Math.abs(r.joyRadius - 0.2f) < 1e-5, "joystick survives a round trip");

        ControlsLayout bad = ControlsLayout.parse("joy,a,b;0,9,9,9;1,NaN,0.5,0.1;99,0.1,0.1,0.1;;garbage");
        check(Math.abs(bad.find(0).cx - 1f) < 1e-5 && bad.find(0).radius <= 0.25f, "out-of-range values are clamped");
        check(bad.find(1).cx == ControlsLayout.defaults().find(1).cx, "NaN item ignored");
        check(bad.buttons.size() == ControlsLayout.BUTTON_NAMES.length, "unknown id ignored");
        check(ControlsLayout.parse(null).buttons.size() == d.buttons.size(), "null gives defaults");

        System.out.println(checks + " checks, " + failures + " failures");
        if (failures != 0) System.exit(1);
    }
}
