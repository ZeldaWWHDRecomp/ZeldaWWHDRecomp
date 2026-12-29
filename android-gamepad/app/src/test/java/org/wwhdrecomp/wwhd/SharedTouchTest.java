package org.wwhdrecomp.wwhd;

import org.junit.Test;

/** The game app's own checks of the shared touch sources (tools/android), run in this build too. */
public final class SharedTouchTest {
    @Test public void layout() { TouchLayoutTest.main(new String[0]); }
    @Test public void presets() { TouchPresetsTest.main(new String[0]); }
    @Test public void stick() { TouchStickTest.main(new String[0]); }
}
