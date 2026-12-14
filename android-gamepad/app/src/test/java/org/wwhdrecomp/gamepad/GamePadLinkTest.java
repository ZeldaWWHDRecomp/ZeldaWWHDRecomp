package org.wwhdrecomp.gamepad;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.SocketAddress;
import java.net.SocketTimeoutException;
import java.util.Arrays;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicLong;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;

public final class GamePadLinkTest {
    static final byte[] ID = ProtocolTest.seq(0), TOKEN = ProtocolTest.seq(0xF0);
    static final int WAIT_MS = 5000;  // ends at the packet; long only for a stalled, loaded runner

    DatagramSocket host;
    SocketAddress phone;
    final LinkedBlockingQueue<String> states = new LinkedBlockingQueue<>();
    volatile byte[] pairedToken;
    GamePadLink.Source source;
    GamePadLink.Listener listener;
    GamePadLink link;

    @Before public void setUp() throws Exception {
        host = new DatagramSocket(0, InetAddress.getLoopbackAddress());
        host.setSoTimeout(WAIT_MS);
        source = new GamePadLink.Source() {
            @Override public void read(Protocol.Input in) {
                in.controller = true;
                in.buttons = Protocol.A | Protocol.D_UP;
                in.lx = 1;
            }
            @Override public Protocol.ControllerInfo info() {
                return new Protocol.ControllerInfo("Pad", "", "Android", "Button A", "Button B", "Button X", "Button Y");
            }
        };
        listener = new GamePadLink.Listener() {
            @Override public void state(GamePadLink.State s, String text, int attempts) { states.add(s + " " + text); }
            @Override public void paired(String label, byte[] token) { pairedToken = token; }
        };
        link = new GamePadLink(ID, source, listener, null, null, null);
    }

    @After public void tearDown() {
        link.disconnect();
        host.close();
    }

    void connect(byte[] token) {
        link.connect(new GamePadLink.Address("127.0.0.1", host.getLocalPort()), "test", "Phone", "", token);
    }

    byte[] receive() throws Exception {
        byte[] buf = new byte[2048];
        DatagramPacket p = new DatagramPacket(buf, buf.length);
        host.receive(p);
        phone = p.getSocketAddress();
        return Arrays.copyOf(buf, p.getLength());
    }

    byte[] receive(int type) throws Exception {
        for (int i = 0; i < 500; i++) {
            byte[] b = receive();
            if (Protocol.type(b) == type) return b;
        }
        throw new AssertionError("no packet of type " + type);
    }

    void reply(byte[] b) throws Exception { host.send(new DatagramPacket(b, b.length, phone)); }

    static int nonce(byte[] hello) { return new Protocol.Reader(hello, 12).u32(); }

    static byte[] welcome(int session, int nonce, String name) {
        Protocol.Writer w = new Protocol.Writer(Protocol.WELCOME, session, 0);
        w.u32(nonce); w.name(name);
        return w.bytes();
    }

    String state() throws Exception {
        String s = states.poll(2, TimeUnit.SECONDS);
        assertNotNull("no state", s);
        return s;
    }

    @Test public void helloWelcomeInputAndBye() throws Exception {
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        byte[] hello = receive(Protocol.HELLO);
        assertArrayEquals(Protocol.hello(nonce(hello), "Phone", "", false, false, ID, new byte[16]), hello);
        assertEquals(0, hello[7]);  // no picture, no sound asked for
        int n = nonce(hello);

        reply(welcome(0x1234, n + 1, "Other"));  // another Hello's: ignored
        reply(welcome(0x1234, n, "Host"));
        assertEquals("CONNECTED Host", state());
        byte[] info = receive(Protocol.CONTROLLER_INFO);
        assertArrayEquals(Protocol.controllerInfo(0x1234,
                new Protocol.ControllerInfo("Pad", "", "Android", "Button A", "Button B", "Button X", "Button Y")), info);
        byte[] input = receive(Protocol.INPUT);
        assertEquals(Protocol.INPUT_SIZE, input.length);
        assertEquals(0x1234, Protocol.session(input));
        Protocol.Reader r = new Protocol.Reader(input, 12);
        assertEquals(1, r.u8());                      // a controller
        r.u8();
        int seq = r.u32();
        assertTrue("seq " + seq, seq >= 1);
        r.u64();
        assertEquals(Protocol.A | Protocol.D_UP, r.u32());
        assertEquals(32767, (short) r.u16());
        assertEquals(seq + 1, new Protocol.Reader(receive(Protocol.INPUT), 14).u32());
        assertEquals(0x1234, Protocol.session(receive(Protocol.PING)));

        // the game restarted: a new session from the same Hello, and the controller is described again
        reply(welcome(0x5678, n, "Host"));
        byte[] next;
        do next = receive(); while (Protocol.session(next) != 0x5678);
        assertEquals(Protocol.CONTROLLER_INFO, Protocol.type(next));

        link.disconnect();
        byte[] bye;
        do bye = receive(); while (Protocol.type(bye) != Protocol.BYE);
        assertArrayEquals(Protocol.bye(0x5678), bye);
        host.setSoTimeout(300);
        try {
            receive();
            throw new AssertionError("sent after Bye");
        } catch (SocketTimeoutException expected) {
        }
        assertNull("state after disconnect", states.poll());
    }

