package com.bo1zombies.port;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** Small helpers for building the launcher screens in code. */
final class Ui {
    static final int BACKGROUND = Color.rgb(16, 18, 20);
    static final int TEXT = Color.rgb(222, 226, 230);
    static final int MUTED = Color.rgb(150, 158, 166);
    static final int GOOD = Color.rgb(125, 200, 120);
    static final int BAD = Color.rgb(235, 130, 100);

    private Ui() {}

    static int dp(Context c, float v) {
        return Math.round(v * c.getResources().getDisplayMetrics().density);
    }

    static LinearLayout column(Context c) {
        LinearLayout l = new LinearLayout(c);
        l.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(c, 16);
        l.setPadding(pad, pad, pad, pad);
        return l;
    }

    static ScrollView scroll(Context c, View child) {
        ScrollView s = new ScrollView(c);
        s.setBackgroundColor(BACKGROUND);
        s.setFillViewport(true);
        s.addView(child, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        return s;
    }

    static TextView text(Context c, ViewGroup parent, String value, float sp, int color) {
        TextView t = new TextView(c);
        t.setText(value);
        t.setTextSize(sp);
        t.setTextColor(color);
        t.setPadding(0, dp(c, 4), 0, dp(c, 4));
        parent.addView(t);
        return t;
    }

    static TextView heading(Context c, ViewGroup parent, String value) {
        TextView t = text(c, parent, value, 18, TEXT);
        t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setPadding(0, dp(c, 16), 0, dp(c, 4));
        return t;
    }

    static Button button(Context c, ViewGroup parent, String label, View.OnClickListener onClick) {
        Button b = new Button(c);
        b.setText(label);
        b.setAllCaps(false);
        b.setOnClickListener(onClick);
        parent.addView(b, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT));
        return b;
    }
}
