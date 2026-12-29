package org.wwhdrecomp.gamepad;

import java.util.ArrayDeque;

/** Whole frames from the link thread to the decoder's thread, so the link never waits for the codec. At most
 *  MAX wait: a decoder that far behind loses them all, and every frame after them until a keyframe. */
final class FrameQueue {
    static final int MAX = 4;

    private final ArrayDeque<FrameAssembler.Frame> frames = new ArrayDeque<>();
    private boolean skipping;

    /** false: dropped, so ask the game for a keyframe */
    synchronized boolean offer(FrameAssembler.Frame f) {
        if (frames.size() >= MAX) {
            frames.clear();
            skipping = true;
        }
        if (skipping && !f.key()) return false;
        skipping = false;
        frames.add(f);
        return true;
    }

    synchronized FrameAssembler.Frame poll() { return frames.poll(); }

    synchronized void putBack(FrameAssembler.Frame f) { frames.addFirst(f); }

    synchronized void clear() {
        frames.clear();
        skipping = false;
    }
}
