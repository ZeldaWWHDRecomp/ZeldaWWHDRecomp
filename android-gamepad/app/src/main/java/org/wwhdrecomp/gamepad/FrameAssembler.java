package org.wwhdrecomp.gamepad;

/** As ios/WWHDGamePad/Video.swift. A frame missing a piece is dropped, and every frame after it until a keyframe
 *  (they refer to the lost one); the game is asked for that keyframe at most every KEY_REQUEST_NS. */
final class FrameAssembler {
    static final long KEY_REQUEST_NS = 250_000_000L;

    /** timeNs: the computer's clock when it was drawn; data: AVCC */
    record Frame(int id, boolean key, long timeNs, int width, int height, byte[] data) {}

    record Result(Frame frame, boolean needKey) {}

    private boolean hasCurrent, hasDone, asked;
    private int current, lastDone;
    private byte[][] pieces = new byte[0][];
    private int have, width, height;
    private boolean key;
    private long time, lastAsk;
    /** a frame was lost: nothing is shown until the next keyframe */
    boolean broken = true;

    Result add(Protocol.VideoPiece p) {
        boolean needKey = false;
        if (hasCurrent && p.frame() != current) {
            if (p.frame() - current < 0) return new Result(null, false);  // an older frame's late piece
            broken = true;                                                 // the current one stays incomplete
            needKey = true;
            hasCurrent = false;
        }
        if (!hasCurrent) {
            if (hasDone && p.frame() - lastDone <= 0) return new Result(null, false);  // already shown
            if (hasDone && p.frame() != lastDone + 1) { broken = true; needKey = true; }  // whole frames missed
            hasCurrent = true;
            current = p.frame();
            pieces = new byte[p.count()][];
            have = 0;
            key = p.key();
            width = p.width();
            height = p.height();
            time = p.timeNs();
        }
        if (p.count() != pieces.length || pieces[p.index()] != null) return new Result(null, needKey);
        pieces[p.index()] = p.payload();
        if (++have != pieces.length) return new Result(null, needKey);
        hasDone = true;
        lastDone = p.frame();
        hasCurrent = false;
        if (broken && !key) return new Result(null, true);
        broken = false;
        int size = 0;
        for (byte[] b : pieces) size += b.length;
        byte[] data = new byte[size];
        int at = 0;
        for (byte[] b : pieces) {
            System.arraycopy(b, 0, data, at, b.length);
            at += b.length;
        }
        pieces = new byte[0][];
        return new Result(new Frame(p.frame(), key, time, width, height, data), needKey);
    }

    boolean keyRequestDue(long nowNs) {
        if (asked && nowNs - lastAsk < KEY_REQUEST_NS) return false;
        asked = true;
        lastAsk = nowNs;
        return true;
    }
}
