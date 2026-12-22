package com.bo1zombies.port;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Access to the game folder the user picked through the Storage Access Framework. No storage permission is requested:
 * the app can read only the tree the user granted. Only the parts the engine needs (zone/ and main/) are walked.
 */
public final class GameFolder implements FdOpener {
    private static final String PREFS = "gamefolder";
    private static final String KEY_URI = "treeUri";
    private static final int MAX_FILES = 20000;

    private static GameFolder instance;

    private final Context app;
    private final Map<String, String> docIds = new HashMap<>();   // relative path -> document id
    private final Map<String, Long> sizes = new HashMap<>();
    private Uri treeUri;
    private GameDataValidator.Report report;

    private GameFolder(Context context) {
        app = context.getApplicationContext();
        String saved = prefs().getString(KEY_URI, null);
        if (saved != null) treeUri = Uri.parse(saved);
    }

    public static synchronized GameFolder get(Context context) {
        if (instance == null) instance = new GameFolder(context);
        return instance;
    }

    private SharedPreferences prefs() {
        return app.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    public synchronized boolean hasFolder() { return treeUri != null; }

    /** Human-readable name of the picked folder, e.g. "primary:Games/BlackOps". */
    public synchronized String folderName() {
        if (treeUri == null) return "(none)";
        try {
            return DocumentsContract.getTreeDocumentId(treeUri);
        } catch (IllegalArgumentException e) {
            return treeUri.toString();
        }
    }

    public synchronized GameDataValidator.Report report() { return report; }

    /** Stores the folder and keeps read access across restarts. */
    public synchronized void remember(Uri uri) {
        app.getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        treeUri = uri;
        report = null;
        prefs().edit().putString(KEY_URI, uri.toString()).apply();
    }

    /** Lists the folder, validates it and registers the files with the native VFS. Slow; call off the UI thread. */
    public synchronized GameDataValidator.Report scan() {
        docIds.clear();
        sizes.clear();
        if (treeUri == null) {
            report = GameDataValidator.validate(null, null);
            return report;
        }
        try {
            list();
        } catch (Exception e) {
            GameDataValidator.Report r = new GameDataValidator.Report();
            r.errors.add("Could not read the folder (" + e.getClass().getSimpleName() + ": " + e.getMessage()
                    + "). Choose it again.");
            report = r;
            return r;
        }
        report = GameDataValidator.validate(new ArrayList<>(docIds.keySet()), sizes);
        if (NativeBridge.isLoaded()) {
            String[] paths = docIds.keySet().toArray(new String[0]);
            long[] s = new long[paths.length];
            for (int i = 0; i < paths.length; i++) {
                Long v = sizes.get(paths[i]);
                s[i] = v == null ? -1 : v;
            }
            NativeBridge.vfsSetOpener(this);
            NativeBridge.vfsSetEntries(paths, s);
        }
        return report;
    }

    /** Relative paths of the fastfiles found, for diagnostics. */
    public synchronized List<String> fastfiles() {
        List<String> out = new ArrayList<>();
        for (String p : docIds.keySet()) {
            if (p.toLowerCase(Locale.ROOT).endsWith(".ff")) out.add(p);
        }
        java.util.Collections.sort(out);
        return out;
    }

    private static final class Child {
        String id, name;
        boolean dir;
        long size;
    }

    private List<Child> children(String documentId) {
        List<Child> out = new ArrayList<>();
        Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, documentId);
        String[] projection = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
                Document.COLUMN_SIZE};
        ContentResolver resolver = app.getContentResolver();
        try (Cursor c = resolver.query(uri, projection, null, null, null)) {
            while (c != null && c.moveToNext()) {
                Child child = new Child();
                child.id = c.getString(0);
                child.name = c.getString(1);
                child.dir = Document.MIME_TYPE_DIR.equals(c.getString(2));
                child.size = c.isNull(3) ? -1 : c.getLong(3);
                if (child.name != null) out.add(child);
            }
        }
        return out;
    }

    private void add(String path, Child c) {
        if (docIds.size() >= MAX_FILES) return;
        docIds.put(path, c.id);
        sizes.put(path, c.size);
    }

    private void walk(String documentId, String prefix, int depth) {
        for (Child c : children(documentId)) {
            String path = prefix + "/" + c.name;
            if (c.dir) {
                if (depth > 0) walk(c.id, path, depth - 1);
            } else {
                add(path, c);
            }
        }
    }

    private void list() {
        String rootId = DocumentsContract.getTreeDocumentId(treeUri);
        List<Child> dirs = new ArrayList<>();
        boolean foundZone = false;
        for (Child c : children(rootId)) {
            if (!c.dir) {
                add(c.name, c);
            } else if (c.name.equalsIgnoreCase("zone") || c.name.equalsIgnoreCase("main")) {
                if (c.name.equalsIgnoreCase("zone")) foundZone = true;
                walk(c.id, c.name, 2);
            } else {
                dirs.add(c);
            }
        }
        if (foundZone) return;
        // Wrong level picked: look one level down so the validator can say which folder to choose.
        for (int i = 0; i < dirs.size() && i < 40; i++) {
            Child d = dirs.get(i);
            for (Child g : children(d.id)) {
                if (g.dir && (g.name.equalsIgnoreCase("zone") || g.name.equalsIgnoreCase("main"))) {
                    walk(g.id, d.name + "/" + g.name, 2);
                } else if (!g.dir && g.name.toLowerCase(Locale.ROOT).endsWith(".ff")) {
                    add(d.name + "/" + g.name, g);
                }
            }
        }
    }

    /** Called from native code: returns a detached read-only descriptor, or -1. */
    @Override
    public int openFd(String relativePath) {
        String id;
        Uri tree;
        // Not synchronized as a whole: opening can be slow and must not block the UI thread.
        synchronized (this) {
            id = docIds.get(relativePath);
            tree = treeUri;
        }
        if (id == null || tree == null) return -1;
        try {
            ParcelFileDescriptor pfd = app.getContentResolver()
                    .openFileDescriptor(DocumentsContract.buildDocumentUriUsingTree(tree, id), "r");
            return pfd == null ? -1 : pfd.detachFd();
        } catch (Exception e) {
            return -1;
        }
    }
}
