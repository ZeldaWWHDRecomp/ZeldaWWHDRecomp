package org.wwhdrecomp.gamepad;

import android.os.SystemClock;
import android.util.Log;
import java.io.IOException;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.PortUnreachableException;
import java.net.StandardSocketOptions;
import java.nio.ByteBuffer;
import java.nio.channels.DatagramChannel;
import java.nio.channels.SelectionKey;
import java.nio.channels.Selector;
import java.security.SecureRandom;
import java.util.Arrays;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.BooleanSupplier;

/** As ios/WWHDGamePad/GamePadLink.swift. One thread per connection owns the socket and all link state;
 *  the UI reaches it through post(). */
final class GamePadLink {
    enum State { CONNECTING, CONNECTED, LOST, ENTER_CODE, WRONG_CODE, NO_CODE, CHECKING, UNANSWERED, FAILED }

    /** Called on the link thread, only for the current connection. */
    interface Listener {
        /** text: the computer's name (CONNECTED), the target, or what to check (FAILED, Messages); attempts: tries
         *  left (WRONG_CODE) */
        void state(State s, String text, int attempts);
        /** the computer trusts this phone now: keep the token for `label` (Pairing) */
        void paired(String label, byte[] token);
    }

    /** Read on the link thread. */
    interface Source {
        void read(Protocol.Input in);
        Protocol.ControllerInfo info();
    }

    /** Called on the link thread. */
    interface Display {
        void reset();
        /** one whole frame; false: it was not shown, so ask the game for a keyframe */
        boolean show(FrameAssembler.Frame f);
    }

    /** The GamePad speaker. Called on the link thread. */
    interface Sound {
        void push(Protocol.AudioPiece p);
        /** every tick: the output stops a while after the pieces do */
        void tick(long nowNs);
        /** disconnected, a new session, or sound switched off */
        void reset();
    }

    /** The GamePad motor. Called on the link thread. */
    interface Rumble {
        void set(int seq, int level);
        /** every tick: a strength no longer refreshed stops */
        void tick();
        /** disconnected or a new session: still, and any sequence number is next */
        void reset();
    }

    record Address(String host, int port) {}

    static final long TICK_NS = 8_000_000L, HELLO_NS = 500_000_000L, PING_NS = 500_000_000L,
            INFO_NS = 2_000_000_000L, LOST_NS = 3_000_000_000L, STATS_NS = 30_000_000_000L, ANSWER_NS = 5_000_000_000L,
            PAIR_NS = 3_000_000_000L;  // as LOST_NS: on a LAN a Pair's answer takes milliseconds
    /** input packets are this far apart at least: a dragged stick changes the input on every touch event */
    static final long MIN_INPUT_NS = 4_000_000L;

    private final byte[] phoneId;
    private final Source source;
    private final Listener listener;
    private final Display display;
    private final Sound sound;
    private final Rumble rumble;
    private volatile boolean video, audio;
    volatile long tickNs = TICK_NS;  // tests lengthen it, before connect
    volatile long pairNs = PAIR_NS;  // tests shorten it, before connect
    private volatile BooleanSupplier over = () -> false;
    private volatile Connection current;

    /** display: null asks the game for no picture; sound (setAudio turns it on) and rumble: may be null */
    GamePadLink(byte[] phoneId, Source source, Listener listener, Display display, Sound sound, Rumble rumble) {
        this.phoneId = phoneId;
        this.source = source;
        this.listener = listener;
        this.display = display;
        this.sound = sound;
        this.rumble = rumble;
        video = display != null;
    }

    /** "192.168.1.20", "pc.local" or either with ":port"; "[IPv6]:port"; a bare IPv6 address keeps its colons */
    static Address parseAddress(String text) {
        String host = text.trim();
        int port = Protocol.DEFAULT_PORT;
        int colon = host.lastIndexOf(':');
        if (colon >= 0 && (host.indexOf(':') == colon || host.startsWith("["))) {
            try {
                int p = Integer.parseInt(host.substring(colon + 1));
                if (p < 1 || p > 65535) return null;
                port = p;
                host = host.substring(0, colon);
            } catch (NumberFormatException e) {
                if (host.indexOf(':') == colon) return null;
            }
        }
        if (host.startsWith("[") && host.endsWith("]")) host = host.substring(1, host.length() - 1);
        return host.isEmpty() ? null : new Address(host, port);
    }