    static byte[] video(int session, int frame, int index, int count, boolean key, int... payload) {
        Protocol.Writer w = new Protocol.Writer(Protocol.VIDEO, session, 0);
        w.u32(frame); w.u16(index); w.u16(count); w.u8(key ? 1 : 0); w.u8(0);
        w.u64(77); w.u16(854); w.u16(480);
        for (int b : payload) w.u8(b);
        return w.bytes();
    }

    @Test public void videoReachesTheDisplayAndLossAsksForAKeyframe() throws Exception {
        LinkedBlockingQueue<Object> shown = new LinkedBlockingQueue<>();
        AtomicBoolean refuse = new AtomicBoolean();
        link = new GamePadLink(ID, source, listener, new GamePadLink.Display() {
            @Override public void reset() { shown.add("reset"); }
            @Override public boolean show(FrameAssembler.Frame f) {
                shown.add(f);
                return !refuse.get();
            }
        }, null, null);
        connect(new byte[16]);
        byte[] hello = receive(Protocol.HELLO);
        assertEquals(Protocol.WANTS_VIDEO, hello[7]);
        int n = nonce(hello);
        reply(welcome(0x1234, n, "Host"));
        assertEquals("reset", shown.poll(2, TimeUnit.SECONDS));
        receive(Protocol.INPUT);  // the Welcome has been taken

        reply(video(0x9999, 1, 0, 1, true, 7));  // another session's: ignored
        reply(video(0x1234, 1, 1, 2, true, 3, 4));
        reply(video(0x1234, 1, 0, 2, true, 1, 2));
        FrameAssembler.Frame f = (FrameAssembler.Frame) shown.poll(2, TimeUnit.SECONDS);
        assertArrayEquals(new byte[] {1, 2, 3, 4}, f.data());
        assertEquals(1, f.id());
        assertEquals(77, f.timeNs());

        // the decoder could not take a frame: a keyframe request
        refuse.set(true);
        reply(video(0x1234, 2, 0, 1, false, 5));
        assertEquals(2, ((FrameAssembler.Frame) shown.poll(2, TimeUnit.SECONDS)).id());
        assertArrayEquals(Protocol.keyframeRequest(0x1234), receive(Protocol.KEYFRAME));
        refuse.set(false);

        // frame 3 loses a piece: frame 4 gives it up and asks again (after the 250 ms gap)
        Thread.sleep(300);
        reply(video(0x1234, 3, 0, 2, false, 6));
        reply(video(0x1234, 4, 0, 1, false, 7));
        assertArrayEquals(Protocol.keyframeRequest(0x1234), receive(Protocol.KEYFRAME));
        reply(video(0x1234, 5, 0, 1, true, 8));
        assertEquals(5, ((FrameAssembler.Frame) shown.poll(2, TimeUnit.SECONDS)).id());
        assertNull(shown.poll());  // frames 3 and 4 never shown

        // the picture off: the same Hello without the flag, and pieces are no longer taken
        link.setVideo(false);
        hello = receive(Protocol.HELLO);
        assertEquals(n, nonce(hello));
        assertEquals(0, hello[7]);
        reply(video(0x1234, 6, 0, 1, true, 9));
        assertNull(shown.poll(300, TimeUnit.MILLISECONDS));
    }

