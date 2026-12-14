package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertTrue;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.Arrays;
import org.junit.Test;

/** The application element's switches the code depends on (Gradle runs unit tests in the module directory). */
public final class ManifestTest {
    static String element(String name) throws Exception {
        String m = new String(Files.readAllBytes(Paths.get("src/main/AndroidManifest.xml")), StandardCharsets.UTF_8);
        int at = m.indexOf("<" + name);
        return m.substring(at, m.indexOf('>', at));
    }

    static String application() throws Exception { return element("application"); }

    @Test public void backGoesToTheCallbackThatOpensTheMenu() throws Exception {
        assertTrue(application().contains("android:enableOnBackInvokedCallback=\"true\""));
    }

    /** Android 16 keeps the landscape lock on large screens only for games */
    @Test public void aGame() throws Exception {
        assertTrue(application().contains("android:appCategory=\"game\""));
    }

    /** a change of any of these would recreate the activity, and that ends the session */
    @Test public void configurationChangesKeepTheActivity() throws Exception {
        String a = element("activity");
        int at = a.indexOf("android:configChanges=\"") + "android:configChanges=\"".length();
        var kept = Arrays.asList(a.substring(at, a.indexOf('"', at)).split("\\|"));
        for (String c : new String[] {"keyboard", "keyboardHidden", "navigation", "orientation", "screenSize",
                "screenLayout", "smallestScreenSize", "uiMode", "density", "fontScale"})
            assertTrue(c, kept.contains(c));
    }

    /** the pairing tokens and phone id go to no cloud backup and no new phone */
    @Test public void nothingIsBackedUpOrTransferred() throws Exception {
        String a = application();
        assertTrue(a.contains("android:allowBackup=\"false\""));
        assertTrue(a.contains("android:dataExtractionRules=\"@xml/data_extraction_rules\""));
        String rules = new String(Files.readAllBytes(Paths.get("src/main/res/xml/data_extraction_rules.xml")),
                StandardCharsets.UTF_8);
        for (String section : new String[] {"cloud-backup", "device-transfer"}) {
            String s = rules.substring(rules.indexOf("<" + section + ">"), rules.indexOf("</" + section + ">"));
            assertTrue(section, !s.contains("<include"));
            for (String d : new String[] {"root", "file", "database", "sharedpref", "external"})
                assertTrue(section + " " + d, s.contains("<exclude domain=\"" + d + "\" path=\".\" />"));
        }
    }
}
