package com.bo1zombies.port;

import android.app.Activity;
import android.os.Bundle;
import android.widget.ArrayAdapter;
import android.widget.AdapterView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;

/** Graphics and audio settings. They are passed to the engine when it starts. */
public final class SettingsActivity extends Activity {
    private interface IntSink { void accept(int v); }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        AppSettings s = new AppSettings(this);
        LinearLayout root = Ui.column(this);
        Ui.text(this, root, "Settings", 22, Ui.TEXT);
        Ui.text(this, root, "These take effect in the game once the engine is included in the app.", 13, Ui.MUTED);

        Ui.heading(this, root, "Renderer");
        choice(root, new String[] {"Automatic", "Vulkan", "OpenGL ES"}, new int[] {0, 1, 2}, s.renderer(),
                v -> s.put("renderer", v));

        Ui.heading(this, root, "Frame rate limit");
        choice(root, new String[] {"30", "45", "60", "90", "120", "Unlimited"}, new int[] {30, 45, 60, 90, 120, 0},
                s.fpsLimit(), v -> s.put("fps", v));

        slider(root, "Resolution scale", 25, 100, 5, s.resolutionPercent(), "%", v -> s.put("resolution", v));
        toggle(root, "Shader cache", s.shaderCache(), "shaderCache", s);

        Ui.heading(this, root, "Audio");
        slider(root, "Volume", 0, 100, 5, s.volumePercent(), "%", v -> s.put("volume", v));
        toggle(root, "Low-latency audio", s.lowLatencyAudio(), "lowLatency", s);
        setContentView(Ui.scroll(this, root));
    }

    private void choice(LinearLayout root, String[] labels, int[] values, int current, IntSink sink) {
        Spinner spinner = new Spinner(this);
        ArrayAdapter<String> a = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, labels);
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        spinner.setAdapter(a);
        for (int i = 0; i < values.length; i++) if (values[i] == current) spinner.setSelection(i);
        spinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(AdapterView<?> p, android.view.View v, int pos, long id) {
                sink.accept(values[pos]);
            }
            @Override public void onNothingSelected(AdapterView<?> p) {}
        });
        root.addView(spinner);
    }

    private void slider(LinearLayout root, String label, int min, int max, int step, int current, String unit, IntSink sink) {
        TextView t = Ui.text(this, root, label + ": " + current + unit, 16, Ui.TEXT);
        SeekBar bar = new SeekBar(this);
        bar.setMax((max - min) / step);
        bar.setProgress((current - min) / step);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar b, int progress, boolean fromUser) {
                int v = min + progress * step;
                t.setText(label + ": " + v + unit);
                if (fromUser) sink.accept(v);
            }
            @Override public void onStartTrackingTouch(SeekBar b) {}
            @Override public void onStopTrackingTouch(SeekBar b) {}
        });
        root.addView(bar);
    }

    private void toggle(LinearLayout root, String label, boolean current, String key, AppSettings s) {
        Switch sw = new Switch(this);
        sw.setText(label);
        sw.setTextColor(Ui.TEXT);
        sw.setTextSize(16);
        sw.setChecked(current);
        sw.setOnCheckedChangeListener((b, checked) -> s.put(key, checked));
        root.addView(sw);
    }
}