    static byte[] audio(int session, int seq, int... samples) {
        Protocol.Writer w = new Protocol.Writer(Protocol.AUDIO, session, 0);
        w.u32(seq); w.u8(0); w.u8(0); w.u16(samples.length / 2);
        for (int v : samples) w.u16(v);
        return w.bytes();
    }

    @Test public void soundReachesTheSpeakerAndTheSwitchSaysHelloAgain() throws Exception {
        LinkedBlockingQueue<Object> heard = new LinkedBlockingQueue<>();
        AtomicInteger ticks = new AtomicInteger();
        link = new GamePadLink(ID, source, listener, null, new GamePadLink.Sound() {
            @Override public void push(Protocol.AudioPiece p) { heard.add(p.seq()); }
            @Override public void tick(long nowNs) { ticks.incrementAndGet(); }
            @Override public void reset() { heard.add("reset"); }
        }, null);
        link.setAudio(true);
        connect(new byte[16]);
        byte[] hello = receive(Protocol.HELLO);
        assertEquals(Protocol.WANTS_AUDIO, hello[7]);
        int n = nonce(hello);
        reply(welcome(0x1234, n, "Host"));
        assertEquals("reset", heard.poll(2, TimeUnit.SECONDS));  // a new session
        receive(Protocol.INPUT);

        reply(audio(0x9999, 1, 5, 6));  // another session's: ignored
        reply(audio(0x1234, 7, 5, 6));
        assertEquals(7, heard.poll(2, TimeUnit.SECONDS));
        assertTrue(ticks.get() > 0);

        // sound off: the speaker stops, the same Hello without the flag, and pieces are no longer taken
        link.setAudio(false);
        assertEquals("reset", heard.poll(2, TimeUnit.SECONDS));
        hello = receive(Protocol.HELLO);
        assertEquals(n, nonce(hello));
        assertEquals(0, hello[7]);
        reply(audio(0x1234, 8, 5, 6));
        assertNull(heard.poll(300, TimeUnit.MILLISECONDS));

        link.setAudio(true);
        hello = receive(Protocol.HELLO);
        assertEquals(Protocol.WANTS_AUDIO, hello[7]);
        reply(audio(0x1234, 9, 5, 6));
        assertEquals(9, heard.poll(2, TimeUnit.SECONDS));
        link.disconnect();
        assertEquals("reset", heard.poll(2, TimeUnit.SECONDS));
    }

    static byte[] rumble(int session, int seq, int level) {
        Protocol.Writer w = new Protocol.Writer(Protocol.RUMBLE, session, 0);
        w.u32(seq); w.u8(level);
        return w.bytes();
    }

    @Test public void rumbleReachesTheMotorForThisSessionOnly() throws Exception {
        LinkedBlockingQueue<String> felt = new LinkedBlockingQueue<>();
        link = new GamePadLink(ID, source, listener, null, null, new GamePadLink.Rumble() {
            @Override public void set(int seq, int level) { felt.add(seq + ":" + level); }
            @Override public void tick() {}
            @Override public void reset() { felt.add("reset"); }
        });
        connect(new byte[16]);
        int n = nonce(receive(Protocol.HELLO));
        reply(rumble(0x1234, 1, 99));  // before the Welcome: no session yet
        reply(welcome(0x1234, n, "Host"));
        assertEquals("reset", felt.poll(2, TimeUnit.SECONDS));
        receive(Protocol.INPUT);
        reply(rumble(0x9999, 2, 50));  // another session's
        reply(rumble(0x1234, 3, 200));
        assertEquals("3:200", felt.poll(2, TimeUnit.SECONDS));
        reply(welcome(0x5678, n, "Host"));  // the game restarted: still
        assertEquals("reset", felt.poll(2, TimeUnit.SECONDS));
        link.disconnect();
        assertEquals("reset", felt.poll(2, TimeUnit.SECONDS));
        assertNull(felt.poll(300, TimeUnit.MILLISECONDS));
    }

