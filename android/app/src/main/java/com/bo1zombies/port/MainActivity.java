package com.bo1zombies.port;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Launcher: pick and validate the game folder, start the engine, open settings, controls and diagnostics. */
public final class MainActivity extends Activity {
    private static final int REQUEST_FOLDER = 1;

    private final ExecutorService background = Executors.newSingleThreadExecutor();
    private TextView engineStatus;
    private TextView dataStatus;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        LinearLayout root = Ui.column(this);
        Ui.text(this, root, "BO1 Zom-Bees: Android port (work in progress)", 22, Ui.TEXT);
        engineStatus = Ui.text(this, root, "", 14, Ui.MUTED);

        Ui.heading(this, root, "Game data");
        dataStatus = Ui.text(this, root, "", 14, Ui.MUTED);
        dataStatus.setTextIsSelectable(true);
        Ui.button(this, root, "Choose game folder", v -> chooseFolder());

        Ui.heading(this, root, "Play");
        Ui.button(this, root, "Start game", v -> startGame());
        Ui.button(this, root, "Graphics and audio settings", v -> startActivity(new Intent(this, SettingsActivity.class)));
        Ui.button(this, root, "Touch controls and controller", v -> startActivity(new Intent(this, ControlsActivity.class)));
        Ui.button(this, root, "Diagnostics and logs", v -> startActivity(new Intent(this, DiagnosticsActivity.class)));

        Ui.heading(this, root, "About");
        Ui.text(this, root, "Unofficial. No game files are included: use your own copy of the PC game.", 13, Ui.MUTED);
        setContentView(Ui.scroll(this, root));

        if (!NativeBridge.isLoaded()) {
            engineStatus.setText("Native library failed to load: " + NativeBridge.loadError());
            engineStatus.setTextColor(Ui.BAD);
        } else if (!NativeBridge.engineLinked()) {
            engineStatus.setText("The game engine is not part of this build yet, so the game cannot be played. "
                    + "This build tests your phone and your game files.");
            engineStatus.setTextColor(Ui.BAD);
        } else {
            engineStatus.setText("Engine included in this build.");
        }
        refreshData();
    }

    @Override
    protected void onDestroy() {
        background.shutdown();
        super.onDestroy();
    }

    private void chooseFolder() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try {
            startActivityForResult(i, REQUEST_FOLDER);
        } catch (Exception e) {
            Toast.makeText(this, "This phone has no folder picker: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_FOLDER || resultCode != RESULT_OK || data == null) return;
        Uri uri = data.getData();
        if (uri == null) return;
        try {
            GameFolder.get(this).remember(uri);
        } catch (SecurityException e) {
            Toast.makeText(this, "Android did not grant access: " + e.getMessage(), Toast.LENGTH_LONG).show();
            return;
        }
        refreshData();
    }

    private void refreshData() {
        final GameFolder folder = GameFolder.get(this);
        if (!folder.hasFolder()) {
            dataStatus.setText("No folder chosen. Pick the folder that contains 'zone' and 'main'.");
            dataStatus.setTextColor(Ui.MUTED);
            return;
        }
        dataStatus.setText("Scanning the folder...");
        dataStatus.setTextColor(Ui.MUTED);
        background.execute(() -> {
            final GameDataValidator.Report r = folder.scan();
            runOnUiThread(() -> {
                dataStatus.setText(folder.folderName() + "\n" + r.toText());
                dataStatus.setTextColor(r.status == GameDataValidator.Status.OK ? Ui.GOOD : Ui.BAD);
            });
        });
    }

    private void startGame() {
        GameDataValidator.Report r = GameFolder.get(this).report();
        if (r == null || r.status != GameDataValidator.Status.OK) {
            Toast.makeText(this, "Choose a complete game folder first.", Toast.LENGTH_LONG).show();
            return;
        }
        startActivity(new Intent(this, GameActivity.class));
    }
}
