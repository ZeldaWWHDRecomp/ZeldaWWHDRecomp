package org.wwhdrecomp.gamepad;

import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Process;
import android.util.Log;
import android.view.Surface;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayDeque;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Locale;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;

/** A codec opens at a keyframe and again when its SPS, PPS or size change; after a codec error, at the next keyframe.
 *  The codec and its callbacks live on the decoder's own thread: the link thread only hands frames over. */
final class VideoDecoder implements GamePadLink.Display {
    private static final String TAG = "gamepad-video", MIME = MediaFormat.MIMETYPE_VIDEO_AVC;

    private final Handler thread;
    private final FrameQueue frames = new FrameQueue();
    private final AtomicBoolean wantKey = new AtomicBoolean();
    private final HashMap<Long, Long> arrivals = new HashMap<>();  // presentation time (us) -> nanoTime its last piece came
    private final Samples latency = new Samples();
    private final AtomicInteger dropped = new AtomicInteger();
    // the decoder's thread only
    private Surface surface;
    private Codec codec;
    private boolean waitKey;
    private long lastStats = System.nanoTime();

    VideoDecoder() {
        // above normal apps, below the link thread (URGENT_DISPLAY) and the UI and render threads (-10)
        HandlerThread t = new HandlerThread("gamepad-video", Process.THREAD_PRIORITY_DISPLAY);
        t.start();
        thread = new Handler(t.getLooper());
    }

