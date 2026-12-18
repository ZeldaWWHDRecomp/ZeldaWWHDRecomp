package org.wwhdrecomp.gamepad;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.hardware.SensorManager;
import android.hardware.input.InputManager;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.os.CombinedVibration;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.os.VibrationAttributes;
import android.os.VibrationEffect;
import android.os.VibratorManager;
import android.provider.Settings;
import android.text.Editable;
import android.text.TextWatcher;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.PopupMenu;
import android.widget.TextView;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

public final class MainActivity extends Activity implements GamePadLink.Listener, InputManager.InputDeviceListener {
    private final PadState pad = new PadState();
    private final VideoDecoder decoder = new VideoDecoder();
    private final RumblePlayer rumble = new RumblePlayer(this::vibrate, System::nanoTime);
    private final Rejoin rejoin = new Rejoin(SystemClock::elapsedRealtimeNanos);
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Runnable dropIfAway = () -> { if (rejoin.expired()) drop(); };
    private final OnBackInvokedCallback back = this::menu;
    private Dialog dialog;
    private MotorThread motors;
    private MotionReader motion;
    private VibratorManager vibrating;  // the motor thread's
    private boolean pictureOn = true;
    private PictureView picture;
    private Button pictureToggle;
    private SharedPreferences prefs;
    private GamePadLink link;
    private WifiManager.WifiLock wifiLock;
    private boolean wifiLockRefused;
    private boolean active;  // a connection is open (connecting, connected, pairing)
    private boolean controller;
    private PadView padView;
    private View connectPanel, bar, pairPanel, addressRow, retry;
    private TextView status, linkStatus;
    private String linkText = "";
    private EditText address, code;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        setContentView(R.layout.main);
        prefs = getSharedPreferences("gamepad", MODE_PRIVATE);
        motors = new MotorThread(this::motorLevel);
        rumble.setOn(prefs.getBoolean("rumble", true));
        motion = new MotionReader(getSystemService(SensorManager.class), getDisplay());
        GamePadLink.Source source = new GamePadLink.Source() {
            @Override public void read(Protocol.Input in) {
                pad.read(in);
                motion.read(in);
            }
            @Override public Protocol.ControllerInfo info() { return pad.info(); }
        };
        link = new GamePadLink(Pairing.phoneId(prefs), source, this, decoder, new Speaker(), rumble);
        link.setAudio(prefs.getBoolean("sound", true));
        // the CPU may sleep through dropIfAway's delay: on any wake after the grace period the link ends itself
        link.endWhen(() -> {
            if (!rejoin.expired()) return false;
            main.post(dropIfAway);
            return true;
        });
        pad.onChange(link::inputChanged);
        wifiLock = getSystemService(WifiManager.class).createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, "gamepad-link");
        wifiLock.setReferenceCounted(false);
        padView = findViewById(R.id.pad);
        padView.setState(pad);
        picture = findViewById(R.id.picture);
        picture.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder h) {
                h.getSurface().setFrameRate(60f, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);  // the game's rate
                decoder.setSurface(h.getSurface());
            }
            @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int ht) {}
            @Override public void surfaceDestroyed(SurfaceHolder h) { decoder.setSurface(null); }
        });
        pictureToggle = findViewById(R.id.picture_toggle);
        pictureToggle.setOnClickListener(v -> {
            pictureOn = !pictureOn;
            link.setVideo(pictureOn);
            pictureToggle.setText(pictureOn ? "Picture off" : "Picture on");
            picture.setVisibility(pictureOn ? View.VISIBLE : View.GONE);
        });
        connectPanel = findViewById(R.id.connect_panel);
        bar = findViewById(R.id.bar);
        pairPanel = findViewById(R.id.pair_panel);
        addressRow = findViewById(R.id.address_row);
        retry = findViewById(R.id.retry);
        retry.setOnClickListener(v -> connect());
        status = findViewById(R.id.status);
        linkStatus = findViewById(R.id.link_status);
        address = findViewById(R.id.address);
        code = findViewById(R.id.code);
        address.setText(prefs.getString("lastAddress", ""));
        address.setOnEditorActionListener((v, action, e) -> { if (submits(e)) connect(); return true; });
        code.setOnEditorActionListener((v, action, e) -> { if (submits(e)) submitCode(); return true; });
        code.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence t, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence t, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable t) { if (Pairing.code(t) >= 0) submitCode(); }
        });
        findViewById(R.id.connect).setOnClickListener(v -> connect());
        findViewById(R.id.new_code).setOnClickListener(v -> link.requestNewCode());
        findViewById(R.id.cancel).setOnClickListener(v -> disconnect(""));
        findViewById(R.id.settings).setOnClickListener(this::settings);
        padView.setHaptics(prefs.getBoolean("haptics", true));
        zoom(prefs.getBoolean("zoom", false));
        findViewById(R.id.root).setOnApplyWindowInsetsListener((v, insets) -> {
            // edge to edge (targetSdk 35+), adjustResize no longer keeps the fields above the keyboard
            android.graphics.Insets i = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.ime());
            v.setPadding(i.left, i.top, i.right, i.bottom);
            android.graphics.Insets c = insets.getInsets(WindowInsets.Type.displayCutout());
            FrameLayout.LayoutParams at = (FrameLayout.LayoutParams) bar.getLayoutParams();
            at.setMargins(Math.max(0, c.left - i.left), Math.max(0, c.top - i.top), Math.max(0, c.right - i.right), 0);
            bar.setLayoutParams(at);
            android.graphics.Insets m = insets.getInsets(WindowInsets.Type.mandatorySystemGestures() | WindowInsets.Type.displayCutout());
            // the side gesture edges are the back gesture's, which PadView's exclusion rects take; top and bottom ones cannot be
            android.graphics.Insets g = insets.getInsets(WindowInsets.Type.systemGestures());
            padView.setEdges(Math.max(0, m.left - i.left), Math.max(0, Math.max(m.top, g.top) - i.top),
                    Math.max(0, m.right - i.right), Math.max(0, Math.max(m.bottom, g.bottom) - i.bottom));
            return insets;
        });
        WindowInsetsController w = getWindow().getInsetsController();
        if (w != null) {
            w.hide(WindowInsets.Type.systemBars());
            w.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
        getSystemService(InputManager.class).registerInputDeviceListener(this, null);
        controller = controllerAttached();
        padView.onHiddenChanged(this::statusLine);
        padView.setControlsHidden(controller);
        show(false, "", false);
    }

    @Override protected void onDestroy() {
        getSystemService(InputManager.class).unregisterInputDeviceListener(this);
        if (dialog != null) dialog.dismiss();
        // Android may destroy the activity while it is away: the session's service and Wi-Fi lock end with it
        active = false;
        rejoin.cancel();
        main.removeCallbacks(dropIfAway);
        drop();
        decoder.quit();
        motors.close();  // the motor stops last, whatever the link still sends
        super.onDestroy();
    }

    @Override protected void onStop() {
        super.onStop();
        if (!active) return;
        rejoin.left();
        away(true);
        main.postDelayed(dropIfAway, Rejoin.GRACE_NS / 1_000_000);
        try {
            startForegroundService(new Intent(this, AwayService.class));
            AwayService.START.requested();
        } catch (IllegalStateException e) {  // not allowed now: the session lasts until Android cuts the network
            Log.w("gamepad-link", "no away service: " + e.getMessage());
        }
    }

    @Override protected void onStart() {
        super.onStart();
        main.removeCallbacks(dropIfAway);
        stopAway();
        switch (rejoin.back()) {
            case RESUME -> away(false);
            case RECONNECT -> {
                away(false);
                connect();
            }
            case NOTHING -> {}
        }
    }

    /** the shade or a dialog took the window: no release reaches it while a finger or key stays down */
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (!focused) {
            padView.releaseAll();
            pad.releasePhysical();
        }
    }

    /** off the screen: no picture, sound or rumble here (the computer plays the GamePad speaker), no held input */
    private void away(boolean hidden) {
        link.setVideo(!hidden && pictureOn);
        link.setAudio(!hidden && prefs.getBoolean("sound", true));
        rumble.setOn(!hidden && prefs.getBoolean("rumble", true));
        motion.setOn(!hidden && prefs.getBoolean("gyro", true));
        if (hidden) {
            padView.releaseAll();
            pad.clearPhysical();
        }
    }

    private void stopAway() {
        if (AwayService.START.stopNow()) stopService(new Intent(this, AwayService.class));
    }

    /** the game gives the GamePad back to the computer; the screen stays, to connect again on return */
    private void drop() {
        stopAway();
        motion.setOn(false);
        link.disconnect();
        if (wifiLock.isHeld()) wifiLock.release();
    }

    private void connect() {
        String text = address.getText().toString().trim();
        GamePadLink.Address to = GamePadLink.parseAddress(text);
        if (to == null) {
            status.setText("Enter the computer's address.");
            return;
        }
        prefs.edit().putString("lastAddress", text).apply();
        active = true;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        try {
            wifiLock.acquire();
        } catch (SecurityException e) {  // no WAKE_LOCK: the link works without the lock, only with more delay
            if (!wifiLockRefused) Log.w("gamepad-link", "no low-latency Wi-Fi: " + e.getMessage());
            wifiLockRefused = true;
        }
        away(false);  // a session that ended while away left the picture, sound and rumble switched off
        link.connect(to, to.host(), deviceName(), pad.deviceName(), Pairing.token(prefs, to.host()));
    }

    private void disconnect(String why) {
        rejoin.cancel();
        main.removeCallbacks(dropIfAway);
        drop();
        active = false;
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        padView.releaseAll();
        show(false, why, false);
    }

    /** Back on the GamePad screen; elsewhere Back leaves the app as usual */
    private void menu() {
        padView.releaseAll();
        dialog = new AlertDialog.Builder(this)
            .setTitle(linkStatus.getText())
            .setItems(new CharSequence[] {"Resume", "Settings", "Disconnect"}, (d, which) -> {
                if (which == 1) settings(findViewById(R.id.settings));
                if (which == 2) askDisconnect();
            })
            .show();
    }

    private void askDisconnect() {
        dialog = new AlertDialog.Builder(this)
            .setTitle("Disconnect?")
            .setMessage("The computer takes the GamePad back.")
            .setPositiveButton("Disconnect", (d, w) -> disconnect(""))
            .setNegativeButton("Cancel", null)
            .show();
    }

    private void settings(View anchor) {
        PopupMenu menu = new PopupMenu(this, anchor);
        menu.getMenu().add("Haptic feedback").setCheckable(true).setChecked(prefs.getBoolean("haptics", true))
            .setOnMenuItemClickListener(item -> {
                prefs.edit().putBoolean("haptics", !item.isChecked()).apply();
                padView.setHaptics(!item.isChecked());
                return true;
            });
        menu.getMenu().add("Gyro aiming").setCheckable(true).setChecked(prefs.getBoolean("gyro", true))
            .setEnabled(motion.available())
            .setOnMenuItemClickListener(item -> {
                prefs.edit().putBoolean("gyro", !item.isChecked()).apply();
                motion.setOn(active && !item.isChecked());
                return true;
            });
        menu.getMenu().add("GamePad sound").setCheckable(true).setChecked(prefs.getBoolean("sound", true))
            .setOnMenuItemClickListener(item -> {
                prefs.edit().putBoolean("sound", !item.isChecked()).apply();
                link.setAudio(!item.isChecked());
                return true;
            });
        menu.getMenu().add("Rumble").setCheckable(true).setChecked(prefs.getBoolean("rumble", true))
            .setOnMenuItemClickListener(item -> {
                prefs.edit().putBoolean("rumble", !item.isChecked()).apply();
                rumble.setOn(!item.isChecked());
                return true;
            });
        menu.getMenu().add("Zoom in").setCheckable(true).setChecked(prefs.getBoolean("zoom", false))
            .setOnMenuItemClickListener(item -> {
                prefs.edit().putBoolean("zoom", !item.isChecked()).apply();
                zoom(!item.isChecked());
                return true;
            });
        menu.getMenu().add("On-screen pad").setCheckable(true).setChecked(!padView.controlsHidden())
            .setOnMenuItemClickListener(item -> {
                padView.setControlsHidden(item.isChecked());
                return true;
            });
        menu.show();
    }

    private void zoom(boolean on) {
        picture.setZoom(on);
        padView.setZoom(on);
    }

    /** the link thread */
    private void vibrate(int level) { motors.level(level); }

    /** the motor thread (MotorThread) */
    private void motorLevel(int level) {
        VibratorManager m = level > 0 ? motor() : vibrating;
        if (vibrating != null && vibrating != m) vibrating.cancel();
        vibrating = m;
        if (m == null) return;
        if (level == 0) {
            m.cancel();
            return;
        }
        boolean amplitude = true;
        for (int id : m.getVibratorIds()) amplitude &= m.getVibrator(id).hasAmplitudeControl();
        // Android cannot change a running vibration's strength: each new level starts one that repeats
        VibrationEffect e = VibrationEffect.createWaveform(new long[] {1000},
                new int[] {amplitude ? level : VibrationEffect.DEFAULT_AMPLITUDE}, 0);
        m.vibrate(CombinedVibration.createParallel(e),
                new VibrationAttributes.Builder().setUsage(VibrationAttributes.USAGE_MEDIA).build());
    }

    private VibratorManager motor() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && fromPad(d.getSources()) && d.getVibratorManager().getVibratorIds().length > 0)
                return d.getVibratorManager();
        }
        return getSystemService(VibratorManager.class);
    }

    private void submitCode() {
        int c = Pairing.code(code.getText());
        if (c >= 0) link.submitCode(c);
        else status.setText("Type the 6 digits the computer shows.");
    }

    /** a fresh code is asked for: an empty field, with the keyboard up */
    private void askCode() {
        code.setText("");
        keyboard();
    }

    private void keyboard() {
        code.requestFocus();
        code.post(() -> getSystemService(InputMethodManager.class).showSoftInput(code, 0));
    }

    /** the keyboard's action key (no event), or a hardware Enter: that one comes on key down and again on key up */
    private static boolean submits(KeyEvent e) { return e == null || e.getAction() == KeyEvent.ACTION_DOWN; }

    private String deviceName() {
        String name = Settings.Global.getString(getContentResolver(), Settings.Global.DEVICE_NAME);
        return name != null && !name.isEmpty() ? name : Build.MODEL;
    }

    private void show(boolean padShown, String text, boolean pairing) {
        if (!padShown && padView.getVisibility() == View.VISIBLE) padView.releaseAll();
        if (!padShown && dialog != null) dialog.dismiss();
        if (padShown) getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, back);
        else getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback(back);
        padView.setVisibility(padShown ? View.VISIBLE : View.GONE);
        picture.setVisibility(padShown && pictureOn ? View.VISIBLE : View.GONE);
        bar.setVisibility(padShown ? View.VISIBLE : View.GONE);
        connectPanel.setVisibility(padShown ? View.GONE : View.VISIBLE);
        pairPanel.setVisibility(pairing ? View.VISIBLE : View.GONE);
        addressRow.setVisibility(pairing ? View.GONE : View.VISIBLE);
        // the connect screen shows a message only for a failure
        retry.setVisibility(!padShown && !pairing && !text.isEmpty() ? View.VISIBLE : View.GONE);
        linkText = text;
        statusLine();
        status.setText(text);
    }

    private void statusLine() { linkStatus.setText(linkText + Messages.padNote(padView.controlsHidden(), controller)); }

    @Override public void state(GamePadLink.State s, String text, int attempts) {
        runOnUiThread(() -> {
            if (!active) return;  // a late state from a connection already closed
            switch (s) {
                case CONNECTING -> show(true, "Connecting to " + text, false);
                case CONNECTED -> show(true, "Connected: " + text, false);
                case LOST -> show(true, "Lost " + text + ", reconnecting", false);
                case ENTER_CODE, WRONG_CODE -> {
                    show(false, Messages.pairing(s, text, attempts), true);
                    askCode();
                }
                case UNANSWERED -> {
                    show(false, Messages.pairing(s, text, attempts), true);
                    keyboard();  // the code stays: Done sends it again
                }
                case NO_CODE, CHECKING -> show(false, Messages.pairing(s, text, attempts), true);
                case FAILED -> disconnect(text);
            }
        });
    }

    @Override public void paired(String label, byte[] token) { Pairing.save(prefs, label, token); }

    private static boolean fromPad(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
            || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (fromPad(e.getSource()) && e.getAction() != KeyEvent.ACTION_MULTIPLE) {
            String name = e.getDevice() != null ? e.getDevice().getName() : "Controller";
            boolean used = pad.key(e.getKeyCode(), e.getAction() == KeyEvent.ACTION_DOWN, name);
            if (used && padView.getVisibility() == View.VISIBLE) return true;  // else it also works the connect screen
        }
        return super.dispatchKeyEvent(e);
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (!fromPad(e.getSource()) || e.getActionMasked() != MotionEvent.ACTION_MOVE) return super.dispatchGenericMotionEvent(e);
        InputDevice d = e.getDevice();
        pad.axes(axis(e, MotionEvent.AXIS_X), -axis(e, MotionEvent.AXIS_Y),
                 axis(e, MotionEvent.AXIS_Z), -axis(e, MotionEvent.AXIS_RZ),
                 Math.max(axis(e, MotionEvent.AXIS_LTRIGGER), axis(e, MotionEvent.AXIS_BRAKE)),
                 Math.max(axis(e, MotionEvent.AXIS_RTRIGGER), axis(e, MotionEvent.AXIS_GAS)),
                 axis(e, MotionEvent.AXIS_HAT_X), axis(e, MotionEvent.AXIS_HAT_Y),
                 d != null ? d.getName() : "Controller");
        return true;
    }

    private static float axis(MotionEvent e, int axis) {
        float v = e.getAxisValue(axis);
        InputDevice.MotionRange r = e.getDevice() != null ? e.getDevice().getMotionRange(axis, e.getSource()) : null;
        return r != null && Math.abs(v) <= r.getFlat() ? 0 : v;
    }

    private static boolean controllerAttached() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && fromPad(d.getSources())) return true;
        }
        return false;
    }

    private void controllersChanged() {
        boolean was = controller;
        controller = controllerAttached();
        if (controller != was) padView.setControlsHidden(controller);
    }

    @Override public void onInputDeviceAdded(int id) { controllersChanged(); }
    @Override public void onInputDeviceChanged(int id) { controllersChanged(); }
    @Override public void onInputDeviceRemoved(int id) {
        pad.clearPhysical();
        controllersChanged();
    }
}
