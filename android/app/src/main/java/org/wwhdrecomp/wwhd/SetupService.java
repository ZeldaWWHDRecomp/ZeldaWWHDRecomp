package org.wwhdrecomp.wwhd;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.util.Log;
import java.io.File;
import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONArray;
import org.json.JSONObject;

/** One user-visible setup worker, kept separate from the SDL/game process. */
public class SetupService extends Service {
    public static final String RESUME = "org.wwhdrecomp.wwhd.SETUP_RESUME";
    public static final String PAUSE = "org.wwhdrecomp.wwhd.SETUP_PAUSE";
    /** "Continue anyway": skip heat (or battery) pauses for the rest of this setup run. */
    public static final String CONTINUE_HEAT = "org.wwhdrecomp.wwhd.SETUP_CONTINUE_HEAT";
    public static final String CONTINUE_BATTERY = "org.wwhdrecomp.wwhd.SETUP_CONTINUE_BATTERY";
    /** Setup's optional models step for the ready game (the player ticked it after setup; ModelsStep). */
    public static final String RUN_MODELS = "org.wwhdrecomp.wwhd.SETUP_RUN_MODELS";
    /** Job-dir records of the user's choice; kept across service restarts, cleared when the run ends. */
    public static final String HEAT_OVERRIDE = "continue-heat.json";
    public static final String BATTERY_OVERRIDE = "continue-battery.json";
    /**
     * Job-dir record of a heat pause that waits for the user (#277): it survives service restarts
     * (screen off, app in the background, process killed) and goes with Continue, Continue anyway
     * or the end of the run. host.json then carries "cooled" once Continue may end it.
     */
    public static final String HEAT_WAIT = "heat-pause.json";
    private static final int NOTIFICATION = 41;
    private static final String CHANNEL = "setup";
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final SetupPolicy policy = new SetupPolicy();
    private PowerManager power;
    private PowerManager.WakeLock wake;
    private File job;
    /** The job whose recorded heat pause {@link #policy} holds. */
    private File heatJob;
    /** This service's lock on {@link #job}: old-job cleanup leaves a held job alone. */
    private SetupJobCleanup.Hold hold;
    private boolean running;
    private boolean updating;
    private volatile boolean destroyed;
    private int thermal;
    private int temperature = -1;
    /** Hottest CPU/GPU sensor in °C (SetupPolicy.hottestCoreSensor), NaN while unknown. */
    private volatile float hottestCore = Float.NaN;
    private Boolean loggedUnreliable;
    private int battery = -1;
    private boolean charging;
    private String reason;
    private String loggedReason;
    private String lastNotification;
    private long renewed;

    /** An application may supply a service implementation; release uses this service. */
    public interface Host { Class<? extends SetupService> setupServiceClass(); }

    public static void start(Context context, String action) {
        Context application = context.getApplicationContext();
        Class<? extends SetupService> service = application instanceof Host ?
            ((Host)application).setupServiceClass() : SetupService.class;
        context.startForegroundService(new Intent(context, service).setAction(action));
    }