    /** Replaces any connection. label: what pairing tokens are kept under; token: its token (zero: none). */
    void connect(Address to, String label, String device, String controller, byte[] token) {
        disconnect();
        Connection c = new Connection(to, label, device, controller, token);
        current = c;
        Thread t = new Thread(c, "gamepad-link");
        t.setPriority(Thread.MAX_PRIORITY);  // on Android: nice -8, THREAD_PRIORITY_URGENT_DISPLAY
        t.start();
    }

    void disconnect() {
        Connection c = current;
        current = null;
        if (c != null) c.wake();
    }

    /** over: asked on the link thread before each step; true ends the connection as disconnect() does */
    void endWhen(BooleanSupplier over) { this.over = over; }

    /** any thread: the latest input goes to the game now rather than at the next tick */
    void inputChanged() {
        Connection c = current;
        if (c == null) return;
        c.changed.set(true);
        c.wake();
    }

    void submitCode(int code) {
        post(c -> {
            if (!c.pairingWait || c.checking) return;  // the sixth digit sent it; Done would send it again
            c.checking = true;
            c.lastPair = System.nanoTime();
            c.send(Protocol.pair(c.nonce, phoneId, code));
            c.state(State.CHECKING, c.label, 0);
        });
    }

    /** after an expired or refused code: Hello again, and the computer shows a new one */
    void requestNewCode() {
        post(c -> {
            c.pairingWait = false;
            c.lastHello = System.nanoTime() - HELLO_NS;
            c.state(State.CONNECTING, c.label, 0);
        });
    }

    /** the picture on or off: a Hello with the same nonce tells the game (protocol.h) */
    void setVideo(boolean on) {
        if (display == null) return;
        video = on;
        post(c -> {
            c.assembler = new FrameAssembler();
            if (c.session != 0) c.hello();
        });
    }

    /** the GamePad speaker here or on the computer: a Hello with the same nonce tells the game, which then plays
     *  only the TV mix itself */
    void setAudio(boolean on) {
        if (sound == null) return;
        audio = on;
        post(c -> {
            if (!on) sound.reset();
            if (c.session != 0) c.hello();
        });
    }

    /** the computer is on, though the game is silent: a firewall, or no game listening */
    private static boolean reachable(InetAddress host) {
        try {
            return host.isReachable(1000);
        } catch (IOException e) {
            return false;
        }
    }

    private void post(java.util.function.Consumer<Connection> task) {
        Connection c = current;
        if (c == null) return;
        c.tasks.add(() -> task.accept(c));
        c.wake();
    }

    private final class Connection implements Runnable {
        final Address to;
        final String label, device, controller;
        final ConcurrentLinkedQueue<Runnable> tasks = new ConcurrentLinkedQueue<>();
        final AtomicBoolean changed = new AtomicBoolean();
        volatile Selector selector;
        final int nonce;
        byte[] token;
        DatagramChannel channel;
        int session, seq;
        boolean pairingWait, checking, paired, answered, refused;
        long lastPair, lastWelcome, lastHello, lastPing, lastInfo, lastInput, lastStats;
        final Samples inputGaps = new Samples();
        int keyRequests;
        Protocol.ControllerInfo sentInfo;
        FrameAssembler assembler = new FrameAssembler();

        Connection(Address to, String label, String device, String controller, byte[] token) {
            this.to = to; this.label = label; this.device = device; this.controller = controller; this.token = token;
            int n = 0;
            while (n == 0) n = new SecureRandom().nextInt();
            nonce = n;
        }

        boolean live() { return current == this; }

        void wake() {
            Selector s = selector;
            if (s != null) s.wakeup();
        }

