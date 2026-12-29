package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public final class FrameQueueTest {
    static FrameAssembler.Frame frame(int id, boolean key) {
        return new FrameAssembler.Frame(id, key, id, 854, 480, new byte[] {(byte) id});
    }

    @Test public void framesWaitInOrderAndOneGoesBackFirst() {
        FrameQueue q = new FrameQueue();
        assertTrue(q.offer(frame(1, true)));
        assertTrue(q.offer(frame(2, false)));
        FrameAssembler.Frame f = q.poll();
        assertEquals(1, f.id());
        q.putBack(f);
        assertEquals(1, q.poll().id());
        assertEquals(2, q.poll().id());
        assertNull(q.poll());
    }

    @Test public void aFullQueueDropsEverythingUntilAKeyframe() {
        FrameQueue q = new FrameQueue();
        for (int i = 1; i <= FrameQueue.MAX; i++) assertTrue(q.offer(frame(i, i == 1)));
        assertFalse(q.offer(frame(5, false)));
        assertNull(q.poll());  // the backlog went with it
        assertFalse(q.offer(frame(6, false)));
        assertTrue(q.offer(frame(7, true)));
        assertTrue(q.offer(frame(8, false)));
        assertEquals(7, q.poll().id());
        assertEquals(8, q.poll().id());
    }

    @Test public void aKeyframeArrivingAtAFullQueueStartsItAgain() {
        FrameQueue q = new FrameQueue();
        for (int i = 1; i <= FrameQueue.MAX; i++) q.offer(frame(i, false));
        assertTrue(q.offer(frame(9, true)));
        assertEquals(9, q.poll().id());
        assertNull(q.poll());
    }

    @Test public void clearForgetsTheSkip() {
        FrameQueue q = new FrameQueue();
        for (int i = 1; i <= FrameQueue.MAX + 1; i++) q.offer(frame(i, false));
        q.clear();
        assertTrue(q.offer(frame(10, false)));
    }
}
