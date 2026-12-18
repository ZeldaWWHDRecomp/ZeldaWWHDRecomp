package org.wwhdrecomp.gamepad;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.os.Process;
import android.util.Log;
import java.util.Locale;

/** The GamePad speaker (ios/WWHDGamePad/Speaker.swift): the link thread fills the jitter buffer, an output thread
 *  of its own drains it into a low-latency AudioTrack from the first piece until IDLE_NS without one. */
final class Speaker implements GamePadLink.Sound {
    static final String TAG = "gamepad-speaker";
    static final long IDLE_NS = 2_000_000_000L, STATS_NS = 10_000_000_000L;
    static final int CHUNK = 144;  // frames per write: one game audio frame (3 ms)

    private final JitterBuffer buffer = new JitterBuffer();  // guarded by itself
    private Thread output;
    private long lastPiece;
    private volatile long retryAfter;

    @Override public synchronized void push(Protocol.AudioPiece p) {
        synchronized (buffer) { buffer.push(p); }
        lastPiece = System.nanoTime();
        if (output == null && lastPiece - retryAfter >= 0) {
            output = new Thread(this::play, "gamepad-speaker");
            output.start();
        }
    }

    @Override public synchronized void tick(long now) {
        if (output != null && now - lastPiece > IDLE_NS) output = null;
    }

    @Override public synchronized void reset() {
        output = null;
        synchronized (buffer) { buffer.reset(); }
    }

    private synchronized boolean current() { return output == Thread.currentThread(); }

    private void play() {
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO);
        AudioTrack track = null;
        try {
            int min = AudioTrack.getMinBufferSize(JitterBuffer.RATE, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);
            track = new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build())
                    .setAudioFormat(new AudioFormat.Builder().setSampleRate(JitterBuffer.RATE)
                            .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                    .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                    .setTransferMode(AudioTrack.MODE_STREAM)
                    .setBufferSizeInBytes(Math.max(min, CHUNK * 4 * 2))
                    .build();
            track.setBufferSizeInFrames(4 * CHUNK);
            track.play();
        } catch (RuntimeException e) {
            Log.w(TAG, "cannot start: " + e);
            if (track != null) track.release();
            retryAfter = System.nanoTime() + IDLE_NS;
            synchronized (this) { if (output == Thread.currentThread()) output = null; }
            return;
        }
        int startLevel;
        synchronized (buffer) { startLevel = buffer.buffered(); }
        Log.i(TAG, String.format(Locale.ROOT, "playing the GamePad speaker (%d of %d frames output buffer, %s, %d frames waiting)",
                track.getBufferSizeInFrames(), track.getBufferCapacityInFrames(),
                track.getPerformanceMode() == AudioTrack.PERFORMANCE_MODE_LOW_LATENCY ? "low latency" : "normal latency", startLevel));
        short[] chunk = new short[CHUNK * 2];
        boolean started = false;
        long since = System.nanoTime(), level = 0, pulls = 0, played0, under0, trims0;
        synchronized (buffer) { played0 = buffer.played; under0 = buffer.underruns; trims0 = buffer.trims; }
        while (current()) {
            synchronized (buffer) {
                buffer.pull(CHUNK, chunk);
                level += buffer.buffered();
                pulls++;
            }
            int wrote = track.write(chunk, 0, chunk.length);  // blocks while the output is full
            if (wrote < 0) {
                Log.w(TAG, "output failed (" + wrote + "): starting again with the next piece");
                synchronized (this) { if (output == Thread.currentThread()) output = null; }
                break;
            }
            if (!started && track.getPlaybackHeadPosition() > 0) {
                // what came while the output opened and started would stay as extra latency
                started = true;
                synchronized (buffer) {
                    buffer.trim();
                    trims0 = buffer.trims;
                }
            }
            long now = System.nanoTime();
            if (BuildConfig.DEBUG && now - since >= STATS_NS) {
                synchronized (buffer) {
                    Log.i(TAG, String.format(Locale.ROOT, "%.0f s: %d frames played, %d underruns, %d trims, buffered avg %.1f ms, output underruns %d",
                            (now - since) / 1e9, buffer.played - played0, buffer.underruns - under0, buffer.trims - trims0,
                            level * 1000.0 / pulls / JitterBuffer.RATE, track.getUnderrunCount()));
                    played0 = buffer.played; under0 = buffer.underruns; trims0 = buffer.trims;
                }
                since = now;
                level = pulls = 0;
            }
        }
        track.pause();
        track.flush();
        track.release();
        synchronized (buffer) {
            Log.i(TAG, "stopped (" + buffer.underruns + " underruns, " + buffer.trims + " trims, " + buffer.dropped + " frames dropped)");
        }
    }
}
