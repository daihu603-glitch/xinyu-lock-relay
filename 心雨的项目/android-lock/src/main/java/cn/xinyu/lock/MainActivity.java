package cn.xinyu.lock;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.os.Bundle;
import android.os.Build;
import org.json.JSONArray;
import org.json.JSONObject;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import java.io.IOException;
import java.util.Locale;
import javax.net.ssl.SSLHandshakeException;
import android.text.InputFilter;
import android.text.InputType;
import android.text.method.DigitsKeyListener;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.*;

import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class MainActivity extends Activity implements LockLan.Observer {
    private static final int PAGE = 0xfff4f7f9, SURFACE = 0xffffffff, SURFACE_2 = 0xffeaf3f0,
            BORDER = 0xffd8e2e8, TEXT = 0xff122029, MUTED = 0xff5f7480,
            PRIMARY = 0xff22c98d, ON_PRIMARY = 0xff06251b, SUCCESS = 0xff0b7a55,
            WARNING = 0xffa15c00, DANGER = 0xffcc3b33;
    private static final int RIPPLE = 0x260b7a55;
    private static final int ALERT_PERMISSION = 12;
    private static final int WIFI_SETUP_SCAN = 13;
    private static final int FACE_ENROLL = 14, FACE_UNLOCK = 15;
    private static final int BLE_PERMISSION = 16;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final List<String> cards = new ArrayList<>();
    private LockLan lan;
    private LockBle ble;
    private int connectionEpoch;
    private final ExecutorService networkWorker = Executors.newSingleThreadExecutor();
    private NetworkUnlock network;
    private PhoneBiometric phoneBiometric;
    private NetworkUnlock.Config networkConfig;
    private LinearLayout root, content;
    private ScrollView scroll;
    private int tab, scrollTab = -1, lastDoorRetry, lastAdminRetry, tamper, logIndex;
    private long uptime, stateAt;
    private boolean admin, pinReady, adminReady, pinCheckSupported, working, resultError;
    private String linkText = "未连接", resultText = "";
    private byte[] record;
    private int lanDoor;
    private int bleDoor = -1;
    private long bleDoorAt;
    private String unlockReceipt = "";
    private boolean unlockReceiptError;
    private JSONObject lanLastOpen;
    private boolean monitorPending, activityVisible;
    private boolean phoneAuthentication;
    private boolean pinDialogShowing;
    private EditText setupCodeInput;
    private JSONObject remoteState;
    private JSONArray remoteEvents;
    private String monitorError = "";
    private final Runnable monitorTick = new Runnable() {
        @Override public void run() {
            if (!activityVisible) return;
            if (!working && !phoneAuthentication) {
                if (lan.recovering()) lan.recover();
                if (tab == 0 && !pinDialogShowing) {
                    refresh(false);
                    refreshRemote(false);
                }
            }
            handler.postDelayed(this, 10000);
        }
    };

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        network = new NetworkUnlock(this);
        phoneBiometric = new PhoneBiometric(this);
        lan = new LockLan(network, this);
        networkConfig = network.load();
        root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(PAGE);
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        getWindow().setDecorFitsSystemWindows(false);
        setContentView(root);
        render();
        handler.postDelayed(clock, 1000);
    }

    @Override protected void onStart() {
        super.onStart();
        activityVisible = true;
        handler.post(monitorTick);
    }

    @Override protected void onStop() {
        activityVisible = false;
        handler.removeCallbacks(monitorTick);
        super.onStop();
    }

    @Override protected void onDestroy() {
        phoneBiometric.cancel();
        if (ble != null) ble.close();
        handler.removeCallbacksAndMessages(null);
        lan.close();
        networkWorker.shutdownNow();
        super.onDestroy();
    }

    private final Runnable clock = new Runnable() {
        @Override public void run() {
            if (lan.ready() && tab == 0 && (lastDoorRetry > 0 || lastAdminRetry > 0)) {
                render();
                if (retry(false) == 0 && retry(true) == 0) {
                    lastDoorRetry = lastAdminRetry = 0;
                }
            }
            handler.postDelayed(this, 1000);
        }
    };

    private int dp(float px) { return Math.round(px * getResources().getDisplayMetrics().density); }

    private GradientDrawable shape(int color, int radius, int border) {
        GradientDrawable result = new GradientDrawable();
        result.setColor(color);
        result.setCornerRadius(dp(radius));
        if (border != 0) result.setStroke(dp(1), border);
        return result;
    }

    private TextView text(String value, int sp, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(sp);
        view.setTextColor(color);
        view.setGravity(Gravity.CENTER_VERTICAL);
        if (bold) view.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        return view;
    }

    private LinearLayout column() {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        return view;
    }

    private LinearLayout row() {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.HORIZONTAL);
        view.setGravity(Gravity.CENTER_VERTICAL);
        return view;
    }

    private void space(LinearLayout parent, int height) { parent.addView(new View(this), 1, dp(height)); }
    private void stretch(LinearLayout parent) { parent.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1)); }

    private LinearLayout card(LinearLayout parent) {
        LinearLayout card = column();
        card.setBackground(shape(SURFACE, 14, BORDER));
        card.setElevation(dp(1.5f));
        card.setPadding(dp(16), dp(14), dp(16), dp(14));
        parent.addView(card, new LinearLayout.LayoutParams(-1, -2));
        return card;
    }

    private Button button(String title, boolean primary, boolean enabled, Runnable action) {
        Button button = new Button(this);
        button.setText(title);
        button.setTextSize(14);
        button.setAllCaps(false);
        button.setTypeface(Typeface.DEFAULT, Typeface.BOLD);
        button.setMinHeight(dp(48));
        button.setMinimumHeight(dp(48));
        button.setPadding(dp(12), 0, dp(12), 0);
        button.setTextColor(enabled ? primary ? ON_PRIMARY : TEXT : MUTED);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(RIPPLE),
                shape(enabled && primary ? PRIMARY : SURFACE_2, 10, enabled && primary ? 0 : BORDER), null));
        button.setEnabled(enabled);
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private void action(LinearLayout parent, String title, boolean primary, boolean enabled, Runnable click) {
        parent.addView(button(title, primary, enabled, click), new LinearLayout.LayoutParams(-1, -2));
    }

    private void two(LinearLayout parent, String left, Runnable a, String right, Runnable b, boolean enabled) {
        LinearLayout pair = row();
        pair.addView(button(left, false, enabled, a), new LinearLayout.LayoutParams(0, -2, 1));
        pair.addView(new View(this), dp(8), 1);
        pair.addView(button(right, false, enabled, b), new LinearLayout.LayoutParams(0, -2, 1));
        parent.addView(pair, new LinearLayout.LayoutParams(-1, -2));
    }

    private void section(String title) {
        space(content, 18);
        content.addView(text(title, 16, TEXT, true));
        space(content, 9);
    }

    private void render() {
        int savedY = scroll != null && scrollTab == tab ? scroll.getScrollY() : 0;
        root.removeAllViews();
        LinearLayout heading = column();
        heading.setPadding(dp(20), dp(12), dp(20), dp(10));
        heading.addView(text("心雨智能门锁", 25, TEXT, true));
        heading.addView(text("LOCK 设备控制台", 13, MUTED, false));
        root.addView(heading, new LinearLayout.LayoutParams(-1, -2));

        scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setClipToPadding(false);
        content = column();
        content.setPadding(dp(20), dp(4), dp(20), dp(20));
        scroll.addView(content, new ScrollView.LayoutParams(-1, -2));
        root.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        scrollTab = tab;
        if (working || !resultText.isEmpty()) {
            LinearLayout feedback = card(content);
            feedback.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
            if (working) {
                LinearLayout line = row();
                ProgressBar progress = new ProgressBar(this);
                line.addView(progress, dp(22), dp(22));
                View gap = new View(this);
                line.addView(gap, dp(10), 1);
                line.addView(text(resultText, 14, WARNING, false), new LinearLayout.LayoutParams(0, -2, 1));
                feedback.addView(line);
            } else {
                feedback.addView(text(resultText, 14, resultError ? DANGER : SUCCESS, false));
            }
            space(content, 12);
        }

        if (tab == 0) renderDevice();
        else if (tab == 1) renderCredentials();
        else renderAudit();

        View divider = new View(this);
        divider.setBackgroundColor(BORDER);
        root.addView(divider, new LinearLayout.LayoutParams(-1, dp(1)));
        LinearLayout nav = row();
        nav.setBackgroundColor(SURFACE);
        nav.setPadding(dp(12), dp(6), dp(12), dp(8));
        String[] labels = {"设备", "凭据", "日志"};
        for (int i = 0; i < labels.length; i++) {
            final int next = i;
            Button item = button(labels[i], tab == i, true, () -> {
                tab = next;
                if (!working) resultText = "";
                render();
                if (!working && lan.ready()) refresh(false);
                if (tab == 0) refreshRemote(false);
            });
            item.setSelected(tab == i);
            nav.addView(item, new LinearLayout.LayoutParams(0, -2, 1));
            if (i < 2) nav.addView(new View(this), dp(6), 1);
        }
        root.addView(nav, new LinearLayout.LayoutParams(-1, -2));
        ScrollView rendered = scroll;
        if (savedY > 0) rendered.post(() -> rendered.scrollTo(0, savedY));
    }

    private int retry(boolean adminPin) {
        int elapsed = (int) Math.max(0, (SystemClock.elapsedRealtime() - stateAt) / 1000);
        return Math.max(0, (adminPin ? lastAdminRetry : lastDoorRetry) - elapsed);
    }

    private void renderDevice() {
        LinearLayout device = card(content);
        device.addView(text("设备连接", 18, TEXT, true));
        space(device, 6);
        device.addView(text(linkText, 15, lan.ready() ? SUCCESS : MUTED, true));
        space(device, 8);
        if (lan.ready()) {
            device.addView(text("运行 " + uptime + " 秒   ·   门锁 PIN " + (pinReady ? "已配置" : "未配置"), 14, MUTED, false));
            device.addView(text("最近震动  " + (tamper == 3 ? "重度" : tamper == 2 ? "中度" : "本次运行暂无"), 14,
                    tamper >= 2 ? WARNING : MUTED, false));
            if (retry(false) > 0) device.addView(text("门锁 PIN 锁定 " + retry(false) + " 秒", 14, WARNING, true));
            space(device, 12);
            two(device, "刷新状态", () -> refresh(true), "断开连接", () -> lan.disconnect("已主动断开"), !working);
        } else if (lan.active()) {
            action(device, "取消连接", false, true, () -> lan.disconnect("已取消连接"));
        } else {
            device.addView(text(networkConfig.lanReady() ? "请让手机与门锁连接到同一 Wi-Fi。"
                    : "首次使用请先通过门锁热点配网。", 14, MUTED, false));
            space(device, 12);
            action(device, networkConfig.lanReady() ? "连接门锁" : "门锁热点配网", true, !working,
                    () -> {
                        if (networkConfig.lanReady()) lan.connect(networkConfig);
                        else wifiDialog();
                    });
        }

        renderMonitoring();
        section("开锁验证");
        LinearLayout unlock = card(content);
        boolean usable = lan.ready() && !working;
        boolean passwordAvailable = usable && pinReady && retry(false) == 0;
        action(unlock, "密码开锁", true, !working && passwordAvailable, this::defaultPasswordUnlock);
        space(unlock, 8);
        action(unlock, "手机指纹开锁", false,
                passwordAvailable && !phoneAuthentication && phoneBiometric.enabled(biometricDevice()), this::phoneBiometricUnlock);
        space(unlock, 8);
        action(unlock, "手机摄像头刷脸开锁", false,
                passwordAvailable && !phoneAuthentication && FaceCredential.exists(this, biometricDevice()),
                () -> startPhoneFace(biometricDevice(), null));
        space(unlock, 8);
        two(unlock, "门锁指纹验证", () -> unlock(Protocol.VERIFY_FINGER, Protocol.EMPTY, "请在门锁指纹模块按下手指", 25),
                "门锁人脸识别", () -> unlock(Protocol.VERIFY_FACE, Protocol.EMPTY, "请正对门锁摄像头", 20), usable);
        space(unlock, 8);
        action(unlock, "刷卡验证", false, usable,
                () -> unlock(Protocol.VERIFY_CARD, Protocol.EMPTY, "请将卡片贴近门锁读卡区", 22));

        section("联网开锁");
        LinearLayout networkCard = card(content);
        if (networkConfig.lanReady()) {
            String bound = Protocol.uid(Protocol.bleBinding(Protocol.card(networkConfig.lanToken)));
            networkCard.addView(text("已绑定门锁 · " + bound, 13, MUTED, false));
        }
        action(networkCard, "蓝牙开锁", true, !working && !phoneAuthentication, this::bluetoothUnlock);
        space(networkCard, 8);
        action(networkCard, "外网远程开锁", false, !working && networkConfig.remoteReady(),
                () -> confirm("确认远程开锁", "请确认门锁现场允许开门。继续后请输入门锁密码。",
                        () -> pinDialog("远程开锁 · 门锁密码", false, false, this::remoteUnlock)));
        space(networkCard, 8);
        action(networkCard, "联网设置", false, !working, this::networkSettings);
        space(networkCard, 8);
        action(networkCard, "门锁热点配网", true, !working, this::wifiDialog);
    }

    private String biometricDevice() {
        if (!networkConfig.lanReady()) return null;
        return networkConfig.fingerprint.toLowerCase(Locale.ROOT);
    }

    private void phoneBiometricUnlock() {
        String device = biometricDevice();
        if (device == null || phoneAuthentication || !lan.ready() || working) return;
        phoneAuthentication = true;
        phoneBiometric.unlock(device, pin -> {
            finishPhoneUnlock(device, pin.clone(), SystemClock.elapsedRealtime() + 5000);
        }, message -> {
            phoneAuthentication = false;
            if (message != null) show(message, true);
            else render();
        });
    }

    private void finishPhoneUnlock(String device, byte[] pin, long deadline) {
        if (isFinishing() || isDestroyed() || !phoneAuthentication || !lan.ready() || !pinReady ||
                retry(false) != 0 || !device.equals(biometricDevice())) {
            phoneAuthentication = false;
            Arrays.fill(pin, (byte) 0);
            if (!isDestroyed()) show("开锁条件已变化，请确认连接和门锁状态后重试", true);
            return;
        }
        if (!activityVisible || working || lan.busy()) {
            if (SystemClock.elapsedRealtime() < deadline) {
                handler.postDelayed(() -> finishPhoneUnlock(device, pin, deadline), 100);
                return;
            }
            phoneAuthentication = false;
            Arrays.fill(pin, (byte) 0);
            show("门锁通信仍在忙，请稍后重新验证", true);
            return;
        }
        phoneAuthentication = false;
        try {
            submit(Protocol.UNLOCK_PIN, pin, 15, "手机验证通过，正在由门锁校验…",
                    bytes -> showReceipt("门锁已执行开锁和回锁指令", false),
                    "手机验证已通过，但保存的开锁 PIN 已被门锁拒绝。请在凭据页用当前开锁 PIN 重新绑定手机指纹或人脸");
        }
        finally { Arrays.fill(pin, (byte) 0); }
    }

    private void startPhoneFace(String device, String pin) {
        if (device == null || !lan.ready() || working || phoneAuthentication) return;
        Intent intent = new Intent(this, PhoneFaceCamera.class).putExtra(PhoneFaceCamera.DEVICE, device);
        byte[] enrollment = pin == null ? null : Protocol.pin(pin);
        if (enrollment != null) intent.putExtra(PhoneFaceCamera.ENROLL_PIN, enrollment);
        phoneAuthentication = true;
        try {
            startActivityForResult(intent, enrollment == null ? FACE_UNLOCK : FACE_ENROLL);
        } catch (RuntimeException e) {
            phoneAuthentication = false;
            show("无法打开手机摄像头", true);
        }
        finally { if (enrollment != null) Arrays.fill(enrollment, (byte) 0); }
    }

    private void enrollPhoneFace() {
        checkEnrollmentPin("录入手机人脸", this::startPhoneFace);
    }

    private void enablePhoneBiometric() {
        checkEnrollmentPin("绑定手机指纹", (device, pin) -> {
            phoneAuthentication = true;
            phoneBiometric.enable(device, Protocol.pin(pin), () -> {
                phoneAuthentication = false;
                show("已绑定手机指纹，可以到设备页试开锁", false);
            }, message -> {
                phoneAuthentication = false;
                if (message != null) show(message, true);
                else render();
            });
        });
    }

    private interface Enrollment { void start(String device, String pin); }

    private void checkEnrollmentPin(String title, Enrollment enrollment) {
        String device = biometricDevice();
        if (!lan.ready() || !pinReady || device == null) {
            show("请先连接门锁并设置开锁 PIN", true);
            return;
        }
        if (!pinCheckSupported) {
            show("请先将门锁固件升到 1.3.3 或更新版本，再绑定手机", true);
            return;
        }
        pinDialog(title + " · 输入开锁 PIN", false, false, pin -> {
            if (!lan.ready() || !device.equals(biometricDevice())) {
                show("门锁连接已变化，请重新连接后再绑定", true);
                return;
            }
            byte[] bytes = Protocol.pin(pin);
            try {
                submit(Protocol.CHECK_PIN, bytes, 8, "正在由门锁核验开锁 PIN…",
                        result -> enrollment.start(device, pin));
            } finally { Arrays.fill(bytes, (byte) 0); }
        });
    }

    private void removePhoneBiometric() {
        try {
            phoneBiometric.remove();
            show("已删除本机保存的开锁凭据", false);
        } catch (Exception e) {
            show("删除本机开锁凭据时出错，请重试", true);
        }
    }

    private void openFingerprintSettings() {
        Intent enrollment = new Intent(Settings.ACTION_BIOMETRIC_ENROLL).putExtra(
                Settings.EXTRA_BIOMETRIC_AUTHENTICATORS_ALLOWED,
                android.hardware.biometrics.BiometricManager.Authenticators.BIOMETRIC_STRONG);
        for (Intent destination : new Intent[]{enrollment, new Intent(Settings.ACTION_FINGERPRINT_ENROLL),
                new Intent(Settings.ACTION_SECURITY_SETTINGS)}) {
            try {
                startActivity(destination);
                return;
            } catch (android.content.ActivityNotFoundException | SecurityException ignored) { }
        }
        show("请手动打开手机系统设置，搜索「指纹」，录入后再绑定门锁。", true);
    }

    private void defaultPasswordUnlock() {
        int session = connectionEpoch;
        pinDialog("局域网开锁 · 门锁密码", false, false, pin -> {
            if (!lan.ready() || session != connectionEpoch || !pinReady || retry(false) > 0) {
                show("门锁连接或 PIN 状态已变化，请核对设备状态后重新开锁", true);
                return;
            }
            byte[] bytes = Protocol.pin(pin);
            try { unlock(Protocol.UNLOCK_PIN, bytes, "正在校验密码…", 15); }
            finally { Arrays.fill(bytes, (byte) 0); }
        });
    }

    private void bluetoothUnlock() {
        if (!networkConfig.lanReady()) {
            show("请先完成门锁热点配网，保存门锁连接凭据", true);
            return;
        }
        if (checkSelfPermission(Manifest.permission.BLUETOOTH_SCAN) != PackageManager.PERMISSION_GRANTED ||
                checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.BLUETOOTH_SCAN,
                    Manifest.permission.BLUETOOTH_CONNECT}, BLE_PERMISSION);
            return;
        }
        BluetoothManager manager = getSystemService(BluetoothManager.class);
        BluetoothAdapter adapter = manager == null ? null : manager.getAdapter();
        if (adapter == null) { show("此手机不支持蓝牙低功耗连接", true); return; }
        if (!adapter.isEnabled()) { show("请先在手机设置中开启蓝牙", true); return; }
        pinDialog("蓝牙开锁 · 门锁密码", false, false, pin -> {
            working = true;
            ble = new LockBle(this, adapter, pin, networkConfig.lanToken, new LockBle.Listener() {
                @Override public void stage(String message) { showReceipt(message, false); }
                @Override public void result(String message, boolean error, int door) {
                    ble = null;
                    working = false;
                    if (door >= 0) {
                        bleDoor = door;
                        bleDoorAt = SystemClock.elapsedRealtime();
                        handler.postDelayed(() -> { if (tab == 0) render(); }, 36000);
                    }
                    showReceipt(message, error);
                    refresh(false);
                }
            });
            ble.start();
        });
    }

    private void remoteUnlock(String pin) {
        if (working || lan.busy()) { show("请等待当前设备操作结束", true); return; }
        if (pin.length() < 6) { show("请输入 6–15 位门锁密码", true); return; }
        NetworkUnlock.Config config = networkConfig;
        working = true;
        showReceipt("正在等待远程开锁回执…", false);
        networkWorker.execute(() -> {
            try {
                NetworkUnlock.Result result = network.remote(config, pin);
                handler.post(() -> {
                    if (isDestroyed()) return;
                    working = false;
                    showReceipt(result.message, result.error);
                    refresh(false);
                    refreshRemote(false);
                });
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            } catch (RuntimeException e) {
                handler.post(() -> {
                    if (isDestroyed()) return;
                    working = false;
                    showReceipt("联网操作异常，请先核实门锁状态", true);
                });
            }
        });
    }

    private EditText networkField(LinearLayout parent, String hint, String value, boolean secret) {
        EditText field = new EditText(this);
        field.setSingleLine(true);
        field.setHint(hint);
        field.setInputType(InputType.TYPE_CLASS_TEXT |
                (secret ? InputType.TYPE_TEXT_VARIATION_PASSWORD : InputType.TYPE_TEXT_VARIATION_URI));
        field.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        field.setText(value);
        parent.addView(field);
        return field;
    }

    private void networkSettings() {
        LinearLayout fields = column();
        fields.setPadding(dp(22), dp(8), dp(22), 0);
        fields.addView(text("局域网（与门锁连接同一路由器）", 14, TEXT, true));
        EditText lanAddress = networkField(fields, "门锁 IPv4", networkConfig.lanAddress, false);
        EditText fingerprint = networkField(fields, "门锁证书 SHA-256 指纹", networkConfig.fingerprint, false);
        EditText lanToken = networkField(fields, "局域网令牌", networkConfig.lanToken, true);
        space(fields, 12);
        fields.addView(text("外网（由部署人员提供配置）", 14, TEXT, true));
        EditText relay = networkField(fields, "https:// 服务地址", networkConfig.relay, false);
        EditText relayToken = networkField(fields, "App 令牌", networkConfig.relayToken, true);
        fields.addView(text("清空某组的全部字段可关闭该入口。", 13, MUTED, false));
        ScrollView dialogScroll = new ScrollView(this);
        dialogScroll.addView(fields);
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle("联网设置")
                .setView(dialogScroll).setNegativeButton("取消", null)
                .setPositiveButton("保存", null).create();
        dialog.setOnShowListener(ignored -> {
            dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
                NetworkUnlock.Config config = new NetworkUnlock.Config(lanAddress.getText().toString(),
                        fingerprint.getText().toString(), lanToken.getText().toString(),
                        relay.getText().toString(), relayToken.getText().toString());
                String error = config.validationError();
                if (error != null) {
                    Toast.makeText(this, error, Toast.LENGTH_LONG).show();
                    return;
                }
                try {
                    network.save(config);
                    if (!config.relay.equals(networkConfig.relay) || !config.relayToken.equals(networkConfig.relayToken)) {
                        remoteState = null;
                        remoteEvents = null;
                        monitorError = "";
                    }
                    clearLockSnapshot();
                    if (lan.active()) lan.disconnect("联网设置已更新，请重新连接");
                    networkConfig = config;
                    dialog.dismiss();
                    show("联网设置已保存", false);
                    refreshRemote(false);
                } catch (Exception e) {
                    Toast.makeText(this, "无法保存联网设置，请检查手机安全存储", Toast.LENGTH_LONG).show();
                }
            });
        });
        dialog.show();
    }

    private void renderCredentials() {
        section("本机生物识别");
        LinearLayout local = card(content);
        boolean bound = phoneBiometric.enabled(biometricDevice());
        local.addView(text("指纹在手机系统录入。摄像头人脸可在这里录入和删除。", 14, MUTED, false));
        space(local, 8);
        action(local, "去手机设置录入指纹", false, !working, this::openFingerprintSettings);
        space(local, 8);
        action(local, bound ? "删除手机指纹绑定" : "绑定手机指纹开锁", false,
                !working && (bound || (lan.ready() && pinReady)),
                bound ? this::removePhoneBiometric : this::enablePhoneBiometric);
        space(local, 8);
        String device = biometricDevice();
        boolean faceBound = FaceCredential.exists(this, device);
        action(local, faceBound ? "重新录入手机人脸" : "录入手机人脸", false,
                lan.ready() && pinReady && !working && !phoneAuthentication, this::enrollPhoneFace);
        if (faceBound) {
            space(local, 8);
            action(local, "删除手机人脸", false, !working && !phoneAuthentication,
                    () -> confirm("删除手机人脸", "删除后需重新录入才能使用摄像头开锁。", () -> {
                        FaceCredential.delete(this, device);
                        show("已删除本机人脸绑定", false);
                    }));
        }
        section("门锁管理员");
        LinearLayout session = card(content);
        session.addView(text("管理员会话", 18, TEXT, true));
        session.addView(text(admin ? "已授权 · 闲置 60 秒自动失效" : "凭据维护和日志需要管理员 PIN",
                14, admin ? SUCCESS : MUTED, false));
        space(session, 10);
        action(session, admin ? "退出管理员会话" : "管理员登录", true, lan.ready() && !working,
                admin ? () -> submit(Protocol.ADMIN_LOGOUT, Protocol.EMPTY, 8, "正在退出…", bytes -> {
                    admin = false; cards.clear(); record = null; show("管理员会话已退出", false);
                }) : this::adminLogin);
        if (!admin) return;

        section("密码与授权卡");
        LinearLayout credentials = card(content);
        action(credentials, "修改门锁密码", false, !working,
                () -> pinDialog("设置新门锁密码", true, true,
                        pin -> submit(Protocol.SET_PIN, Protocol.pin(pin), 8, "正在保存密码…", bytes -> {
                            show("设备已保存新密码，请用新 PIN 重新绑定手机指纹和人脸", false); refresh(false);
                        })));
        space(credentials, 8);
        two(credentials, "添加授权卡", () -> submit(Protocol.ADD_CARD, Protocol.EMPTY, 20,
                        "请将新卡贴近门锁读卡区", bytes -> {
                            show("授权卡已保存", false);
                            loadCards();
                        }),
                "读取授权卡", this::loadCards, !working);
        for (String uid : cards) {
            space(credentials, 8);
            LinearLayout entry = row();
            entry.addView(text(uid, 14, TEXT, true), new LinearLayout.LayoutParams(0, -2, 1));
            entry.addView(button("删除", false, !working, () -> confirm("删除授权卡", uid,
                    () -> submit(Protocol.REMOVE_CARD, Protocol.card(uid), 10, "正在删除授权卡…", bytes -> {
                        cards.remove(uid); show("设备已删除该授权卡", false);
                    }))));
            credentials.addView(entry);
        }

        section("门锁模块凭据");
        LinearLayout biometrics = card(content);
        two(biometrics, "录入门锁指纹", () -> enroll(Protocol.ENROLL_FINGER, "请在门锁按压并抬起三次手指", 52),
                "删除门锁指纹", () -> deleteTemplate(false), !working);
        space(biometrics, 8);
        two(biometrics, "录入门锁人脸", () -> enroll(Protocol.ENROLL_FACE, "请正对门锁摄像头", 20),
                "删除门锁人脸", () -> deleteTemplate(true), !working);
    }

    private void renderAudit() {
        LinearLayout audit = card(content);
        audit.addView(text("访问与告警记录", 18, TEXT, true));
        if (networkConfig.remoteReady()) {
            space(audit, 8);
            action(audit, "同步联网记录", true, !working && !monitorPending, () -> refreshRemote(true));
            if (remoteEvents != null && remoteEvents.length() == 0) {
                audit.addView(text("服务端暂无同步记录", 14, MUTED, false));
            } else if (remoteEvents != null) {
                for (int i = 0; i < remoteEvents.length(); i++) {
                    JSONObject event = remoteEvents.optJSONObject(i);
                    if (event == null) continue;
                    space(audit, 10);
                    audit.addView(text(LockTimeline.eventTitle(event.optInt("method"), event.optInt("result")),
                            15, TEXT, true));
                    audit.addView(text(LockTimeline.eventTime(event), 13, MUTED, false));
                }
            }
            space(content, 12);
            audit = card(content);
        }
        audit.addView(text("门锁本地记录", 17, TEXT, true));
        space(audit, 6);
        if (!admin) {
            audit.addView(text("通过 Wi-Fi 连接门锁并登录管理员，可读取设备记录。", 14, MUTED, false));
            space(audit, 10);
            action(audit, "管理员登录", true, lan.ready() && !working, this::adminLogin);
            return;
        }
        action(audit, "读取最新记录", true, !working, () -> loadLog(0));
        if (record == null) return;
        boolean v2 = record.length == 17;
        int method = v2 ? Protocol.u8(record[16]) >>> 4 : Protocol.u8(record[12]);
        int result = v2 ? Protocol.u8(record[16]) & 15 : Protocol.u8(record[13]);
        space(audit, 14);
        audit.addView(text("#" + Protocol.u32(record, 0) + "   " + LockTimeline.eventTitle(method, result), 17, TEXT, true));
        audit.addView(text(LockTimeline.eventTime(v2 ? Protocol.u32(record, 12) : 0,
                Protocol.u32(record, 4), Protocol.u32(record, 8)), 14, MUTED, false));
        space(audit, 12);
        two(audit, "更新一条", () -> { if (logIndex > 0) loadLog(logIndex - 1); },
                "更早一条", () -> { if (logIndex < 63) loadLog(logIndex + 1); }, !working);
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] grants) {
        super.onRequestPermissionsResult(request, permissions, grants);
        if (request == ALERT_PERMISSION) {
            if (grants.length > 0 && grants[0] == PackageManager.PERMISSION_GRANTED) startAlertService();
            else show("未授予通知权限，无法弹出开门和告警消息", true);
        } else if (request == BLE_PERMISSION) {
            if (grants.length == 2 && grants[0] == PackageManager.PERMISSION_GRANTED &&
                    grants[1] == PackageManager.PERMISSION_GRANTED) bluetoothUnlock();
            else show("请允许附近设备权限以使用蓝牙开锁", true);
        }
    }

    @Override public void connection(String message, byte[] state) {
        linkText = message;
        if (state == null) {
            connectionEpoch++;
            phoneAuthentication = false;
            phoneBiometric.cancel();
            pinCheckSupported = false;
            admin = false; pinReady = false; adminReady = false; uptime = 0; tamper = 0;
            lastDoorRetry = lastAdminRetry = 0;
            lanDoor = 0;
            lanLastOpen = null;
            cards.clear(); record = null;
        } else {
            applyState(state);
            if (!working) resultText = "";
        }
        render();
        if (state != null) refreshLastOpen();
    }

    private void show(String message, boolean error) {
        resultText = message;
        resultError = error;
        render();
    }

    private void showReceipt(String message, boolean error) {
        unlockReceipt = message;
        unlockReceiptError = error;
        show(message, error);
    }

    private void clearLockSnapshot() {
        bleDoor = -1;
        unlockReceipt = "";
    }

    private void applyState(byte[] bytes) {
        admin = (bytes[0] & 1) != 0;
        pinReady = (bytes[0] & 2) != 0;
        pinCheckSupported = (bytes[0] & Protocol.STATE_CAN_CHECK_PIN) != 0;
        adminReady = (bytes[0] & 4) != 0;
        lastDoorRetry = Protocol.u8(bytes[1]);
        lastAdminRetry = Protocol.u8(bytes[2]);
        tamper = Protocol.u8(bytes[3]);
        lanDoor = (bytes[0] & 8) == 0 ? 0 : (bytes[0] & 16) == 0 ? 1 : 2;
        if (lanDoor == 2 && (bytes[0] & Protocol.STATE_DOOR_AJAR) != 0) lanDoor = 3;
        uptime = Protocol.u32(bytes, 4);
        stateAt = SystemClock.elapsedRealtime();
    }

    private void refresh(boolean announce) {
        if (!lan.ready() || working || lan.busy() || phoneAuthentication || pinDialogShowing) return;
        lan.send(Protocol.STATE, Protocol.EMPTY, 8, new LockLan.Callback() {
            @Override public void result(int status, byte[] bytes) {
                if (status != Protocol.OK) { show(Protocol.message(status, bytes), true); return; }
                if (bytes.length != 8) { lan.disconnect("设备状态响应长度错误"); return; }
                lan.connectionHealthy();
                applyState(bytes);
                if (announce) show("设备状态已更新", false);
                else render();
                refreshLastOpen();
            }

            @Override public void error(String message) {
                if (!phoneAuthentication) lan.connectionFailed(message);
            }
        });
    }

    private void refreshLastOpen() {
        if (phoneAuthentication || pinDialogShowing || working) return;
        lan.send(Protocol.LAST_OPEN, Protocol.EMPTY, 8, new LockLan.Callback() {
            @Override public void result(int status, byte[] bytes) {
                if (status == Protocol.OK && bytes.length == 12) {
                    JSONObject opened = new JSONObject();
                    try {
                        opened.put("boot", Protocol.u32(bytes, 0));
                        opened.put("elapsed", Protocol.u32(bytes, 4));
                        opened.put("epoch", Protocol.u32(bytes, 8));
                        lanLastOpen = opened;
                    } catch (org.json.JSONException ignored) {}
                } else if (status == Protocol.NOT_FOUND) {
                    lanLastOpen = null;
                }
                render();
            }

            @Override public void error(String message) {}
        });
    }

    private interface Success { void done(byte[] data); }
    private interface TextAction { void accept(String value); }

    private void submit(int cmd, byte[] data, int seconds, String prompt, Success success) {
        submit(cmd, data, seconds, prompt, success, null);
    }

    private void submit(int cmd, byte[] data, int seconds, String prompt, Success success, String deniedMessage) {
        if (working || lan.busy()) { show("请等待当前设备操作结束", true); return; }
        boolean opening = cmd >= Protocol.UNLOCK_PIN && cmd <= Protocol.VERIFY_CARD;
        working = true;
        if (opening) showReceipt(prompt, false);
        else show(prompt, false);
        lan.send(cmd, data, seconds, new LockLan.Callback() {
            @Override public void result(int status, byte[] bytes) {
                working = false;
                if (status == Protocol.OK) {
                    success.done(bytes);
                    if (opening) refresh(false);
                    render();
                } else {
                    if (status == Protocol.ADMIN_REQUIRED) admin = false;
                    String message = Protocol.message(status, bytes);
                    if (status == Protocol.NOT_CONFIGURED && (cmd == Protocol.VERIFY_FACE ||
                            cmd == Protocol.ENROLL_FACE || cmd == Protocol.DELETE_FACE)) {
                        message = "门锁端人脸识别未配置。USB 摄像头预览版可使用密码开锁";
                    } else if (status == Protocol.DENIED && deniedMessage != null) {
                        message = deniedMessage;
                    } else if (status == Protocol.DENIED && (cmd == Protocol.CHECK_PIN || cmd == Protocol.UNLOCK_PIN)) {
                        message = "开锁 PIN 不正确，请用平时开锁的 PIN";
                    }
                    if (opening) showReceipt(message, true);
                    else show(message, true);
                    if (status == Protocol.LOCKOUT) refresh(false);
                }
            }

            @Override public void error(String message) {
                working = false;
                if (opening) showReceipt(message, true);
                else show(message, true);
            }
        });
    }

    private void adminLogin() {
        if (!adminReady) { show("请先在门锁实体键盘的 SETTINGS 中设置管理员 PIN", true); return; }
        if (retry(true) > 0) { show("管理员 PIN 锁定中，请稍后重试", true); return; }
        pinDialog("管理员 PIN", false, false, pin ->
                submit(Protocol.ADMIN_LOGIN, Protocol.pin(pin), 10, "正在验证管理员…", data -> {
                    admin = true; show("管理员会话已建立", false);
                }));
    }

    private void unlock(int command, byte[] data, String prompt, int seconds) {
        submit(command, data, seconds, prompt, bytes ->
                showReceipt("门锁已执行开锁和回锁指令", false));
    }

    private void enroll(int command, String prompt, int seconds) {
        submit(command, Protocol.EMPTY, seconds, prompt, data -> {
            if (data.length == 2) show("录入成功 · 模板 ID " + Protocol.u16(data, 0), false);
            else show("设备未返回模板 ID，请在门锁上核对", true);
        });
    }

    private void deleteTemplate(boolean face) {
        pinDialog(face ? "删除人脸模板" : "删除指纹模板", false, false, value -> {
            int id = Integer.parseInt(value);
            confirm("确认删除模板", "模板 ID " + id,
                    () -> submit(face ? Protocol.DELETE_FACE : Protocol.DELETE_FINGER, Protocol.id(id), 18,
                            "正在删除模板…", bytes -> show("模板删除成功 · ID " + id, false)));
        }, true);
    }

    private void loadCards() {
        if (working || !admin || lan.busy()) return;
        cards.clear();
        working = true;
        show("正在读取授权卡…", false);
        readCard(0);
    }

    private void readCard(int index) {
        if (index == 32) { working = false; show("已读取 " + cards.size() + " 张授权卡", false); return; }
        lan.send(Protocol.CARD_AT, new byte[]{(byte) index}, 10, new LockLan.Callback() {
            @Override public void result(int status, byte[] data) {
                if (status == Protocol.OK && (data.length == 4 || data.length == 7 || data.length == 10)) {
                    cards.add(Protocol.uid(data));
                    readCard(index + 1);
                } else {
                    working = false;
                    if (status == Protocol.ADMIN_REQUIRED) admin = false;
                    if (status == Protocol.NOT_FOUND) show("已读取 " + cards.size() + " 张授权卡", false);
                    else show(status == Protocol.OK ? "UID 响应长度错误" : Protocol.message(status, data), true);
                }
            }

            @Override public void error(String message) { working = false; show(message, true); }
        });
    }

    private void loadLog(int index) {
        if (working || lan.busy()) return;
        working = true;
        show("正在读取门锁日志…", false);
        readLog(index, Protocol.LOG_V2);
    }

    private void readLog(int index, int command) {
        lan.send(command, new byte[]{(byte) index}, 10, new LockLan.Callback() {
            @Override public void result(int status, byte[] data) {
                if (status == Protocol.INVALID && command == Protocol.LOG_V2) {
                    readLog(index, Protocol.LOG_AT);
                    return;
                }
                working = false;
                if (status == Protocol.OK && (data.length == 14 || data.length == 17)) {
                    record = data.clone();
                    logIndex = index;
                    show("", false);
                } else {
                    if (status == Protocol.ADMIN_REQUIRED) admin = false;
                    show(Protocol.message(status, data), true);
                }
            }

            @Override public void error(String message) { finishWifi(message, true); }
        });
    }

    private void wifiDialog() {
        LinearLayout body = column();
        body.setPadding(dp(22), dp(8), dp(22), 0);
        body.addView(text("1. 在门锁 SETTINGS → Wi-Fi setup 显示二维码。\n2. 扫码后连接门锁热点（默认 xy），提示无互联网时选择保持连接。\n3. 填写门锁要连接的 2.4 GHz Wi-Fi 或另一台手机的热点。", 14, MUTED, false));
        action(body, "扫码填入配网码", true, true, () ->
                startActivityForResult(new Intent(this, WifiSetupScanner.class), WIFI_SETUP_SCAN));
        EditText code = networkField(body, "配网码（也可手动粘贴）", "", true);
        setupCodeInput = code;
        EditText ssid = networkField(body, "目标 Wi-Fi 或热点名称", "", false);
        EditText password = networkField(body, "目标 Wi-Fi 或热点密码", "", true);
        ScrollView form = new ScrollView(this);
        form.addView(body);
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle("门锁热点配网")
                .setView(form).setNegativeButton("取消", null).setNeutralButton("Wi-Fi 设置", null)
                .setPositiveButton("开始配网", null).create();
        dialog.setOnDismissListener(ignored -> setupCodeInput = null);
        dialog.setOnShowListener(ignored -> {
            dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
            dialog.getButton(AlertDialog.BUTTON_NEUTRAL).setOnClickListener(view ->
                    startActivity(new Intent(Settings.ACTION_WIFI_SETTINGS)));
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
                String setupCode = code.getText().toString().replaceAll("\\s+", "").toLowerCase(Locale.ROOT);
                if (!WifiSetupScanner.valid(setupCode)) {
                    code.setError("请扫描门锁屏幕，或粘贴完整的 Setup code");
                    return;
                }
                byte[] name = ssid.getText().toString().getBytes(StandardCharsets.UTF_8);
                byte[] key = password.getText().toString().getBytes(StandardCharsets.UTF_8);
                String payload = null;
                if (name.length != 0 || key.length != 0) {
                    if (name.length == 0 || name.length > 32) {
                        ssid.setError("Wi-Fi 名称须为 1–32 字节");
                        return;
                    }
                    if (key.length < 8 || key.length > 64 || (key.length == 64 &&
                            !password.getText().toString().matches("[0-9a-fA-F]{64}"))) {
                        password.setError("输入 8–63 字节密码或 64 位十六进制密钥");
                        return;
                    }
                    byte[] profile = new byte[2 + name.length + key.length];
                    profile[0] = (byte) name.length;
                    profile[1] = (byte) key.length;
                    System.arraycopy(name, 0, profile, 2, name.length);
                    System.arraycopy(key, 0, profile, 2 + name.length, key.length);
                    payload = Protocol.uid(profile).toLowerCase(Locale.ROOT);
                    Arrays.fill(profile, (byte) 0);
                }
                Arrays.fill(key, (byte) 0);
                password.setText("");
                code.setText("");
                dialog.dismiss();
                applyWifi(setupCode, payload);
            });
        });
        dialog.show();
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == FACE_ENROLL || request == FACE_UNLOCK) {
            boolean authorized = phoneAuthentication;
            phoneAuthentication = false;
            if (!authorized || result != RESULT_OK || data == null) { render(); return; }
            String device = data.getStringExtra(PhoneFaceCamera.DEVICE);
            if (device == null || !device.equals(biometricDevice())) return;
            if (request == FACE_ENROLL) {
                show("手机人脸已录入。请在设备页试用摄像头刷脸开锁", false);
                return;
            }
            try {
                FaceCredential credential = FaceCredential.load(this, device);
                byte[] pin = credential.pin.clone();
                credential.clear();
                phoneAuthentication = true;
                finishPhoneUnlock(device, pin, SystemClock.elapsedRealtime() + 5000);
            } catch (Exception e) {
                show("无法读取人脸开锁凭据，请重新录入", true);
            }
            return;
        }
        if (request != WIFI_SETUP_SCAN || result != RESULT_OK || data == null) return;
        String code = data.getStringExtra(WifiSetupScanner.CODE);
        if (!WifiSetupScanner.valid(code)) return;
        if (setupCodeInput == null) wifiDialog();
        setupCodeInput.setText(code);
        setupCodeInput.setError(null);
        setupCodeInput.clearFocus();
    }

    private void applyWifi(String setupCode, String profile) {
        if (lan.active()) lan.disconnect("配网完成后请重新连接门锁");
        working = true;
        show("正在配网，请保持连接门锁热点…", false);
        NetworkUnlock.Config current = networkConfig;
        NetworkUnlock.Config setup = new NetworkUnlock.Config("192.168.4.1", setupCode.substring(0, 64),
                setupCode.substring(65), current.relay, current.relayToken);
        networkWorker.execute(() -> {
            try {
                NetworkUnlock.HttpReply initial = network.lanCall(setup, "/v1/setup", null, 4000, 96);
                checkSetupReply(initial.status);
                if (!initial.body.startsWith("2 ") && profile != null) {
                    int status = network.lanCall(setup, "/v1/setup", profile, 4000, 96).status;
                    if (status != 202 && status != 409) checkSetupReply(status);
                }
                long deadline = SystemClock.elapsedRealtime() + 37000;
                NetworkUnlock.HttpReply status = initial;
                if (profile != null && initial.body.startsWith("3 ")) status = null;
                while (SystemClock.elapsedRealtime() < deadline) {
                    if (status != null && status.body.startsWith("2 ")) {
                        String[] fields = status.body.split(" ");
                        if (fields.length == 3 && fields[1].equals("0.0.0.0")) {
                            throw new IOException("门锁 Wi-Fi 连接已断开，请重新配网");
                        }
                        if (fields.length != 3) throw new IOException("配网返回信息不完整");
                        NetworkUnlock.Config next = new NetworkUnlock.Config(fields[1], setup.fingerprint,
                                fields[2], current.relay, current.relayToken);
                        if (next.validationError() != null) throw new IOException("门锁未取得可用的私有局域网地址");
                        network.save(next);
                        handler.post(() -> {
                            clearLockSnapshot();
                            networkConfig = next;
                            finishWifi("配网成功。手机切换到刚填写的 Wi-Fi 或热点，再点「连接门锁」 · " + next.lanAddress, false);
                        });
                        return;
                    }
                    if (status != null && status.body.startsWith("3 ")) {
                        throw new IOException("门锁连接失败，请核对 Wi-Fi 名称、密码和 2.4 GHz 频段");
                    }
                    if (status != null && profile == null && status.body.startsWith("0 ")) {
                        throw new IOException("请填写目标 Wi-Fi 或热点的名称和密码");
                    }
                    Thread.sleep(900);
                    try {
                        status = network.lanCall(setup, "/v1/setup", null, 3500, 96);
                    } catch (SSLHandshakeException e) {
                        throw e;
                    } catch (IOException e) {
                        // The lock can change AP channel while joining the home Wi-Fi.
                        status = null;
                        continue;
                    }
                    checkSetupReply(status.status);
                }
                throw new IOException("未收到配网结果。重新连门锁热点后，可用同一个配网码查询，Wi-Fi 名称和密码留空");
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            } catch (Exception e) {
                String message = e instanceof SSLHandshakeException ? "门锁证书验证失败，请重新扫描门锁屏幕" :
                        e.getMessage() != null ? e.getMessage() : "配网异常，请检查门锁和手机网络";
                handler.post(() -> finishWifi(message, true));
            }
        });
    }

    private static void checkSetupReply(int status) throws IOException {
        if (status == 200) return;
        if (status == 401) throw new IOException("配网码已失效或输入错误，请重新打开门锁 Wi-Fi setup 并扫码");
        if (status == 403) throw new IOException("请连接门锁临时热点，并确认配网窗口仍开放");
        if (status == 400) throw new IOException("Wi-Fi 参数无效，请核对后重试");
        throw new IOException("门锁配网接口不可用，请检查固件版本");
    }

    private void finishWifi(String message, boolean error) {
        working = false;
        show(message, error);
    }

    private void renderMonitoring() {
        section("门磁状态与开锁回执");
        LinearLayout panel = card(content);
        boolean online = remoteState != null && remoteState.optBoolean("online");
        boolean freshLan = lan.ready() && SystemClock.elapsedRealtime() - stateAt <= 35000;
        boolean recentBle = bleDoor > 0 && SystemClock.elapsedRealtime() - bleDoorAt <= 35000;
        boolean fromBle = recentBle && (!freshLan || bleDoorAt > stateAt);
        int door = fromBle ? bleDoor : freshLan ? lanDoor : online ? remoteState.optInt("door") : 0;
        panel.addView(text(LockTimeline.door(door), 18, TEXT, true));
        if (fromBle) panel.addView(text("本次蓝牙回执中的门磁读数", 13, MUTED, false));
        if (door == 3) panel.addView(text("门已打开 30 秒，请检查是否关好", 14, WARNING, true));
        panel.addView(text(unlockReceipt.isEmpty() ? "开锁回执 · 暂无" : "开锁回执 · " + unlockReceipt,
                14, unlockReceiptError ? DANGER : TEXT, false));
        JSONObject opened = lanLastOpen != null ? lanLastOpen :
                remoteState == null ? null : remoteState.optJSONObject("last_open");
        if (opened != null) panel.addView(text("最近开门 " + LockTimeline.eventTime(opened), 14, TEXT, false));
        if (!networkConfig.remoteReady()) {
            panel.addView(text("在同一 Wi-Fi 下可接收开门、未关门和震动通知。", 14, MUTED, false));
            space(panel, 8);
            action(panel, LockAlerts.running ? "停止事件通知" : "开启事件通知", false, !working, this::toggleAlerts);
            return;
        }
        String status = remoteState == null ? "尚未取得远程状态" : online ? "远程在线" : "远程离线";
        panel.addView(text(monitorError.isEmpty() ? status : monitorError, 14, online ? SUCCESS : MUTED, false));
        if (remoteState != null) {
            long seen = remoteState.optLong("seen");
            if (seen > 0) panel.addView(text("最后在线 " + LockTimeline.chinaTime(seen), 13, MUTED, false));
            String version = remoteState.optString("version");
            if (!version.isEmpty()) panel.addView(text("固件 " + version, 13, MUTED, false));
            int ota = remoteState.optInt("ota");
            if (ota > 0 && ota < 5) {
                String[] labels = {"", "正在升级", "升级失败或中断", "等待门锁空闲并重启", "升级已确认"};
                panel.addView(text(labels[ota], 14, ota == 2 ? DANGER : MUTED, false));
            }
            String available = remoteState.optString("available");
            if (online && remoteState.optInt("ota_supported") == 1 && ota != 1 && ota != 3 &&
                    LockTimeline.newerVersion(available, version)) {
                action(panel, "升级至 " + available, false, !working,
                        () -> confirm("确认远程固件升级", "门锁会验证签名，并在空闲时重启。",
                                () -> pinDialog("管理员 PIN", false, false, this::upgradeFirmware)));
            }
        }
        space(panel, 8);
        two(panel, "刷新远程状态", () -> refreshRemote(false),
                LockAlerts.running ? "停止事件通知" : "开启事件通知", this::toggleAlerts, !working);
    }

    private void refreshRemote(boolean events) {
        NetworkUnlock.Config config = networkConfig;
        if (!config.remoteReady() || monitorPending || working) return;
        monitorPending = true;
        if (events) {
            working = true;
            show("正在同步联网记录…", false);
        }
        networkWorker.execute(() -> {
            try {
                JSONObject state = new JSONObject(NetworkUnlock.relayData(config, "/v1/app/status"));
                JSONArray logs = events ? new JSONArray(NetworkUnlock.relayData(config, "/v1/app/events")) : null;
                handler.post(() -> {
                    if (isDestroyed()) return;
                    monitorPending = false;
                    if (events) working = false;
                    if (config.relay.equals(networkConfig.relay) && config.relayToken.equals(networkConfig.relayToken)) {
                        remoteState = state;
                        monitorError = "";
                        if (logs != null) {
                            remoteEvents = logs;
                            resultText = "";
                        }
                    }
                    render();
                });
            } catch (Exception e) {
                handler.post(() -> {
                    if (isDestroyed()) return;
                    monitorPending = false;
                    if (events) {
                        working = false;
                        show("同步失败，请检查远程服务地址和 App 令牌", true);
                    } else if (config.relay.equals(networkConfig.relay) &&
                            config.relayToken.equals(networkConfig.relayToken)) {
                        monitorError = "远程状态暂时无法获取";
                        if (remoteState != null) {
                            remoteState.remove("online");
                        }
                        render();
                    }
                });
            }
        });
    }

    private void upgradeFirmware(String pin) {
        if (working || pin.length() < 6) return;
        working = true;
        show("正在提交升级请求…", false);
        NetworkUnlock.Config config = networkConfig;
        networkWorker.execute(() -> {
            try {
                NetworkUnlock.Result result = network.upgrade(config, pin);
                handler.post(() -> {
                    if (isDestroyed()) return;
                    finishWifi(result.message, result.error);
                    refreshRemote(false);
                });
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        });
    }

    private void toggleAlerts() {
        if (LockAlerts.running) {
            stopService(new Intent(this, LockAlerts.class));
            handler.postDelayed(this::render, 350);
        } else if (Build.VERSION.SDK_INT >= 33 &&
                checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, ALERT_PERMISSION);
        } else {
            startAlertService();
        }
    }

    private void startAlertService() {
        startForegroundService(new Intent(this, LockAlerts.class));
        handler.postDelayed(this::render, 350);
    }

    private void confirm(String title, String message, Runnable accept) {
        new AlertDialog.Builder(this).setTitle(title).setMessage(message)
                .setNegativeButton("取消", null).setPositiveButton("确认", (d, which) -> accept.run()).show();
    }

    private EditText digits(String hint, boolean masked, int max) {
        EditText field = new EditText(this);
        field.setSingleLine(true);
        field.setHint(hint);
        field.setInputType(InputType.TYPE_CLASS_NUMBER | (masked ? InputType.TYPE_NUMBER_VARIATION_PASSWORD : 0));
        field.setKeyListener(DigitsKeyListener.getInstance("0123456789"));
        if (masked) field.setTransformationMethod(android.text.method.PasswordTransformationMethod.getInstance());
        field.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(max)});
        return field;
    }

    private void pinDialog(String title, boolean change, boolean confirm, TextAction accept) {
        pinDialog(title, change, confirm, accept, false);
    }

    private void pinDialog(String title, boolean change, boolean confirm, TextAction accept, boolean templateId) {
        LinearLayout body = column();
        body.setPadding(dp(22), dp(8), dp(22), 0);
        EditText first = digits(templateId ? "模板 ID（0–65535）" : change ? "新密码（6–15 位）" : "输入数字 PIN",
                !templateId, templateId ? 5 : 15);
        body.addView(first);
        EditText second = confirm ? digits("再次输入新密码", true, 15) : null;
        if (second != null) body.addView(second);
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle(title).setView(body)
                .setNegativeButton("取消", null).setPositiveButton("确认", null).create();
        pinDialogShowing = true;
        dialog.setOnDismissListener(ignored -> pinDialogShowing = false);
        dialog.setOnShowListener(ignored -> {
            if (!templateId) dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
            dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE);
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
                if (working || lan.busy()) {
                    first.setError("设备操作进行中，请稍后点确认");
                    return;
                }
                String value = first.getText().toString();
                if (value.isEmpty() || (!templateId && value.length() < 6) ||
                        (templateId && Integer.parseInt(value) > 65535)) {
                    first.setError("请检查输入范围");
                    return;
                }
                if (second != null && !value.contentEquals(second.getText())) {
                    second.setError("两次输入不一致");
                    return;
                }
                first.setText("");
                if (second != null) second.setText("");
                dialog.dismiss();
                accept.accept(value);
            });
            first.requestFocus();
        });
        dialog.show();
    }
}


