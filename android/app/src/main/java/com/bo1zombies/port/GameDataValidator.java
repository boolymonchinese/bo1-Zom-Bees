package com.bo1zombies.port;

import java.util.ArrayList;
import java.util.Collection;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Checks that a user-selected folder looks like a Call of Duty: Black Ops (PC) install that the engine can load.
 * Pure Java (no Android classes) so it is unit-tested on a host JVM.
 *
 * The required zone list comes from the engine's own registry (src/database/db_registry.cpp): the fastfiles the
 * loader asks for before it can reach the main menu. No game files are shipped with the app; this only inspects names
 * and sizes in a folder the user granted access to.
 */
public final class GameDataValidator {
    public enum Status { OK, INCOMPLETE, WRONG_FOLDER, EMPTY }

    public static final class Report {
        public Status status = Status.EMPTY;
        public final List<String> errors = new ArrayList<>();
        public final List<String> warnings = new ArrayList<>();
        public final List<String> info = new ArrayList<>();
        /** When the user picked the wrong level, the path (relative to the picked folder) that should have been picked. */
        public String suggestedSubfolder = "";

        public String toText() {
            StringBuilder sb = new StringBuilder();
            sb.append("Status: ").append(status).append('\n');
            for (String s : errors) sb.append("ERROR: ").append(s).append('\n');
            for (String s : warnings) sb.append("warning: ").append(s).append('\n');
            for (String s : info) sb.append(s).append('\n');
            return sb.toString();
        }
    }

    /** Zones the engine loads at start-up (db_registry.cpp). */
    public static final String[] REQUIRED_ZONES = {
        "ui_mp", "code_pre_gfx_mp", "code_post_gfx_mp", "patch_mp", "code_post_gfx", "patch", "common_zombie", "ui_viewer_mp"
    };
    public static final String[] RECOMMENDED_ZONES = {"dev_mp"};

    private static final long MIN_FASTFILE_BYTES = 1024;

    private GameDataValidator() {}

    /** @param paths relative file paths using '/' (directories are implied); @param sizes optional path -> size in bytes */
    public static Report validate(Collection<String> paths, Map<String, Long> sizes) {
        Report r = new Report();
        if (paths == null || paths.isEmpty()) {
            r.status = Status.EMPTY;
            r.errors.add("The selected folder is empty or could not be listed.");
            return r;
        }

        // Normalise to lower case for matching, keep original case for messages.
        Map<String, String> lowerToOrig = new HashMap<>();
        for (String p : paths) {
            String n = p.replace('\\', '/');
            while (n.startsWith("/")) n = n.substring(1);
            lowerToOrig.put(n.toLowerCase(Locale.ROOT), n);
        }

        // Find the folder level that holds zone/: either "" (correct) or some prefix (user picked a parent), or the
        // user picked zone/ itself (paths start with Common/ or a language folder and end in .ff).
        String zonePrefix = findZonePrefix(lowerToOrig);
        if (zonePrefix == null) {
            if (looksLikeZoneFolder(lowerToOrig)) {
                r.status = Status.WRONG_FOLDER;
                r.errors.add("You selected the 'zone' folder itself. Go up one level and select the game folder that contains 'zone' and 'main'.");
                return r;
            }
            r.status = Status.WRONG_FOLDER;
            r.errors.add("No 'zone' folder was found. Select the Black Ops game folder (the one that contains 'zone' and 'main').");
            r.info.add(lowerToOrig.size() + " files were listed in the selected folder.");
            return r;
        }
        if (!zonePrefix.isEmpty()) {
            r.status = Status.WRONG_FOLDER;
            r.suggestedSubfolder = zonePrefix;
            r.errors.add("The game files are one level deeper. Select the folder '" + zonePrefix + "' instead of this one.");
            return r;
        }

        int ffCount = 0, iwdCount = 0;
        for (String lp : lowerToOrig.keySet()) {
            if (lp.startsWith("zone/") && lp.endsWith(".ff")) ffCount++;
            if (lp.startsWith("main/") && lp.endsWith(".iwd")) iwdCount++;
        }
        r.info.add(ffCount + " fastfiles in zone/, " + iwdCount + " .iwd archives in main/.");

        List<String> missing = new ArrayList<>();
        for (String zone : REQUIRED_ZONES) {
            String found = findZone(lowerToOrig, zone);
            if (found == null) {
                missing.add(zone);
                continue;
            }
            Long size = sizes == null ? null : sizes.get(found);
            if (size != null && size >= 0 && size < MIN_FASTFILE_BYTES) {
                r.errors.add("zone file '" + found + "' is only " + size + " bytes: it looks damaged or incompletely copied.");
            }
        }
        for (String zone : missing) r.errors.add("Missing required fastfile: " + zone + ".ff (zone/Common or zone/<language>).");
        for (String zone : RECOMMENDED_ZONES) {
            if (findZone(lowerToOrig, zone) == null) r.warnings.add("Recommended fastfile not found: " + zone + ".ff.");
        }

        int zombieMaps = 0;
        for (String lp : lowerToOrig.keySet()) {
            if (lp.startsWith("zone/") && lp.endsWith(".ff")) {
                String base = lp.substring(lp.lastIndexOf('/') + 1);
                if (base.startsWith("zombie_") || base.contains("_zombie_")) zombieMaps++;
            }
        }
        if (zombieMaps == 0) r.warnings.add("No zombie_* map fastfiles were found; there is no map to load.");
        else r.info.add(zombieMaps + " zombie-related fastfiles found.");
        if (iwdCount == 0) r.errors.add("No .iwd archives in main/. The engine needs them for materials, sounds and scripts.");

        r.status = r.errors.isEmpty() ? Status.OK : Status.INCOMPLETE;
        return r;
    }

    /** Returns "" when zone/ is at the top, a prefix like "Black Ops" when it is one level down, or null when not found. */
    static String findZonePrefix(Map<String, String> lowerToOrig) {
        boolean top = false;
        String best = null;
        for (Map.Entry<String, String> e : lowerToOrig.entrySet()) {
            String lp = e.getKey();
            if (lp.startsWith("zone/")) { top = true; break; }
            int i = lp.indexOf("/zone/");
            if (i > 0 && lp.endsWith(".ff")) {
                String prefix = e.getValue().substring(0, i);
                if (best == null || prefix.length() < best.length()) best = prefix;
            }
        }
        if (top) return "";
        return best;
    }

    static boolean looksLikeZoneFolder(Map<String, String> lowerToOrig) {
        int ff = 0;
        for (String lp : lowerToOrig.keySet()) {
            if (lp.endsWith(".ff") && (lp.startsWith("common/") || lp.indexOf('/') > 0)) ff++;
        }
        return ff >= 3;
    }

    /** zone/Common/X.ff, zone/<dir>/X.ff or zone/<dir>/<xx>_X.ff, case-insensitive. Returns the original path or null. */
    static String findZone(Map<String, String> lowerToOrig, String zone) {
        String want = zone.toLowerCase(Locale.ROOT) + ".ff";
        for (Map.Entry<String, String> e : lowerToOrig.entrySet()) {
            String lp = e.getKey();
            if (!lp.startsWith("zone/")) continue;
            String rest = lp.substring("zone/".length());
            int slash = rest.indexOf('/');
            if (slash < 0 || rest.indexOf('/', slash + 1) >= 0) continue;   // exactly zone/<dir>/<file>
            String file = rest.substring(slash + 1);
            if (file.equals(want) || (file.length() == want.length() + 3 && file.charAt(2) == '_' && file.endsWith(want) && file.substring(3).equals(want)))
                return e.getValue();
        }
        return null;
    }
}