    @Test public void aChangeIsSentAtOnceNotAtTheNextTick() throws Exception {
        AtomicInteger buttons = new AtomicInteger();
        GamePadLink.Source pad = source;
        link = new GamePadLink(ID, new GamePadLink.Source() {
            @Override public void read(Protocol.Input in) { in.buttons = buttons.get(); }
            @Override public Protocol.ControllerInfo info() { return pad.info(); }
        }, listener, null, null, null);
        link.tickNs = 500_000_000L;  // a change right after a tick is then half a second from the next one
        connect(new byte[16]);
        reply(welcome(0x1234, nonce(receive(Protocol.HELLO)), "Host"));
        for (int i = 0; i < 3; i++) {
            receive(Protocol.INPUT);  // a tick's
            buttons.set(1 << i);
            long t0 = System.nanoTime();
            link.inputChanged();
            while (new Protocol.Reader(receive(Protocol.INPUT), 26).u32() != 1 << i) {}
            long ms = (System.nanoTime() - t0) / 1_000_000;
            assertTrue(ms + " ms after the change", ms < link.tickNs / 2_000_000);
        }
    }

    /** a stick dragged on the screen changes the input on every touch event (240 Hz and more): at most one
     *  packet every MIN_INPUT_NS goes out, and the last change still does */
    @Test public void aDragSendsAtMostOneInputEveryFewMs() throws Exception {
        AtomicInteger buttons = new AtomicInteger();
        GamePadLink.Source pad = source;
        link = new GamePadLink(ID, new GamePadLink.Source() {
            @Override public void read(Protocol.Input in) { in.buttons = buttons.get(); }
            @Override public Protocol.ControllerInfo info() { return pad.info(); }
        }, listener, null, null, null);
        link.tickNs = 500_000_000L;  // the ticks out of the way: what goes out is the changes'
        connect(new byte[16]);
        reply(welcome(0x1234, nonce(receive(Protocol.HELLO)), "Host"));
        receive(Protocol.INPUT);
        long t0 = System.nanoTime(), span = 200_000_000L;
        Thread drag = new Thread(() -> {
            for (int i = 1; System.nanoTime() - t0 < span; i++) {
                buttons.set(i);
                link.inputChanged();
                java.util.concurrent.locks.LockSupport.parkNanos(500_000L);
            }
            buttons.set(-1);
            link.inputChanged();
        });
        drag.start();
        int inputs = 0;
        host.setSoTimeout(100);
        try {
            while (true) {
                byte[] b = receive();
                if (Protocol.type(b) != Protocol.INPUT) continue;
                inputs++;
                if (new Protocol.Reader(b, 26).u32() == -1) break;  // the last change arrived
            }
        } catch (SocketTimeoutException e) {
            throw new AssertionError("the last change never went out (" + inputs + " inputs)");
        }
        drag.join();
        long most = span / GamePadLink.MIN_INPUT_NS + 3;
        assertTrue(inputs + " inputs in " + span / 1_000_000 + " ms, at most " + most, inputs <= most);
        assertTrue(inputs + " inputs: changes still go out between ticks", inputs >= 10);
    }

    /** the phone slept through the grace period (Rejoin counts the sleep): the first step after it ends the link */
    @Test public void awayPastTheGracePeriodEndsTheLinkWithoutAnotherHello() throws Exception {
        AtomicLong now = new AtomicLong(5_000_000_000L);
        Rejoin rejoin = new Rejoin(now::get);
        link.endWhen(rejoin::expired);
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        reply(welcome(0x1234, nonce(receive(Protocol.HELLO)), "Host"));
        assertEquals("CONNECTED Host", state());
        rejoin.left();
        now.addAndGet(Rejoin.GRACE_NS - 1);
        receive(Protocol.INPUT);
        now.addAndGet(1);
        assertArrayEquals(Protocol.bye(0x1234), receive(Protocol.BYE));
        host.setSoTimeout(1000);
        try {
            byte[] b = receive();
            throw new AssertionError("sent type " + Protocol.type(b) + " after the grace period");
        } catch (SocketTimeoutException expected) {
        }
        assertNull(states.poll());
    }

    @Test public void helloRepeatsUntilWelcome() throws Exception {
        connect(new byte[16]);
        long t0 = System.nanoTime();
        int n = nonce(receive(Protocol.HELLO));
        assertEquals(n, nonce(receive(Protocol.HELLO)));  // same nonce: the same session if one was lost
        long ms = (System.nanoTime() - t0) / 1_000_000;
        assertTrue("second Hello after " + ms + " ms", ms >= 400 && ms < 1500);
    }

