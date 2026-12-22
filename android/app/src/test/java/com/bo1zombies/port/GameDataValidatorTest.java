package com.bo1zombies.port;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Dependency-free tests (run with `java`), so they work on a CI runner and in Termux without Gradle or JUnit. */
public final class GameDataValidatorTest {
    private static int checks, failures;

    private static void check(boolean cond, String what) {
        checks++;
        if (!cond) {
            failures++;
            System.err.println("  FAIL: " + what);
        }
    }

    private static List<String> fullInstall(String prefix) {
        List<String> p = new ArrayList<>();
        for (String z : GameDataValidator.REQUIRED_ZONES) p.add(prefix + "zone/Common/" + z + ".ff");
        p.add(prefix + "zone/Common/dev_mp.ff");
        p.add(prefix + "zone/English/en_zombie_theater.ff");
        p.add(prefix + "main/iw_00.iwd");
        p.add(prefix + "main/iw_01.iwd");
        return p;
    }

    static void completeInstall() {
        GameDataValidator.Report r = GameDataValidator.validate(fullInstall(""), null);
        check(r.status == GameDataValidator.Status.OK, "complete install is OK: " + r.toText());
        check(r.errors.isEmpty(), "no errors");
    }

    static void caseAndBackslashInsensitive() {
        List<String> p = new ArrayList<>();
        for (String s : fullInstall("")) p.add(s.toUpperCase().replace('/', '\\'));
        GameDataValidator.Report r = GameDataValidator.validate(p, null);
        check(r.status == GameDataValidator.Status.OK, "upper case + backslashes accepted: " + r.toText());
    }

    static void languagePrefixedZone() {
        List<String> p = fullInstall("");
        p.remove("zone/Common/ui_mp.ff");
        p.add("zone/English/en_ui_mp.ff");
        GameDataValidator.Report r = GameDataValidator.validate(p, null);
        check(r.status == GameDataValidator.Status.OK, "language-prefixed zone found: " + r.toText());
    }

    static void missingZoneIsReported() {
        List<String> p = fullInstall("");
        p.remove("zone/Common/common_zombie.ff");
        GameDataValidator.Report r = GameDataValidator.validate(p, null);
        check(r.status == GameDataValidator.Status.INCOMPLETE, "incomplete when a required zone is missing");
        check(r.errors.toString().contains("common_zombie"), "names the missing zone: " + r.errors);
    }

    static void noIwd() {
        List<String> p = fullInstall("");
        p.remove("main/iw_00.iwd");
        p.remove("main/iw_01.iwd");
        GameDataValidator.Report r = GameDataValidator.validate(p, null);
        check(r.status == GameDataValidator.Status.INCOMPLETE && r.errors.toString().contains("iwd"), "missing iwd archives flagged");
    }

    static void parentFolderPicked() {
        GameDataValidator.Report r = GameDataValidator.validate(fullInstall("Call of Duty Black Ops/"), null);
        check(r.status == GameDataValidator.Status.WRONG_FOLDER, "parent folder detected");
        check("Call of Duty Black Ops".equals(r.suggestedSubfolder), "suggests the subfolder: '" + r.suggestedSubfolder + "'");
    }

    static void zoneFolderPicked() {
        List<String> p = Arrays.asList("Common/ui_mp.ff", "Common/patch.ff", "Common/patch_mp.ff", "English/en_x.ff");
        GameDataValidator.Report r = GameDataValidator.validate(p, null);
        check(r.status == GameDataValidator.Status.WRONG_FOLDER, "zone folder itself detected");
        check(r.errors.toString().contains("'zone' folder itself"), "explains what to do: " + r.errors);
    }

    static void unrelatedFolderAndEmpty() {
        GameDataValidator.Report r = GameDataValidator.validate(Arrays.asList("DCIM/a.jpg", "Download/b.pdf"), null);
        check(r.status == GameDataValidator.Status.WRONG_FOLDER, "unrelated folder rejected");
        r = GameDataValidator.validate(new ArrayList<String>(), null);
        check(r.status == GameDataValidator.Status.EMPTY, "empty folder reported");
        r = GameDataValidator.validate(null, null);
        check(r.status == GameDataValidator.Status.EMPTY, "null list handled");
    }

    static void truncatedFastfile() {
        Map<String, Long> sizes = new HashMap<>();
        sizes.put("zone/Common/ui_mp.ff", 12L);
        GameDataValidator.Report r = GameDataValidator.validate(fullInstall(""), sizes);
        check(r.status == GameDataValidator.Status.INCOMPLETE && r.errors.toString().contains("damaged"), "tiny fastfile flagged as damaged: " + r.errors);
    }

    static void noZombieMapIsWarningOnly() {
        List<String> p = fullInstall("");
        p.remove("zone/English/en_zombie_theater.ff");
        GameDataValidator.Report r = GameDataValidator.validate(p, null);
        check(r.status == GameDataValidator.Status.OK, "still OK without a map");
        check(r.warnings.toString().contains("zombie"), "warns about the missing map");
    }

    public static void main(String[] args) {
        completeInstall();
        caseAndBackslashInsensitive();
        languagePrefixedZone();
        missingZoneIsReported();
        noIwd();
        parentFolderPicked();
        zoneFolderPicked();
        unrelatedFolderAndEmpty();
        truncatedFastfile();
        noZombieMapIsWarningOnly();
        System.out.println(checks + " checks, " + failures + " failures");
        if (failures != 0) System.exit(1);
    }
}