        void state(State s, String text, int attempts) { if (live()) listener.state(s, text, attempts); }

        void send(byte[] b) {
            try {
                channel.write(ByteBuffer.wrap(b));
            } catch (IOException e) {
                // a dropped datagram: the link's timers recover, as for one lost on the air
            }
        }

        @Override public void run() {
            state(State.CONNECTING, label, 0);
            try (DatagramChannel ch = DatagramChannel.open(); Selector sel = Selector.open()) {
                ch.setOption(StandardSocketOptions.SO_RCVBUF, 2 << 20);  // a keyframe arrives as one burst of pieces
                InetAddress host = InetAddress.getByName(to.host());
                ch.connect(new InetSocketAddress(host, to.port()));
                ch.configureBlocking(false);
                ch.register(sel, SelectionKey.OP_READ);
                channel = ch;
                selector = sel;
                long now = System.nanoTime(), next = now, start = now;
                lastWelcome = lastHello = lastPing = lastInfo = now - 10_000_000_000L;
                lastStats = now;
                ByteBuffer buf = ByteBuffer.allocate(2048);
                while (live()) {
                    if (over.getAsBoolean()) {
                        if (live()) current = null;
                        break;
                    }
                    for (Runnable r; (r = tasks.poll()) != null; ) r.run();
                    now = System.nanoTime();
                    if (!answered && now - start >= ANSWER_NS) {
                        fail(refused || reachable(host) ? Messages.Problem.BLOCKED : Messages.Problem.NO_ANSWER, "");
                        break;
                    }
                    if (now - next >= 0) {
                        tick(now);
                        next = Math.max(next + tickNs, now - tickNs);
                        continue;
                    }
                    long wake = next;
                    if (changed.get() && session != 0) {
                        if (inputDue(now)) {
                            info(now);
                            input();
                            continue;
                        }
                        wake = Math.min(next, lastInput + MIN_INPUT_NS);
                    }
                    buf.clear();
                    try {
                        if (ch.read(buf) > 0) {
                            received(Arrays.copyOf(buf.array(), buf.position()));
                            continue;
                        }
                    } catch (PortUnreachableException e) {
                        refused = true;  // nothing listens there yet: keep saying Hello
                    }
                    sel.select(Math.max(1, (wake - now) / 1_000_000));
                    sel.selectedKeys().clear();
                }
                if (session != 0) send(Protocol.bye(session));
            } catch (IOException | RuntimeException e) {
                fail(Messages.problem(e), e.getMessage() != null ? e.getMessage() : e.toString());
            }
            if (current != null && current != this) return;  // a newer connection owns the speaker and motor
            if (sound != null) sound.reset();
            if (rumble != null) rumble.reset();
        }

        void fail(Messages.Problem p, String detail) {
            state(State.FAILED, Messages.failed(p, label, to.port(), detail), 0);
            if (live()) current = null;
        }