    @Test public void pairing() throws Exception {
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        int n = nonce(receive(Protocol.HELLO));
        Protocol.Writer w = new Protocol.Writer(Protocol.PAIRING, 0, 0);
        w.u32(n); w.u8(Protocol.ENTER_CODE); w.u8(3);
        reply(w.bytes());
        assertEquals("ENTER_CODE test", state());
        // no Hellos while the code is being typed
        host.setSoTimeout(800);
        try {
            byte[] b = receive();
            throw new AssertionError("sent type " + Protocol.type(b) + " while pairing");
        } catch (SocketTimeoutException expected) {
        }
        host.setSoTimeout(WAIT_MS);
        link.submitCode(123_456);
        link.submitCode(123_456);  // the sixth digit, then Done: one Pair
        assertArrayEquals(Protocol.pair(n, ID, 123_456), receive());
        assertEquals("CHECKING test", state());
        host.setSoTimeout(500);
        try {
            byte[] b = receive();
            throw new AssertionError("sent type " + Protocol.type(b) + " while checking");
        } catch (SocketTimeoutException expected) {
        }
        host.setSoTimeout(WAIT_MS);
        assertNull(states.poll());
        // a wrong code: the next one goes
        w = new Protocol.Writer(Protocol.PAIRING, 0, 0);
        w.u32(n); w.u8(Protocol.WRONG_CODE); w.u8(2);
        reply(w.bytes());
        assertEquals("WRONG_CODE test", state());
        link.submitCode(654_321);
        assertArrayEquals(Protocol.pair(n, ID, 654_321), receive());
        assertEquals("CHECKING test", state());
        w = new Protocol.Writer(Protocol.PAIRED, 0, 0);
        w.u32(n); w.bytes16(TOKEN);
        reply(w.bytes());
        assertEquals("CONNECTING test", state());
        assertArrayEquals(TOKEN, pairedToken);
        byte[] hello = receive(Protocol.HELLO);
        assertArrayEquals(TOKEN, Arrays.copyOfRange(hello, hello.length - 16, hello.length));
    }

    int enterCode() throws Exception {
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        int n = nonce(receive(Protocol.HELLO));
        Protocol.Writer w = new Protocol.Writer(Protocol.PAIRING, 0, 0);
        w.u32(n); w.u8(Protocol.ENTER_CODE); w.u8(3);
        reply(w.bytes());
        assertEquals("ENTER_CODE test", state());
        return n;
    }

    static byte[] paired(int nonce) {
        Protocol.Writer w = new Protocol.Writer(Protocol.PAIRED, 0, 0);
        w.u32(nonce); w.bytes16(TOKEN);
        return w.bytes();
    }

    void helloWithToken() throws Exception {
        byte[] hello = receive(Protocol.HELLO);
        assertArrayEquals(TOKEN, Arrays.copyOfRange(hello, hello.length - 16, hello.length));
    }

    @Test public void aCodeWithNoAnswerCanBeSentOnceMore() throws Exception {
        link.pairNs = 1_000_000_000L;
        int n = enterCode();
        link.submitCode(123_456);
        assertArrayEquals(Protocol.pair(n, ID, 123_456), receive());  // lost: the game never answers it
        assertEquals("CHECKING test", state());
        assertEquals("UNANSWERED test", state());
        link.submitCode(123_456);
        link.submitCode(123_456);  // Done twice: one Pair while it is checked
        assertArrayEquals(Protocol.pair(n, ID, 123_456), receive());
        assertEquals("CHECKING test", state());
        host.setSoTimeout(500);
        try {
            byte[] b = receive();
            throw new AssertionError("sent type " + Protocol.type(b) + " while checking");
        } catch (SocketTimeoutException expected) {
        }
        host.setSoTimeout(WAIT_MS);
        reply(paired(n));
        assertEquals("CONNECTING test", state());
        assertArrayEquals(TOKEN, pairedToken);
        helloWithToken();
    }

    @Test public void aLateAnswerToAnUnansweredCodeStillPairs() throws Exception {
        link.pairNs = 300_000_000L;
        int n = enterCode();
        link.submitCode(123_456);
        receive(Protocol.PAIR);
        assertEquals("CHECKING test", state());
        assertEquals("UNANSWERED test", state());
        reply(paired(n));
        assertEquals("CONNECTING test", state());
        helloWithToken();
        reply(welcome(0x1234, n, "Host"));
        assertEquals("CONNECTED Host", state());
    }

