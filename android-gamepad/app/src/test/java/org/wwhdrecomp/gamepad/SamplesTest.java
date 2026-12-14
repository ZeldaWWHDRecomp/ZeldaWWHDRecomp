package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertEquals;

import org.junit.Test;

public final class SamplesTest {
    @Test public void percentilesByNearestRankThenEmpty() {
        Samples s = new Samples();
        assertEquals("none", s.drain(50));
        for (int ms = 2000; ms >= 1; ms--) s.add(ms * 1_000_000L);
        assertEquals("p50 1000.00 p99 1980.00 max 2000.00 ms (n 2000)", s.drain(50, 99));
        assertEquals("none", s.drain(50));
        s.add(1_500_000L);
        assertEquals("p50 1.50 p95 1.50 max 1.50 ms (n 1)", s.drain(50, 95));
    }
}
