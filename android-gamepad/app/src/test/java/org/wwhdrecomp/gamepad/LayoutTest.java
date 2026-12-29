package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertTrue;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import org.junit.Test;

public final class LayoutTest {
    @Test public void theTopBarsButtonsAreFullTouchTargets() throws Exception {
        String styles = new String(Files.readAllBytes(Paths.get("src/main/res/values/styles.xml")), StandardCharsets.UTF_8);
        String bar = styles.substring(styles.indexOf("<style name=\"BarButton\""), styles.indexOf("</style>"));
        assertTrue(bar, bar.contains("<item name=\"android:minHeight\">48dp</item>"));
    }
}
