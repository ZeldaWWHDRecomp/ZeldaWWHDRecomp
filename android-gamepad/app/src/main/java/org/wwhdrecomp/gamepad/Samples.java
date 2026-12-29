package org.wwhdrecomp.gamepad;

import java.util.Arrays;
import java.util.Locale;

final class Samples {
    private long[] ns = new long[1024];
    private int n;

    synchronized void add(long durationNs) {
        if (n == ns.length) ns = Arrays.copyOf(ns, n * 2);
        ns[n++] = durationNs;
    }

    /** "p50 1.00 p99 2.00 max 3.00 ms (n 100)" (nearest rank), or "none"; then empty */
    synchronized String drain(int... percents) {
        if (n == 0) return "none";
        long[] s = Arrays.copyOf(ns, n);
        Arrays.sort(s);
        StringBuilder b = new StringBuilder();
        for (int p : percents) b.append(String.format(Locale.ROOT, "p%d %.2f ", p, s[(int) Math.ceil(p * n / 100.0) - 1] / 1e6));
        b.append(String.format(Locale.ROOT, "max %.2f ms (n %d)", s[n - 1] / 1e6, n));
        n = 0;
        return b.toString();
    }
}
