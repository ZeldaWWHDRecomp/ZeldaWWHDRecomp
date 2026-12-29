package org.wwhdrecomp.gamepad;

/** The speaker's samples waiting to play, as ios/WWHDGamePad/Speaker.swift's JitterBuffer: fills to target before
 *  playing (again after running out) and drops the oldest down to target past limit. Not thread-safe. */
final class JitterBuffer {
    static final int RATE = 48_000;

    final int target, limit;
    private final short[] ring;
    private int read, count;  // frames (2 samples each)
    private boolean playing, started;
    private int lastSeq;
    int underruns, trims, dropped;
    long played;

    JitterBuffer() { this(RATE * 40 / 1000, RATE * 120 / 1000); }

    JitterBuffer(int target, int limit) {
        this.target = target;
        this.limit = limit;
        ring = new short[(limit + RATE / 10) * 2];
    }

    int buffered() { return count; }

    boolean playing() { return playing; }

    /** out-of-order and repeated pieces are dropped; lost ones are not filled in */
    void push(Protocol.AudioPiece p) {
        if (started && p.seq() - lastSeq <= 0) return;
        started = true;
        lastSeq = p.seq();
        int capacity = ring.length / 2;
        short[] s = p.samples();
        for (int f = 0; f < p.frames(); f++) {
            if (count == capacity) { read = (read + 1) % capacity; count--; dropped++; }
            int w = (read + count) % capacity;
            ring[2 * w] = s != null ? s[2 * f] : 0;
            ring[2 * w + 1] = s != null ? s[2 * f + 1] : 0;
            count++;
        }
        if (count > limit) trim();
    }

    /** drops the oldest frames down to target (also once the output has started: what came while it opened) */
    void trim() {
        int drop = count - target;
        if (drop <= 0) return;
        read = (read + drop) % (ring.length / 2);
        count -= drop;
        dropped += drop;
        trims++;
    }

    /** n frames into out (interleaved left, right): silence while filling up or after running out */
    void pull(int n, short[] out) {
        if (!playing && count >= target) playing = true;
        int capacity = ring.length / 2;
        for (int i = 0; i < n; i++) {
            if (playing && count > 0) {
                out[2 * i] = ring[2 * read];
                out[2 * i + 1] = ring[2 * read + 1];
                read = (read + 1) % capacity;
                count--;
                played++;
            } else {
                out[2 * i] = out[2 * i + 1] = 0;
                if (playing) { playing = false; underruns++; }
            }
        }
    }

    /** a new session: empty, and any sequence number is next */
    void reset() {
        read = count = 0;
        playing = started = false;
    }
}
