package com.bo1zombies.port;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** GPU check, fastfile check and logs, with one button to share everything as text. */
public final class DiagnosticsActivity extends Activity {
    private final ExecutorService background = Executors.newSingleThreadExecutor();
    private TextView output;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        LinearLayout root = Ui.column(this);
        Ui.text(this, root, "Diagnostics", 22, Ui.TEXT);
        Ui.button(this, root, "Check GPU and Vulkan", v -> run("Checking the GPU...", this::gpuReport));
        Ui.button(this, root, "Check my game files", v -> run("Reading fastfiles...", this::fileReport));
        Ui.button(this, root, "Check 64-bit memory", v -> run("Checking memory...", this::memoryReport));
        Ui.button(this, root, "Show log", v -> run("Loading log...", this::logReport));
        Ui.button(this, root, "Copy report", v -> copy());
        Ui.button(this, root, "Share report", v -> share());
        output = Ui.text(this, root, "", 12, Ui.TEXT);
        output.setTypeface(Typeface.MONOSPACE);
        output.setTextIsSelectable(true);
        setContentView(Ui.scroll(this, root));
    }

    @Override
    protected void onDestroy() {
        background.shutdown();
        super.onDestroy();
    }

    private interface Task { String run(); }

    private void run(String working, Task task) {
        output.setText(working);
        background.execute(() -> {
            String result;
            try {
                result = header() + task.run();
            } catch (Throwable t) {
                result = header() + "failed: " + t;
            }
            final String text = result;
            runOnUiThread(() -> output.setText(text));
        });
    }

    private String header() {
        String version = "?";
        try {
            version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception ignored) {
            // version stays unknown
        }
        return "bo1port " + version + " on " + Build.MANUFACTURER + " " + Build.MODEL + ", Android "
                + Build.VERSION.RELEASE + "\n\n";
    }

    private String gpuReport() {
        if (!NativeBridge.isLoaded()) return "native library not loaded: " + NativeBridge.loadError();
        return NativeBridge.probeGpu();
    }

    private String memoryReport() {
        if (!NativeBridge.isLoaded()) return "native library not loaded: " + NativeBridge.loadError();
        return NativeBridge.memoryCheck();
    }

    private String fileReport() {
        if (!NativeBridge.isLoaded()) return "native library not loaded: " + NativeBridge.loadError();
        GameFolder folder = GameFolder.get(this);
        if (!folder.hasFolder()) return "No game folder chosen yet.";
        StringBuilder s = new StringBuilder();
        GameDataValidator.Report r = folder.scan();
        s.append(r.toText()).append('\n');
        // One file of each kind the engine needs first, plus one zombie map.
        List<String> wanted = new ArrayList<>();
        String[] names = {"code_pre_gfx_mp", "code_post_gfx_mp", "ui_mp", "common_zombie"};
        List<String> all = folder.fastfiles();
        for (String n : names) {
            for (String p : all) {
                String lp = p.toLowerCase(Locale.ROOT);
                if (lp.endsWith("/" + n + ".ff")) {
                    wanted.add(p);
                    break;
                }
            }
        }
        for (String p : all) {
            String lp = p.toLowerCase(Locale.ROOT);
            if (lp.contains("/zombie_")) {
                wanted.add(p);
                break;
            }
        }
        if (wanted.isEmpty()) return s.append("No fastfiles to check.").toString();
        for (String p : wanted) s.append(NativeBridge.ffInspect(p)).append('\n');
        return s.toString();
    }

    private String logReport() {
        StringBuilder s = new StringBuilder();
        File crash = new File(getFilesDir(), App.CRASH_FILE);
        if (crash.isFile()) {
            try (FileInputStream in = new FileInputStream(crash)) {
                byte[] buf = new byte[(int) Math.min(crash.length(), 32768)];
                int n = in.read(buf);
                s.append("-- last crash --\n").append(new String(buf, 0, Math.max(0, n), StandardCharsets.UTF_8));
            } catch (IOException e) {
                s.append("could not read the crash file: ").append(e.getMessage());
            }
            s.append('\n');
        }
        s.append("-- log --\n").append(NativeBridge.isLoaded() ? NativeBridge.logDump() : NativeBridge.loadError());
        return s.toString();
    }

    private void copy() {
        ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
        cm.setPrimaryClip(ClipData.newPlainText("bo1port report", output.getText()));
        Toast.makeText(this, "Copied", Toast.LENGTH_SHORT).show();
    }

    private void share() {
        Intent i = new Intent(Intent.ACTION_SEND);
        i.setType("text/plain");
        i.putExtra(Intent.EXTRA_TEXT, output.getText().toString());
        startActivity(Intent.createChooser(i, "Share report"));
    }
}