    /** UI thread: where the picture goes; returns once the codec has let go of the old surface */
    void setSurface(Surface s) {
        CountDownLatch done = new CountDownLatch(1);
        if (!thread.post(() -> { close(); surface = s; done.countDown(); })) return;
        try {
            done.await();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    void quit() {
        thread.post(() -> { close(); surface = null; });
        thread.getLooper().quitSafely();
    }

    @Override public void reset() {
        frames.clear();
        thread.post(this::close);
    }

    /** never waits for the codec; false also when the decoder dropped a frame since the last call */
    @Override public boolean show(FrameAssembler.Frame f) {
        long arrived = System.nanoTime();
        if (!frames.offer(f)) {
            dropped.incrementAndGet();
            return false;
        }
        synchronized (arrivals) {
            if (arrivals.size() > 64) arrivals.clear();  // frames the codec never returned
            arrivals.put(f.timeNs() / 1000, arrived);
        }
        thread.post(this::drain);
        return !wantKey.getAndSet(false);
    }

    private void drain() {
        for (FrameAssembler.Frame f; (f = frames.poll()) != null; ) {
            if (!decode(f)) {
                frames.putBack(f);
                return;
            }
        }
    }

    /** false: no input buffer is free yet (a codec just opened hands them out a moment later) */
    private boolean decode(FrameAssembler.Frame f) {
        if (surface == null) return true;  // nothing to show it on: a keyframe is asked for once there is
        if (codec != null && codec.failed) close();
        H264.Access a = H264.split(f.data());
        if (a == null) return drop();
        try {
            if (a.sps() != null && a.pps() != null && (codec == null || f.width() != codec.width
                    || f.height() != codec.height || !Arrays.equals(a.sps(), codec.sps) || !Arrays.equals(a.pps(), codec.pps))) {
                close();
                codec = new Codec(a, f.width(), f.height());
            }
            if (codec == null || (waitKey && !f.key())) return drop();
            Integer i = codec.inputs.poll();
            if (i == null) return false;
            ByteBuffer b = codec.mc.getInputBuffer(i);
            if (b == null) return drop();
            if (b.capacity() < a.picture().length) {
                codec.inputs.addFirst(i);
                return drop();
            }
            waitKey = false;
            b.clear();
            b.put(a.picture());
            codec.mc.queueInputBuffer(i, 0, a.picture().length, f.timeNs() / 1000, 0);
            return true;
        } catch (IOException | RuntimeException e) {  // CodecException, IllegalStateException
            Log.w(TAG, "decoder failed: " + e);
            close();
            return drop();
        }
    }

    private boolean drop() {
        waitKey = true;
        wantKey.set(true);
        dropped.incrementAndGet();
        return true;
    }

    private static final String[] QTI_KEYS = {"vendor.qti-ext-dec-low-latency.enable", "vendor.qti-ext-dec-picture-order.enable"};

    /** a hardware AVC decoder with FEATURE_LowLatency (Qualcomm lists one beside its default), or null */
    private static String lowLatencyDecoder() {
        for (MediaCodecInfo i : new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos()) {
            if (i.isEncoder() || !i.isHardwareAccelerated() || i.isAlias()) continue;
            for (String t : i.getSupportedTypes()) {
                if (!t.equalsIgnoreCase(MIME)) continue;
                MediaCodecInfo.CodecCapabilities c = i.getCapabilitiesForType(MIME);
                if (c.isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_LowLatency)
                        && !c.isFeatureRequired(MediaCodecInfo.CodecCapabilities.FEATURE_SecurePlayback)) return i.getName();
            }
        }
        return null;
    }

    private static String reported(MediaCodec m) {
        StringBuilder b = new StringBuilder();
        for (MediaFormat f : new MediaFormat[] {m.getInputFormat(), m.getOutputFormat()}) {
            for (String k : f.getKeys()) {
                if ((k.contains("low-latency") || k.contains("picture-order")) && b.indexOf(" " + k + "=") < 0)
                    b.append(' ').append(k).append('=').append(f.getInteger(k, -1));
            }
        }
        return b.length() == 0 ? " none" : b.toString();
    }

    private void close() {
        if (codec == null) return;
        codec.mc.release();
        codec = null;
    }

    private final class Codec extends MediaCodec.Callback {
        final MediaCodec mc;
        final byte[] sps, pps;
        final int width, height;
        final ArrayDeque<Integer> inputs = new ArrayDeque<>();
        boolean failed;
        int frames;
        long since = System.nanoTime();

        Codec(H264.Access a, int width, int height) throws IOException {
            sps = a.sps(); pps = a.pps(); this.width = width; this.height = height;
            MediaFormat format = MediaFormat.createVideoFormat(MIME, width, height);
            format.setByteBuffer("csd-0", ByteBuffer.wrap(sps));
            format.setByteBuffer("csd-1", ByteBuffer.wrap(pps));
            format.setInteger(MediaFormat.KEY_PRIORITY, 0);  // realtime
            format.setInteger(MediaFormat.KEY_MAX_INPUT_SIZE, H264.maxInputSize(width, height));
            MediaCodec m;
            try {
                m = open(format, true);
            } catch (IOException | RuntimeException e) {  // createByCodecName throws IOException too
                Log.w(TAG, "low-latency decoding refused (" + e + "): opening a decoder without it");
                m = open(format, false);
            }
            mc = m;
        }

        private MediaCodec open(MediaFormat base, boolean lowLatency) throws IOException {
            MediaFormat format = new MediaFormat(base);
            String name = lowLatency ? lowLatencyDecoder() : null;
            MediaCodec m = name != null ? MediaCodec.createByCodecName(name) : MediaCodec.createDecoderByType(MIME);
            try {
                boolean feature = m.getCodecInfo().getCapabilitiesForType(MIME)
                        .isFeatureSupported(MediaCodecInfo.CodecCapabilities.FEATURE_LowLatency);
                StringBuilder set = new StringBuilder();
                if (lowLatency && feature) {
                    format.setInteger(MediaFormat.KEY_LOW_LATENCY, 1);
                    set.append(' ').append(MediaFormat.KEY_LOW_LATENCY);
                }
                String n = m.getName().toLowerCase(Locale.ROOT);
                if (lowLatency && (n.startsWith("c2.qti") || n.startsWith("omx.qcom"))) {
                    // decode order is display order: the game sends no reordered frames (protocol.h)
                    for (String k : QTI_KEYS) {
                        format.setInteger(k, 1);
                        set.append(' ').append(k);
                    }
                }
                m.setCallback(this, thread);
                m.configure(format, surface, null, 0);
                m.start();
                Log.i(TAG, m.getName() + " " + width + "x" + height + ", FEATURE_LowLatency " + (feature ? "yes" : "no")
                        + ", set:" + (set.length() == 0 ? " none" : set) + ", codec reports:" + reported(m));
                return m;
            } catch (RuntimeException e) {
                m.release();
                throw e;
            }
        }

        @Override public void onInputBufferAvailable(MediaCodec c, int index) {
            if (this != codec) return;
            inputs.add(index);
            thread.post(VideoDecoder.this::drain);  // not from inside the callback: drain may release this codec
        }

        @Override public void onOutputBufferAvailable(MediaCodec c, int index, MediaCodec.BufferInfo info) {
            try {
                c.releaseOutputBuffer(index, true);
            } catch (IllegalStateException e) {
                return;  // released meanwhile
            }
            frames++;
            long now = System.nanoTime();
            Long arrived;
            synchronized (arrivals) { arrived = arrivals.remove(info.presentationTimeUs); }
            if (BuildConfig.DEBUG && arrived != null) latency.add(now - arrived);  // drained by the debug log
            if (BuildConfig.DEBUG && now - lastStats >= 30_000_000_000L) {
                lastStats = now;
                Log.i(TAG, "decode latency " + latency.drain(50, 95) + ", frames dropped " + dropped.getAndSet(0));
            }
            if (now - since >= 5_000_000_000L) {
                if (BuildConfig.DEBUG) Log.i(TAG, String.format(Locale.ROOT, "%.1f frames/s", frames * 1e9 / (now - since)));
                frames = 0;
                since = now;
            }
        }

        @Override public void onError(MediaCodec c, MediaCodec.CodecException e) {
            Log.w(TAG, "codec error: " + e.getDiagnosticInfo());
            failed = true;
        }

        @Override public void onOutputFormatChanged(MediaCodec c, MediaFormat format) {}
    }
}