    private final PowerManager.OnThermalStatusChangedListener thermalListener = value -> thermal = value;
    private final BroadcastReceiver batteryListener = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) { updateBattery(intent); }
    };

    private void updateBattery(Intent intent) {
        int level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, -1);
        battery = level >= 0 && scale > 0 ? (int)(100L * level / scale) : -1;
        temperature = intent.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1);
        charging = intent.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0;
    }

    @Override public void onCreate() {
        super.onCreate();
        getSystemService(NotificationManager.class).createNotificationChannel(
            new NotificationChannel(CHANNEL, "Game setup", NotificationManager.IMPORTANCE_LOW));
        power = getSystemService(PowerManager.class);
        thermal = power.getCurrentThermalStatus();
        power.addThermalStatusListener(thermalListener);
        Intent initialBattery = registerReceiver(batteryListener,
                new IntentFilter(Intent.ACTION_BATTERY_CHANGED), Context.RECEIVER_NOT_EXPORTED);
        // Consume the returned sticky snapshot before the first policy tick.
        // Some API 33 images do not immediately deliver it to onReceive.
        if (initialBattery != null) updateBattery(initialBattery);
        wake = power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "wwhd:setup");
        wake.setReferenceCounted(false);
    }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        Notification initial = notification("Preparing setup", false);
        if (Build.VERSION.SDK_INT >= 34) startForeground(NOTIFICATION, initial, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        else startForeground(NOTIFICATION, initial);
        lastNotification = null; // Replace the initial text even when resuming the same phase.
        try {
            String action = intent == null ? null : intent.getAction();
            // an update or a rebuild is for the game the next start plays (also after a choice made by an earlier app);
            // what the player paused stays paused until Resume
            File paused = SetupStore.current(this);
            if (!running && !PAUSE.equals(action) &&
                    (RESUME.equals(action) || paused == null || !new File(paused, "manual-pause.json").exists()))
                AndroidGame.followChoice(this, true);
            File selected = SetupStore.current(this);
            if (selected == null) throw new IOException("Choose a game dump before starting setup");
            if (running && !selected.equals(job)) throw new IOException("Another setup job is still running");
            // An automatic start (the setup screen's recovery check, an update) sent while a run was ending: the
            // run has finished meanwhile (the setup screen saw "preparing models" as the models step's last
            // attempt closed). A finished setup with nothing to rebuild starts nothing.
            File selectedHost = new File(selected, "host.json");
            String finished = action == null && !running && selectedHost.isFile() ?
                SetupStore.read(selectedHost).optString("state") : null;
            if (SetupRecoveryPolicy.automaticStartIsIdle(action, running, finished,
                    "complete".equals(finished) && AndroidGame.needsRebuild(this))) {
                Log.i("wwhd-setup", "setup complete; nothing to start");
                job = selected;
                updateNotification();
                stopForeground(STOP_FOREGROUND_DETACH);
                stopSelf();
                return START_NOT_STICKY;
            }
            job = selected;
            if (hold == null || !hold.job.equals(job)) {
                if (hold != null) { hold.close(); hold = null; }
                hold = SetupJobCleanup.hold(job);
                if (hold == null) throw new IOException("The chosen setup job is in use");
            }
            File previousHost = new File(job, "host.json");
            if (!running) updating = false;
            if (!running && previousHost.isFile()) {
                JSONObject previous = SetupStore.read(previousHost);
                updating = previous.optString("state").equals("complete") ? AndroidGame.needsRebuild(this) :
                    previous.optBoolean("updating");
            }
            if (!job.equals(heatJob)) {
                policy.restoreHeatWait(new File(job, HEAT_WAIT).isFile());
                heatJob = job;
                if (policy.heatWaiting()) Log.i("wwhd-setup", "heat pause restored: waiting for the user");
            }
            if (PAUSE.equals(action)) SetupStore.write(new File(job, "manual-pause.json"), new JSONObject().put("schema", 1));
            if (RESUME.equals(action)) {
                SetupStore.remove(new File(job, "manual-pause.json"));
                if (new File(job, SetupRestartPolicy.STOPPED).exists()) {  // (#999) Continue after the stop: try again
                    SetupStore.remove(new File(job, SetupRestartPolicy.STOPPED));
                    SetupLog.line(this, "Continue: setup tries again after it stopped");
                }
                // Continue on a heat pause: only once the device has cooled down (#277)
                if (policy.continueAfterCooling()) {
                    SetupStore.remove(new File(job, HEAT_WAIT));
                    Log.i("wwhd-setup", "continue after cooling down (" +
                        SetupPolicy.readings(thermal, temperature, hottestCore) + ")");
                }
            }
            if (RUN_MODELS.equals(action) && !running) {
                SetupStore.write(new File(job, ModelsStep.STEP), new JSONObject().put("schema", 1));
                SetupStore.remove(new File(job, ModelsStep.SCREEN));
            }
            if (CONTINUE_HEAT.equals(action) || CONTINUE_BATTERY.equals(action)) {
                SetupStore.write(new File(job, CONTINUE_HEAT.equals(action) ? HEAT_OVERRIDE : BATTERY_OVERRIDE),
                    new JSONObject().put("schema", 1).put("since", System.currentTimeMillis()));
                Log.i("wwhd-setup", "continue anyway: " + (CONTINUE_HEAT.equals(action) ? "heat" : "battery") +
                    " pauses skipped for this setup run (" + SetupPolicy.readings(thermal, temperature, hottestCore) +
                    ", battery " + battery + "%, charging " + charging + ")");
            }
            main.removeCallbacks(tick);
            tick.run();
            return START_STICKY;
        } catch (Exception failure) {
            Log.e("wwhd-setup", "Cannot start setup", failure);
            if (!running) { stopForeground(STOP_FOREGROUND_REMOVE); stopSelf(); }
            return running ? START_STICKY : START_NOT_STICKY;
        }
    }

    private final Runnable tick = new Runnable() {
        @Override public void run() {
            if (destroyed || job == null) return;
            try {
                boolean heatOverride = new File(job, HEAT_OVERRIDE).exists();
                boolean batteryOverride = new File(job, BATTERY_OVERRIDE).exists();
                hottestCore = SetupPolicy.hottestCoreSensor(new File("/sys"));
                // A SEVERE status no temperature backs up is ignored (issue #254, SetupPolicy).
                boolean unreliable = SetupPolicy.thermalStatusUnreliable(thermal, temperature, hottestCore);
                if (!Boolean.valueOf(unreliable).equals(loggedUnreliable)) {
                    if (unreliable || loggedUnreliable != null)
                        Log.i("wwhd-setup", "thermal status " + (unreliable ? "looks unreliable, ignored" : "believed") +
                            " (" + SetupPolicy.readings(thermal, temperature, hottestCore) + ")");
                    loggedUnreliable = unreliable;
                }
                reason = policy.update(thermal, temperature, hottestCore, battery, charging,
                    new File(job, "manual-pause.json").exists(), heatOverride, batteryOverride, android.os.SystemClock.elapsedRealtime());
                // the models step waits for the setup screen (the game can only draw with the screen in front)
                if (reason == null && new File(job, ModelsStep.SCREEN).exists()) reason = ModelsStep.SCREEN_REASON;
                // (#999) stopped after Android ended setup again and again: waits for Continue
                if ("manual".equals(reason) && new File(job, SetupRestartPolicy.STOPPED).exists()) reason = SetupRestartPolicy.REASON;
                logStage();
                if (!java.util.Objects.equals(reason, loggedReason)) {
                    Log.i("wwhd-setup", (reason == null ? "resume" : "pause: " + reason) + " (" +
                        SetupPolicy.readings(thermal, temperature, hottestCore) + ", battery " + battery + "%, charging " + charging +
                        ", continue anyway: heat " + heatOverride + ", battery " + batteryOverride + ")");
                    loggedReason = reason;
                }
                File heatWait = new File(job, HEAT_WAIT);
                if (policy.heatWaiting() && !heatWait.isFile())
                    SetupStore.write(heatWait, new JSONObject().put("schema", 1).put("since", System.currentTimeMillis()));
                else if (!policy.heatWaiting() && heatWait.exists()) SetupStore.remove(heatWait);
                File pause = new File(job, "pause.json");
                if (reason == null) {
                    if (pause.exists()) SetupStore.remove(pause);
                } else if (!pause.isFile() || !reason.equals(SetupStore.read(pause).optString("reason"))) {
                    SetupStore.write(pause, new JSONObject().put("schema", 1).put("reason", reason));
                }
                if (!running && reason == null) launch();
                if (!running && reason != null) host("paused", reason, SetupRestartPolicy.REASON.equals(reason) ?
                    SetupStore.read(new File(job, SetupRestartPolicy.STOPPED)).optString("message", null) : null);
                if (running && android.os.SystemClock.elapsedRealtime() - renewed > 60000) holdWake();
                updateNotification();
            } catch (Exception failure) {
                Log.e("wwhd-setup", "Cannot update setup controls", failure);
                // Stop launching work when durable control writes fail.
                if (!running) { stopForeground(STOP_FOREGROUND_REMOVE); stopSelf(); return; }
            }
            main.postDelayed(this, 1000);
        }
    };

    private void holdWake() {
        wake.acquire(10 * 60 * 1000L);
        renewed = android.os.SystemClock.elapsedRealtime();
    }

    private String loggedStage;
    /** (#999) Setup's stage changes into setup.log, with the setup worker's memory high-water marks so far. */
    private final java.util.Set<String> loggedDone = new java.util.HashSet<>();
    private static long[] memory(JSONObject resources) {
        return resources == null ? null : new long[] {resources.optLong("worker_peak_rss_bytes"), resources.optLong("largest_reaped_child_peak_rss_bytes")};
    }
    private void logStage() {
        try {
            File progress = new File(job, "state.json");
            if (!running) return;
            if (!progress.isFile()) return;
            JSONObject state = SetupStore.read(progress);
            // every stage the setup worker finished since the last look (its "stages" record: the tick looks once a second,
            // a quick stage starts and ends between two looks), then the stage it is at now
            JSONObject stages = state.optJSONObject("stages");
            if (stages != null) {
                java.util.Iterator<String> names = stages.keys();
                while (names.hasNext()) {
                    String name = names.next();
                    JSONObject done = stages.optJSONObject(name);
                    if (done == null || !loggedDone.add(name)) continue;
                    SetupLog.line(this, SetupRestartPolicy.stageLine(name, done.optString("state", "complete"),
                        memory(done.optJSONObject("resources"))));
                }
            }
            JSONObject event = state.optJSONObject("last_event");
            if (event == null || !event.has("stage")) return;
            String now = event.optString("stage") + " " + event.optString("state", "");
            if (now.equals(loggedStage) || event.optString("state", "").isEmpty() || loggedDone.contains(event.optString("stage"))) return;
            loggedStage = now;
            SetupLog.line(this, SetupRestartPolicy.stageLine(event.optString("stage"), event.optString("state", ""),
                memory(state.optJSONObject("resources_latest"))));
        } catch (Exception failure) {
            Log.w("wwhd-setup", "setup.log: cannot read the stage", failure);  // (the emulator run logged no stage lines)
        }
    }

    /** (#999) The stage the job was at when its last run ended ("" unknown): the setup worker's last event. */
    private static String lastStage(File active) {
        try {
            JSONObject event = SetupStore.read(new File(active, "state.json")).optJSONObject("last_event");
            return event == null ? "" : event.optString("stage", "");
        } catch (Exception e) {
            return "";
        }
    }

    static SetupRestartPolicy.Record restarts(File active) {
        try {
            File f = new File(active, SetupRestartPolicy.RESTARTS);
            if (!f.isFile()) return null;
            JSONObject value = SetupStore.read(f);
            return new SetupRestartPolicy.Record(value.optString("stage"), value.optInt("kills"));
        } catch (Exception e) {
            return null;
        }
    }

    /**
     * (#999) Before a run: a run mark left in the job is a run Android ended (low memory, a vendor's battery saver or
     * autostart limits). It is said in setup.log with Android's record of why and the last lines of the stage's log, and
     * counted; after SetupRestartPolicy.MAX_KILLS in the same stage setup stops restarting by itself (false: no run now).
     */
    private boolean checkPreviousRun(File active) throws Exception {
        File mark = new File(active, SetupRestartPolicy.ACTIVE);
        if (!mark.isFile()) {
            File previous = new File(active, "host.json");
            String state = previous.isFile() ? SetupStore.read(previous).optString("state") : "";
            if (state.isEmpty() || state.equals("complete") || state.equals("failed")) SetupLog.newRun(this);
            return true;
        }
        long started = 0;
        try { started = SetupStore.read(mark).optLong("started"); } catch (Exception ignored) { }
        String stage = lastStage(active);
        SetupRestartPolicy.Record record = SetupRestartPolicy.afterKill(restarts(active), stage);
        SetupStore.write(new File(active, SetupRestartPolicy.RESTARTS),
            new JSONObject().put("schema", 1).put("stage", record.stage).put("kills", record.kills));
        String[] why = SetupLog.lastExit(this, started);
        String label = stage.isEmpty() ? "getting setup ready" : SetupPresentation.stageLabel(stage);  // (no stage yet: the preparing step)
        SetupLog.line(this, "the previous setup run was ended by Android during \u201c" + label + "\u201d (" + record.kills +
            " in a row in this stage; " + (why[1].isEmpty() ? "Android kept no record of why" : why[1]) + ")");
        File stageLog = SetupLog.newestLog(new File(active, "checkpoints"));
        if (stageLog != null) SetupLog.line(this, "last lines of " + stageLog.getName() + ":\n" + SetupLog.tail(stageLog, 30));
        SetupStore.remove(mark);
        if (!SetupRestartPolicy.stops(record)) return true;
        String message = SetupRestartPolicy.message(record, label, why[0]);
        SetupStore.write(new File(active, "manual-pause.json"), new JSONObject().put("schema", 1));
        SetupStore.write(new File(active, SetupRestartPolicy.STOPPED), new JSONObject().put("schema", 1)
            .put("stage", record.stage).put("kills", record.kills).put("message", message));
        SetupLog.line(this, "setup stopped restarting by itself: " + message.replace('\n', ' '));
        host("paused", SetupRestartPolicy.REASON, message);
        return false;
    }

    private void launch() throws Exception {
        final File active = job;
        if (!checkPreviousRun(active)) {
            reason = SetupRestartPolicy.REASON;
            updateNotification();
            return;
        }
        loggedDone.clear();
        loggedStage = null;
        SetupStore.write(new File(active, SetupRestartPolicy.ACTIVE), new JSONObject().put("schema", 1)
            .put("started", System.currentTimeMillis()).put("pid", android.os.Process.myPid()));
        SetupRestartPolicy.Record chain = restarts(active);
        SetupLog.line(this, "setup run starts (app " + BuildConfig.VERSION_NAME + ", Android " + Build.VERSION.RELEASE + ", " +
            Build.MANUFACTURER + " " + Build.MODEL + (chain == null ? "" : "; after " + chain.kills + " end(s) by Android in " +
            (chain.stage.isEmpty() ? "the preparing step" : chain.stage)) + ")");
        host("preparing", null, null);
        running = true;
        holdWake();
        worker.execute(() -> {
            final long started = System.currentTimeMillis();
            boolean paused = false;
            Exception error = null;
            try {
                checkPause(active);
                if (new File(active, ModelsStep.STEP).isFile() && modelsReady()) {
                    // the build is ready and active: only the models step is left (it continues where it stopped)
                    host("complete", null, runModels(active));
                    throw new Finished();
                }
                if (!new File(active, "job.json").isFile()) host("importing", null, null);
                JSONObject configuration = SetupImport.prepare(this, active, new SetupImport.Control() {
                    @Override public void checkpoint() throws Exception { checkPause(active); }
                    @Override public void progress(long copied, long total, int complete, int files) throws Exception {
                        SetupStore.write(new File(active, "import-progress.json"), new JSONObject().put("schema", 1)
                            .put("copied", copied).put("total", total).put("complete", complete).put("files", files));
                    }
                });
                host("preparing", null, null);
                if (configuration.getInt("schema") != 1) throw new IOException("Unsupported setup job version");
                configuration.put("compiler", AndroidToolchain.prepare(this, () -> checkPause(active)));
                checkPause(active);
                String kind = configuration.getJSONObject("input").getString("kind");
                boolean seedImport = configuration.getJSONObject("input").has("seed_import");
                if (kind.equals("installed") || seedImport) configuration.put("randomize", AndroidRandomizer.prepare(this));
                else if (!kind.equals("folder")) configuration.put("extractor", AndroidExtractor.prepare(this));
                String revision = EmbeddedPython.checksum(this, "python-source.zip", () -> checkPause(active));
                // the APK's native Yaz0 decoder for shader preparation (shaderprep.py; android/build_native.sh)
                File yaz0 = new File(getApplicationInfo().nativeLibraryDir, "libyaz0.so");
                if (yaz0.isFile()) configuration.put("yaz0", yaz0.getAbsolutePath());
                // the setup's Code mods switch: game code with mod support (read at every start, so a
                // changed choice rebuilds)
                configuration.put("code_mods", AndroidGame.codeModsChosen(this));
                // setup's choice of game version (GameVersion; tools/android/ondevice_setup.py): the recompiled or the
                // decomp version (tools/android/decomp_android.py: fast mode, the same code-mod choice), or for an
                // install from before the choice both (a randomized game builds the recompiled version only)
                String version = AndroidGame.chosenVersion(this);
                configuration.put("game_version", version).put("decomp", !version.equals(GameVersion.RECOMP));
                configuration.put("port_revision", revision).put("jobs", compileJobs())
                    .put("shader_cache_root", AndroidUserDirectories.shaderPrebuild(getExternalFilesDir(null)).getAbsolutePath());
                SetupStore.write(new File(active, "job.json"), configuration);
                checkPause(active);
                host("running", null, null);
                executeBuild(new File(active, "job.json"));
                checkPause(active);
                JSONObject status = SetupStore.read(new File(active, "state.json"));
                if (status.getString("state").equals("paused")) throw new Pause();
                if (!status.getString("state").equals("ready_to_activate")) throw new IOException("Setup did not finish building");
                JSONObject ready = SetupStore.read(new File(active, "ready.json"));
                if (ready.getInt("schema") != 1 || !ready.getString("port_revision").equals(revision) ||
                    !ready.getString("compiler_identity").equals(configuration.getJSONObject("compiler").getString("identity")) ||
                    ready.optBoolean("code_mods", false) != configuration.getBoolean("code_mods") ||
                    !ready.optString("game_version", GameVersion.RECOMP).equals(version) ||
                    ready.optBoolean("decomp_only", false) != version.equals(GameVersion.DECOMP))
                    throw new IOException("Completed build belongs to different setup inputs");
                if (!active.equals(SetupStore.current(this))) throw new IOException("The selected setup job changed");
                if (AndroidGame.choiceMoved(this, active)) {
                    // (its own build is made the next time setup starts: followChoice)
                    Log.i("wwhd-setup", "another game was chosen while this one was built: the choice stays");
                    host("complete", null, null);
                    throw new Finished();
                }
                host("activating", null, null);
                checkPause(active);
                JSONObject randomized = ready.optJSONObject("randomizer");
                // the decomp version: its library is the game (ready "library" = "decomp" library); both: the second
                // library's result (an error leaves the recompiled game ready)
                AndroidGame.activate(this, new File(ready.getString("library")), new File(ready.getString("game")),
                    configuration.getBoolean("code_mods"), randomized != null ? new File(randomized.getString("files")) : null,
                    version.equals(GameVersion.DECOMP) ? ready.getJSONObject("decomp") :
                    !version.equals(GameVersion.BOTH) || randomized != null ? null :
                        ready.has("decomp") ? ready.getJSONObject("decomp") :
                        new JSONObject().put("error", "This setup cannot build the decomp version"),
                    version);
                JSONObject shaders = ready.optJSONObject("shader_prebuild");
                String message = null;
                boolean prepared = shaders != null && shaders.optString("status").equals("ready");
                if (shaders != null && shaders.optString("status").equals("warm_pending")) {
                    File result = new File(active, "shader-warm-result.json");
                    if (result.isFile() && !result.delete()) throw new IOException("Cannot replace shader preparation result");
                    host("warming shaders", null, null);
                    long deadline = android.os.SystemClock.elapsedRealtime() + 300000;
                    while (!result.isFile() && android.os.SystemClock.elapsedRealtime() < deadline) {
                        checkPause(active);
                        Thread.sleep(200);
                    }
                    prepared = result.isFile() && SetupStore.read(result).optString("status").equals("ready");
                    if (!prepared) message = "Shader preparation skipped or failed; shaders will compile during play.";
                }
                // the optional models step: the game draws its models hidden behind setup's progress screen; without
                // prepared shaders (no template, the warm failed) it cannot run, and setup says so
                if (AndroidGame.modelsChosen(this)) {
                    if (prepared) {
                        SetupStore.write(new File(active, ModelsStep.STEP), new JSONObject().put("schema", 1));
                        String models = runModels(active);
                        if (models != null) message = models;
                    } else {
                        message = ModelsStep.skipped(message != null ? message :
                            shaders == null ? null : shaders.optString("message", null));
                    }
                }
                host("complete", null, message);
                SetupKeyAccess.cleanupCompleted(active);
            } catch (Finished done) { /* only the models step ran */ }
            catch (Pause requested) { paused = true; }
            catch (Exception failure) {
                error = failure;
                try {
                    JSONObject status = SetupStore.read(new File(active, "state.json"));
                    if (status.optString("state").equals("failed") && status.optDouble("updated", 0) * 1000 >= started)
                        error = new IOException(status.optString("error", failure.toString()));
                } catch (Exception ignored) { }
            }
            final boolean wasPaused = paused;
            final Exception failure = error;
            main.post(() -> finished(wasPaused, failure));
        });
    }

    private static final class Pause extends Exception { }
    private static final class Finished extends Exception { }

    /** The active build is the one this setup made and needs no rebuild: the models step can draw with it. */
    private boolean modelsReady() {
        return new File(AndroidGame.storage(this), "active.json").isFile() && !AndroidGame.needsRebuild(this);
    }

    /**
     * Setup's optional models step (ModelsStep; tools/android/android_models.py). Returns the message for the
     * setup screen (null: done), or pauses (heat, battery, Pause, the setup screen left: Pause).
     */
    private String runModels(File active) throws Exception {
        // the request of an attempt that ended with the app (closed, stopped) goes first: with only its "launched"
        // mark removed, the setup screen would start that old attempt once more (it refuses to run, after seconds)
        for (String name : new String[] {ModelsStep.ATTEMPT, ModelsStep.CANCEL, ModelsStep.RESULT, ModelsStep.SCREEN,
                ModelsStep.LAUNCHED})
            SetupStore.remove(new File(active, name));
        checkPause(active);
        AndroidGame.Selection selection = AndroidGame.selected(this);
        if (selection == null || selection.game == null) {
            SetupStore.remove(new File(active, ModelsStep.STEP));
            return "Model preparation needs the game set up on this device.";
        }
        host(ModelsStep.STATE, null, null);
        JSONArray arguments = new JSONArray().put("--job").put(active.getAbsolutePath())
            .put("--game").put(selection.game.getAbsolutePath())
            .put("--cache-root").put(AndroidUserDirectories.shaderPrebuild(getExternalFilesDir(null)).getAbsolutePath());
        try {
            EmbeddedPython.execute(this, "android_models", arguments.toString(), () -> checkPause(active));
        } catch (Pause requested) {
            throw requested;
        } catch (Exception failure) {  // the game and its prepared shaders stay usable
            Log.e("wwhd-setup", "models step failed", failure);
        }
        JSONObject result = new File(active, ModelsStep.RESULT).isFile() ? SetupStore.read(new File(active, ModelsStep.RESULT)) : new JSONObject();
        ModelsStep.Outcome outcome = ModelsStep.outcome(result.optString("status"), result.optString("reason"));
        Log.i("wwhd-setup", "models step: " + outcome + " (" + result + ")");
        switch (outcome) {
            case WAIT_FOR_SCREEN:
                SetupStore.write(new File(active, ModelsStep.SCREEN), new JSONObject().put("schema", 1)
                    .put("reason", result.optString("reason")));
                throw new Pause();
            case PAUSED:
                throw new Pause();
            case CANCELLED:
                // what was prepared is kept; ticking the step again continues it
                SetupStore.remove(new File(active, ModelsStep.STEP));
                AndroidGame.chooseModels(this, false);
                return "Model preparation stopped. What it prepared is kept; tick \u201cPrepare model shaders\u201d to continue.";
            case DONE:
                SetupStore.remove(new File(active, ModelsStep.STEP));
                return null;
            default:
                SetupStore.remove(new File(active, ModelsStep.STEP));
                return "Model preparation stopped early; the game is ready and compiles those shaders during play.";
        }
    }
    /** The release service always invokes the validating production entry point. */
    protected void executeBuild(File configuration) throws Exception {
        executePythonBuild("ondevice_setup", configuration);
    }

    protected final void executePythonBuild(String module, File configuration) throws Exception {
        JSONArray arguments = new JSONArray().put("--job").put(configuration.getPath());
        java.util.ArrayList<android.os.ParcelFileDescriptor> descriptors = new java.util.ArrayList<>();
        try {
            File active = configuration.getParentFile();
            JSONObject value = SetupStore.read(configuration);
            if (value.getJSONObject("input").optString("kind").equals("image")) {
                java.util.Map<String, android.os.ParcelFileDescriptor> opened = SetupKeyRecoveryPolicy.openBoth(
                    key -> SetupKeyAccess.open(this, active, value, key));
                descriptors.addAll(opened.values());
                for (java.util.Map.Entry<String, android.os.ParcelFileDescriptor> entry : opened.entrySet())
                    arguments.put("--" + entry.getKey() + "-key-fd").put(Integer.toString(entry.getValue().getFd()));
            }
            EmbeddedPython.execute(this, module, arguments.toString(), () -> checkPause(configuration.getParentFile()));
        } finally {
            for (android.os.ParcelFileDescriptor descriptor : descriptors) descriptor.close();
        }
    }

    /** Parallel compiler processes for this phone (SetupPolicy.compileJobs). */
    private int compileJobs() {
        android.app.ActivityManager activities = (android.app.ActivityManager) getSystemService(Context.ACTIVITY_SERVICE);
        android.app.ActivityManager.MemoryInfo memory = new android.app.ActivityManager.MemoryInfo();
        boolean lowRam = true;
        if (activities != null) { activities.getMemoryInfo(memory); lowRam = activities.isLowRamDevice(); }
        PowerManager power = (PowerManager) getSystemService(Context.POWER_SERVICE);
        int reported = power != null && Build.VERSION.SDK_INT >= 29 ? power.getCurrentThermalStatus() : 0;
        int thermal = SetupPolicy.trustedThermal(reported, temperature, hottestCore);
        int jobs = SetupPolicy.compileJobs(Runtime.getRuntime().availableProcessors(), memory.availMem, lowRam, thermal);
        // (#999) after Android ended a compile for memory: one compiler process (the stage's peak) until setup finishes
        int lowered = SetupRestartPolicy.compileJobs(jobs, job == null ? null : restarts(job));
        if (lowered != jobs) SetupLog.line(this, "compile workers " + lowered + " instead of " + jobs + ": Android ended the last compile");
        jobs = lowered;
        Log.i("wwhd-setup", "compile workers " + jobs + " (cores " + Runtime.getRuntime().availableProcessors() +
            ", free memory " + (memory.availMem >> 20) + " MB, low-RAM " + lowRam + ", thermal " + reported +
            (thermal != reported ? " (looks unreliable, ignored)" : "") + ")");
        return jobs;
    }

    private void checkPause(File active) throws Pause {
        if (destroyed || new File(active, "pause.json").exists() || new File(active, "manual-pause.json").exists()) throw new Pause();
    }

    private void finished(boolean paused, Exception failure) {
        running = false;
        if (wake.isHeld()) wake.release();
        if (job != null) {  // (#999) the run ended here, not by Android: its mark goes
            try {
                SetupStore.remove(new File(job, SetupRestartPolicy.ACTIVE));
                if (!paused && failure == null) SetupStore.remove(new File(job, SetupRestartPolicy.RESTARTS));
            } catch (Exception problem) { Log.e("wwhd-setup", "Cannot clear the run mark", problem); }
            SetupLog.line(this, "setup run ended: " + (paused ? "paused" : failure != null ? "failed: " + failure : "done"));
        }
        if (destroyed) return;
        try {
            if (paused) {
                host("paused", reason != null ? reason : new File(job, ModelsStep.SCREEN).exists() ?
                    ModelsStep.SCREEN_REASON : "checkpoint", null);
                updateNotification();
                return; // Sensor changes or a notification action can resume.
            }
            if (failure != null) host("failed", null, failure instanceof SetupKeyAccess.Missing ? failure.getMessage() : failure.toString());
            // The run ended: a later run asks again before skipping heat or battery pauses.
            SetupStore.remove(new File(job, HEAT_OVERRIDE));
            SetupStore.remove(new File(job, BATTERY_OVERRIDE));
            SetupStore.remove(new File(job, HEAT_WAIT));
            SetupStore.remove(new File(job, ModelsStep.SCREEN));
            policy.restoreHeatWait(false);
            main.removeCallbacks(tick);
            updateNotification();
            stopForeground(STOP_FOREGROUND_DETACH);
            stopSelf();
        } catch (Exception problem) {
            Log.e("wwhd-setup", "Cannot finish setup", problem);
            stopForeground(STOP_FOREGROUND_REMOVE);
            stopSelf();
        }
    }

    private void host(String state, String pause, String error) throws Exception {
        JSONObject value = new JSONObject().put("schema", 1).put("state", state)
            .put("updated", System.currentTimeMillis());
        value.put("updating", updating);
        if (pause != null) value.put("reason", pause);
        if ("heat".equals(pause)) value.put("cooled", policy.heatCooled());
        if (error != null) value.put("error", error.substring(0, Math.min(error.length(), 2048)));
        SetupStore.write(new File(job, "host.json"), value);
    }

    private void updateNotification() throws Exception {
        JSONObject status = SetupStore.read(new File(job, "host.json"));
        String state = status.getString("state");
        String text = state;
        if (reason != null) text = running ? "Pausing at the next safe checkpoint" :
            SetupPolicy.description(reason, thermal, temperature, hottestCore, "heat".equals(reason) && policy.heatCooled());
        else if (state.equals("running")) {
            File progress = new File(job, "state.json");
            if (progress.isFile()) {
                JSONObject event = SetupStore.read(progress).optJSONObject("last_event");
                if (event != null) text = SetupPresentation.stageLabel(event.optString("stage", "setup"));
            }
        } else if (state.equals("warming shaders")) text = "Tap to prepare shaders for this device";
        else if (state.equals(ModelsStep.STATE)) {
            text = "Preparing shaders: models";
            File progress = new File(job, ModelsStep.PROGRESS);
            if (progress.isFile()) {
                int bar = ModelsStep.bar(SetupStore.read(progress).optDouble("fraction", Double.NaN));
                if (bar >= 0) text += " · " + bar / 10 + "%";
            }
        }
        else if (state.equals("complete")) text = "Setup complete — ready to play";
        else if (state.equals("failed")) text = "Setup failed — open setup to retry";
        if (SetupPresentation.showUpdate(updating, state))
            text = SetupPresentation.UPDATING + " · " + text;
        if (!text.equals(lastNotification)) {
            getSystemService(NotificationManager.class).notify(NOTIFICATION, notification(text, state.equals("complete") || state.equals("failed")));
            lastNotification = text;
        }
    }

    static Intent notificationIntent(Context context) {
        // Always show setup; onResume routes a warming job to ShaderPrepareActivity.
        return new Intent(context, SetupActivity.class).putExtra(SetupActivity.EXTRA_SHOW_SETUP, true);
    }

    private Notification notification(String text, boolean finished) {
        PendingIntent open = PendingIntent.getActivity(this, 0, notificationIntent(this), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        Notification.Builder result = new Notification.Builder(this, CHANNEL).setSmallIcon(android.R.drawable.stat_sys_download)
            .setContentTitle("Wind Waker HD setup").setContentText(text)
            .setStyle(new Notification.BigTextStyle().bigText(text)).setContentIntent(open)
            .setOnlyAlertOnce(true).setOngoing(!finished);
        if (!finished) {
            boolean cooled = !running && "heat".equals(reason) && policy.heatCooled();
            String action = (reason != null && reason.equals("manual")) || cooled ? RESUME : PAUSE;
            PendingIntent control = PendingIntent.getForegroundService(this, action.equals(PAUSE) ? 1 : 2,
                new Intent(this, getClass()).setAction(action), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
            result.addAction(new Notification.Action.Builder(null, action.equals(PAUSE) ? "Pause" : cooled ? "Continue" : "Resume", control).build());
            if (!running && SetupPolicy.overridable(reason)) {
                String skip = reason.equals("heat") ? CONTINUE_HEAT : CONTINUE_BATTERY;
                PendingIntent anyway = PendingIntent.getForegroundService(this, skip.equals(CONTINUE_HEAT) ? 3 : 4,
                    new Intent(this, getClass()).setAction(skip), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
                result.addAction(new Notification.Action.Builder(null, "Continue anyway", anyway).build());
            }
        }
        return result.build();
    }

    @Override public IBinder onBind(Intent intent) { return null; }
    @Override public void onDestroy() {
        destroyed = true;
        main.removeCallbacks(tick);
        power.removeThermalStatusListener(thermalListener);
        unregisterReceiver(batteryListener);
        if (running && job != null) {
            try { SetupStore.write(new File(job, "pause.json"), new JSONObject().put("schema", 1).put("reason", "service_stopped")); }
            catch (Exception failure) { Log.w("wwhd-setup", "Cannot persist stop checkpoint", failure); }
        }
        if (wake.isHeld()) wake.release();
        worker.shutdown();
        if (hold != null && !running) {
            try { hold.close(); }
            catch (IOException failure) { Log.w("wwhd-setup", "Cannot release the setup job", failure); }
            hold = null;
        }
        super.onDestroy();
    }
}