    /** the first Pair's Paired came late, after the code went again: the game says "no code" to the second */
    @Test public void noCodeForACodeSentAgainAfterPairingIsIgnored() throws Exception {
        link.pairNs = 300_000_000L;
        int n = enterCode();
        link.submitCode(123_456);
        receive(Protocol.PAIR);
        assertEquals("CHECKING test", state());
        assertEquals("UNANSWERED test", state());
        link.submitCode(123_456);
        receive(Protocol.PAIR);
        assertEquals("CHECKING test", state());
        reply(paired(n));
        assertEquals("CONNECTING test", state());
        helloWithToken();
        Protocol.Writer w = new Protocol.Writer(Protocol.PAIRING, 0, 0);
        w.u32(n); w.u8(Protocol.NO_CODE); w.u8(0);
        reply(w.bytes());
        helloWithToken();  // Hellos go on
        assertNull(states.poll());
        reply(welcome(0x1234, n, "Host"));
        assertEquals("CONNECTED Host", state());
    }

    /** the computer, busy pairing another phone, refuses this phone's new token after the game restarted */
    @Test public void noCodeAfterPairingAndAWelcomeIsSaid() throws Exception {
        link.tickNs = 100_000_000L;  // fewer Inputs to read past while the session is lost
        int n = enterCode();
        link.submitCode(123_456);
        receive(Protocol.PAIR);
        assertEquals("CHECKING test", state());
        reply(paired(n));
        assertEquals("CONNECTING test", state());
        helloWithToken();
        reply(welcome(0x1234, n, "Host"));
        assertEquals("CONNECTED Host", state());
        assertEquals("LOST test", states.poll(GamePadLink.LOST_NS / 1_000_000 + 2000, TimeUnit.MILLISECONDS));
        helloWithToken();
        Protocol.Writer w = new Protocol.Writer(Protocol.PAIRING, 0, 0);
        w.u32(n); w.u8(Protocol.NO_CODE); w.u8(0);
        reply(w.bytes());
        assertEquals("NO_CODE test", state());
    }

    @Test public void unreachableFailsWithoutCrashing() throws Exception {
        link.connect(new GamePadLink.Address("no-such-host.invalid", 1), "nowhere", "Phone", "", new byte[16]);
        assertEquals("CONNECTING nowhere", state());
        assertTrue(state().startsWith("FAILED Cannot find nowhere"));
    }

    @Test public void aComputerThatIsOnButSilentFailsAfterTheWait() throws Exception {
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        receive(Protocol.HELLO);
        assertNull(states.poll(GamePadLink.ANSWER_NS / 1_000_000 - 1000, TimeUnit.MILLISECONDS));
        String s = states.poll(3, TimeUnit.SECONDS);
        assertTrue(s, s != null && s.startsWith("FAILED test is there, but the game does not answer"));
    }

    static byte[] withVersion(byte[] b, int version) {
        b[4] = (byte) version;
        b[5] = (byte) (version >> 8);
        return b;
    }

    void failsOnceWithoutRetrying(String text) throws Exception {
        assertEquals("FAILED " + text, state());
        host.setSoTimeout(100);
        try {
            while (true) receive();  // anything sent before the failure
        } catch (SocketTimeoutException drained) {
        }
        host.setSoTimeout(1200);
        try {
            byte[] b = receive();
            throw new AssertionError("sent type " + Protocol.type(b) + " after the failure");
        } catch (SocketTimeoutException expected) {
        }
        assertNull(states.poll());
        host.setSoTimeout(WAIT_MS);
    }