        void received(byte[] b) {
            int version = Protocol.version(b);
            // the game speaks another protocol: retrying cannot help. Only while saying Hello (after LOST too):
            // in a session or while pairing, such a datagram is not the game.
            if (session == 0 && !pairingWait && version >= 0 && version != Protocol.VERSION) {
                fail(version > Protocol.VERSION ? Messages.Problem.NEWER_GAME : Messages.Problem.OLDER_GAME,
                        String.valueOf(version));
                return;
            }
            Protocol.VideoPiece v = Protocol.video(b);
            if (v != null) {
                if (video && session != 0 && v.session() == session) video(v);
                return;
            }
            Protocol.AudioPiece a = Protocol.audio(b);
            if (a != null) {
                if (audio && session != 0 && a.session() == session) sound.push(a);
                return;
            }
            Protocol.Rumble m = Protocol.rumble(b);
            if (m != null) {
                if (rumble != null && session != 0 && m.session() == session) rumble.set(m.seq(), m.level());
                return;
            }
            Protocol.Welcome w;
            Protocol.PairingReply pr;
            Protocol.Paired pd;
            if ((w = Protocol.welcome(b)) != null && w.nonce() == nonce) {
                answered = true;
                paired = false;  // a later "no code" is the game's
                long now = System.nanoTime();
                boolean wasConnected = session != 0 && now - lastWelcome < LOST_NS;
                if (w.session() != session) {  // a new session knows no controller yet; its picture starts at a keyframe
                    sentInfo = null;
                    assembler = new FrameAssembler();
                    if (display != null) display.reset();
                    if (sound != null) sound.reset();
                    if (rumble != null) rumble.reset();
                }
                session = w.session();
                lastWelcome = now;
                if (!wasConnected) state(State.CONNECTED, w.host().isEmpty() ? label : w.host(), 0);
            } else if ((pr = Protocol.pairing(b)) != null && pr.nonce() == nonce) {
                if (paired && pr.state() == Protocol.NO_CODE) return;  // a code sent again: the first one paired
                answered = pairingWait = true;
                checking = false;
                State s = pr.state() == Protocol.ENTER_CODE ? State.ENTER_CODE
                        : pr.state() == Protocol.WRONG_CODE ? State.WRONG_CODE : State.NO_CODE;
                state(s, label, pr.attempts());
            } else if ((pd = Protocol.paired(b)) != null && pd.nonce() == nonce) {
                token = pd.token();
                paired = true;
                if (live()) listener.paired(label, token);
                pairingWait = false;
                lastHello = System.nanoTime() - HELLO_NS;
                state(State.CONNECTING, label, 0);
            }
        }

        void video(Protocol.VideoPiece v) {
            FrameAssembler.Result r = assembler.add(v);
            boolean needKey = r.needKey();
            if (r.frame() != null && !display.show(r.frame())) needKey = true;
            if (needKey && assembler.keyRequestDue(System.nanoTime())) {
                keyRequests++;
                send(Protocol.keyframeRequest(session));
            }
        }

        void hello() { send(Protocol.hello(nonce, device, controller, video, audio, phoneId, token)); }

        void tick(long now) {
            if (sound != null) sound.tick(now);
            if (rumble != null) rumble.tick();
            if (session != 0 && now - lastWelcome > LOST_NS) {
                session = 0;
                lastInput = 0;
                state(State.LOST, label, 0);
            }
            if (session == 0) {
                if (pairingWait && checking && now - lastPair >= pairNs) {  // the Pair or its answer was lost
                    checking = false;
                    state(State.UNANSWERED, label, 0);
                }
                if (!pairingWait && now - lastHello >= HELLO_NS) {
                    lastHello = now;
                    hello();
                }
                return;
            }
            info(now);
            if (now - lastPing >= PING_NS) {
                lastPing = now;
                send(Protocol.ping(session, SystemClock.elapsedRealtimeNanos()));
            }
            if (inputDue(now)) input();  // else one went out just now
            if (BuildConfig.DEBUG && now - lastStats >= STATS_NS) {
                lastStats = now;
                Log.i("gamepad-video", "input gap " + inputGaps.drain(50, 99) + ", keyframe requests " + keyRequests);
                keyRequests = 0;
            }
        }

        boolean inputDue(long now) { return lastInput == 0 || now - lastInput >= MIN_INPUT_NS; }

        /** the game hears of a new controller before its input */
        void info(long now) {
            Protocol.ControllerInfo info = source.info();
            if (!info.equals(sentInfo) || now - lastInfo >= INFO_NS) {
                sentInfo = info;
                lastInfo = now;
                send(Protocol.controllerInfo(session, info));
            }
        }

        void input() {
            changed.set(false);  // before the read: a change made meanwhile is sent again
            Protocol.Input in = new Protocol.Input();
            in.seq = ++seq;
            in.timeNs = SystemClock.elapsedRealtimeNanos();
            source.read(in);
            long sent = System.nanoTime();
            if (BuildConfig.DEBUG && lastInput != 0) inputGaps.add(sent - lastInput);  // drained by the debug log
            lastInput = sent;
            send(Protocol.input(session, in));
        }
    }
}