    @Test public void aGameOfAnotherProtocolVersionIsSaidAndNotRetried() throws Exception {
        String[] texts = {"The game uses a newer GamePad protocol (version 2). Update this app.",
                "The game uses an older GamePad protocol (version 0). Update the game."};
        int[] versions = {2, 0};
        for (int i = 0; i < versions.length; i++) {
            connect(new byte[16]);
            assertEquals("CONNECTING test", state());
            int n = nonce(receive(Protocol.HELLO));
            byte[] stray = withVersion(welcome(0x1234, n, "Host"), versions[i]);
            stray[0] = 'X';
            reply(stray);  // not ours: ignored, Hellos go on
            assertEquals(n, nonce(receive(Protocol.HELLO)));
            assertNull(states.poll());
            reply(withVersion(new Protocol.Writer(Protocol.WELCOME, 0x1234, 0).bytes(), versions[i]));
            failsOnceWithoutRetrying(texts[i]);
        }
        // once the game has answered in our version, a 6-byte datagram claiming another does not end the session
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        reply(welcome(0x1234, nonce(receive(Protocol.HELLO)), "Host"));
        assertEquals("CONNECTED Host", state());
        receive(Protocol.INPUT);
        reply(Arrays.copyOf(withVersion(new Protocol.Writer(Protocol.PING, 0x1234, 0).bytes(), 2), 6));
        assertNull(states.poll(500, TimeUnit.MILLISECONDS));
    }

    /** the game restarted as another version while this phone was connected */
    @Test public void anotherProtocolVersionAfterLostIsSaid() throws Exception {
        link.tickNs = 100_000_000L;  // fewer Inputs to read past while the session is lost
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        reply(welcome(0x1234, nonce(receive(Protocol.HELLO)), "Host"));
        assertEquals("CONNECTED Host", state());
        assertEquals("LOST test", states.poll(GamePadLink.LOST_NS / 1_000_000 + 2000, TimeUnit.MILLISECONDS));
        receive(Protocol.HELLO);
        reply(withVersion(new Protocol.Writer(Protocol.WELCOME, 0x1234, 0).bytes(), 2));
        failsOnceWithoutRetrying("The game uses a newer GamePad protocol (version 2). Update this app.");
    }

    @Test public void aPairingAnswerIsAnAnswer() throws Exception {
        connect(new byte[16]);
        assertEquals("CONNECTING test", state());
        Protocol.Writer w = new Protocol.Writer(Protocol.PAIRING, 0, 0);
        w.u32(nonce(receive(Protocol.HELLO))); w.u8(Protocol.ENTER_CODE); w.u8(3);
        reply(w.bytes());
        assertEquals("ENTER_CODE test", state());
        reply(Arrays.copyOf(withVersion(new Protocol.Writer(Protocol.PING, 0, 0).bytes(), 2), 6));  // not the game
        assertNull(states.poll(GamePadLink.ANSWER_NS / 1_000_000 + 1500, TimeUnit.MILLISECONDS));  // the code takes its time
    }

    @Test public void addresses() {
        assertEquals(new GamePadLink.Address("192.168.1.20", 26770), GamePadLink.parseAddress(" 192.168.1.20 "));
        assertEquals(new GamePadLink.Address("pc.local", 1234), GamePadLink.parseAddress("pc.local:1234"));
        assertEquals(new GamePadLink.Address("fe80::1", 26770), GamePadLink.parseAddress("fe80::1"));
        assertEquals(new GamePadLink.Address("fe80::1", 99), GamePadLink.parseAddress("[fe80::1]:99"));
        assertEquals(new GamePadLink.Address("fe80::1", 26770), GamePadLink.parseAddress("[fe80::1]"));
        assertNull(GamePadLink.parseAddress(""));
        assertNull(GamePadLink.parseAddress(":26770"));
        assertNull(GamePadLink.parseAddress("pc:abc"));
        assertNull(GamePadLink.parseAddress("pc:70000"));
    }

    @Test public void theCodeGoesOnceAllSixDigitsAreTyped() {
        assertEquals(-1, Pairing.code(""));
        assertEquals(-1, Pairing.code("12345"));
        assertEquals(123_456, Pairing.code("123456"));
        assertEquals(7, Pairing.code("000007"));
        assertEquals(-1, Pairing.code("12a456"));
        assertEquals(-1, Pairing.code("1234567"));
    }

    @Test public void hexRoundTrip() {
        assertArrayEquals(TOKEN, Pairing.bytes(Pairing.hex(TOKEN)));
        assertEquals("f0f1", Pairing.hex(new byte[] {(byte) 0xF0, (byte) 0xF1}));
        assertNull(Pairing.bytes("f0f"));
        assertNull(Pairing.bytes("zz"));
    }
}
