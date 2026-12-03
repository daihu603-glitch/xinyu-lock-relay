package cn.xinyu.lock;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputFilter;
import android.text.InputType;
import android.text.method.DigitsKeyListener;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.*;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public final class MainActivity extends Activity implements LockBle.Observer {
    private static final int BG = 0xff0b121b, SURFACE = 0xff121e2a, SURFACE_2 = 0xff192938,
            BORDER = 0xff293c4c, TEXT = 0xffeef5f7, MUTED = 0xffacc0cd,
            MINT = 0xff62d6b3, GOLD = 0xfff4c67a, ERROR = 0xffffa5a5;
    private static final int BLUETOOTH_REQUEST = 10, ENABLE_BLUETOOTH = 11;
    private static final String[] PERMISSIONS = {
            Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT
    };

    private static final class DeviceEntry {
        final BluetoothDevice device;
        final String name;
        final int rssi;

        DeviceEntry(BluetoothDevice device, String name, int rssi) {
            this.device = device; this.name = name; this.rssi = rssi;
        }
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Map<String, DeviceEntry> devices = new LinkedHashMap<>();
    private final List<String> cards = new ArrayList<>();
    private LockBle ble;
    private LinearLayout root, content;
    private ScrollView scroll;
    private int tab, scrollTab = -1, lastDoorRetry, lastAdminRetry, tamper, logIndex;
    private long uptime, stateAt;
    private boolean scanning, admin, pinReady, adminReady, working, resultError;
    private String linkText = "未连接", resultText = "";
    private byte[] record;

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        ble = new LockBle(this, this);
        root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(BG);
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

    @Override protected void onDestroy() {
        handler.removeCallbacksAndMessages(null);
        ble.close();
        super.onDestroy();
    }

    private final Runnable clock = new Runnable() {
        @Override public void run() {
            if (ble.ready() && tab == 0 && (lastDoorRetry > 0 || lastAdminRetry > 0)) {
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
        button.setTextColor(enabled ? primary ? BG : TEXT : MUTED);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(0x3362d6b3),
                shape(enabled && primary ? MINT : SURFACE_2, 10, enabled && primary ? 0 : BORDER), null));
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
        heading.addView(text("心宇门锁管理", 25, TEXT, true));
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
                line.addView(text(resultText, 14, GOLD, false), new LinearLayout.LayoutParams(0, -2, 1));
                feedback.addView(line);
            } else {
                feedback.addView(text(resultText, 14, resultError ? ERROR : MINT, false));
            }
            space(content, 12);
        }

        if (tab == 0) renderDevice();
        else if (tab == 1) renderCredentials();
        else renderAudit();

        LinearLayout nav = row();
        nav.setPadding(dp(12), dp(6), dp(12), dp(8));
        String[] labels = {"设备", "凭据", "日志"};
        for (int i = 0; i < labels.length; i++) {
            final int next = i;
            Button item = button(labels[i], tab == i, true, () -> {
                tab = next;
                if (!working) resultText = "";
                render();
                if (!working && ble.ready()) refresh(false);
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
        device.addView(text(linkText, 15, ble.ready() ? MINT : MUTED, true));
        space(device, 8);
        if (ble.ready()) {
            device.addView(text("运行 " + uptime + " 秒   ·   门锁 PIN " + (pinReady ? "已配置" : "未配置"), 14, MUTED, false));
            device.addView(text("最近震动  " + (tamper == 3 ? "重度" : tamper == 2 ? "中度" : "本次运行暂无"), 14,
                    tamper >= 2 ? GOLD : MUTED, false));
            if (retry(false) > 0) device.addView(text("门锁 PIN 锁定 " + retry(false) + " 秒", 14, GOLD, true));
            space(device, 12);
            two(device, "刷新状态", () -> refresh(true), "断开连接", () -> ble.disconnect("已主动断开"), !working);
        } else if (ble.active()) {
            device.addView(text("首次连接时，请在门锁屏幕查看配对码。", 14, MUTED, false));
            space(device, 10);
            action(device, "取消连接", false, true, () -> ble.disconnect("已取消连接"));
        } else {
            device.addView(text("首次配对请先在门锁主菜单按 *。在系统提示中输入门锁屏幕显示的六位配对码。", 14, MUTED, false));
            space(device, 12);
            action(device, scanning ? "正在搜索…" : "搜索附近门锁", true, !scanning, this::requestScan);
            for (DeviceEntry entry : devices.values()) {
                space(device, 8);
                String label = entry.name + "   ·   " + entry.device.getAddress().substring(9) + "   ·   " + entry.rssi + " dBm";
                action(device, label, false, true, () -> {
                    scanning = false;
                    ble.connect(entry.device);
                    render();
                });
            }
        }

        section("开锁验证");
        LinearLayout unlock = card(content);
        boolean usable = ble.ready() && !working;
        action(unlock, "密码开锁", true, usable && pinReady && retry(false) == 0,
                () -> pinDialog("门锁密码", false, false, pin -> unlock(Protocol.UNLOCK_PIN, Protocol.pin(pin), "正在校验密码…", 15)));
        space(unlock, 8);
        two(unlock, "指纹验证", () -> unlock(Protocol.VERIFY_FINGER, Protocol.EMPTY, "请在门锁指纹模块按下手指", 25),
                "人脸识别", () -> unlock(Protocol.VERIFY_FACE, Protocol.EMPTY, "请正对门锁摄像头", 20), usable);
        space(unlock, 8);
        action(unlock, "刷卡验证", false, usable,
                () -> unlock(Protocol.VERIFY_CARD, Protocol.EMPTY, "请将卡片贴近门锁读卡区", 22));
    }

    private void renderCredentials() {
        LinearLayout session = card(content);
        session.addView(text("管理员会话", 18, TEXT, true));
        session.addView(text(admin ? "已授权 · 闲置 60 秒自动失效" : "凭据维护和日志需要管理员 PIN",
                14, admin ? MINT : MUTED, false));
        space(session, 10);
        action(session, admin ? "退出管理员会话" : "管理员登录", true, ble.ready() && !working,
                admin ? () -> submit(Protocol.ADMIN_LOGOUT, Protocol.EMPTY, 8, "正在退出…", bytes -> {
                    admin = false; cards.clear(); record = null; show("管理员会话已退出", false);
                }) : this::adminLogin);
        if (!admin) return;

        section("密码与授权卡");
        LinearLayout credentials = card(content);
        action(credentials, "修改门锁密码", false, !working,
                () -> pinDialog("设置新门锁密码", true, true,
                        pin -> submit(Protocol.SET_PIN, Protocol.pin(pin), 8, "正在保存密码…", bytes -> {
                            show("设备已保存新密码", false); refresh(false);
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

        section("生物识别");
        LinearLayout biometrics = card(content);
        two(biometrics, "录入指纹", () -> enroll(Protocol.ENROLL_FINGER, "请在门锁按压并抬起三次手指", 52),
                "删除指纹", () -> deleteTemplate(false), !working);
        space(biometrics, 8);
        two(biometrics, "录入人脸", () -> enroll(Protocol.ENROLL_FACE, "请正对门锁摄像头", 20),
                "删除人脸", () -> deleteTemplate(true), !working);
    }

    private void renderAudit() {
        LinearLayout audit = card(content);
        audit.addView(text("访问与告警记录", 18, TEXT, true));
        space(audit, 6);
        if (!admin) {
            audit.addView(text("登录管理员后，可读取设备中保存的最近 32 条记录。", 14, MUTED, false));
            space(audit, 10);
            action(audit, "管理员登录", true, ble.ready() && !working, this::adminLogin);
            return;
        }
        action(audit, "读取最新记录", true, !working, () -> loadLog(0));
        if (record == null) return;
        String[] methods = {"门锁密码", "指纹", "人脸", "授权卡", "远程", "管理员", "震动告警"};
        String[] results = {"拒绝", "成功", "超时", "锁定"};
        int method = Protocol.u8(record[12]);
        int result = Protocol.u8(record[13]);
        String outcome = method == 6 ? result == 3 ? "重度" : "中度" :
                result < results.length ? results[result] : "未知结果";
        space(audit, 14);
        audit.addView(text("#" + Protocol.u32(record, 0) + "   " +
                (method < methods.length ? methods[method] : "未知方式") + "   " + outcome, 17, TEXT, true));
        audit.addView(text("启动 " + Protocol.u32(record, 4) + "   ·   开机后 " +
                Protocol.u32(record, 8) + " 秒", 14, MUTED, false));
        space(audit, 12);
        two(audit, "更新一条", () -> { if (logIndex > 0) loadLog(logIndex - 1); },
                "更早一条", () -> { if (logIndex < 31) loadLog(logIndex + 1); }, !working);
    }

    private void requestScan() {
        for (String permission : PERMISSIONS) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                requestPermissions(PERMISSIONS, BLUETOOTH_REQUEST);
                return;
            }
        }
        if (!ble.enabled()) {
            startActivityForResult(new Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), ENABLE_BLUETOOTH);
            return;
        }
        devices.clear();
        scanning = true;
        resultText = "";
        ble.scan();
        render();
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] grants) {
        super.onRequestPermissionsResult(request, permissions, grants);
        if (request != BLUETOOTH_REQUEST) return;
        for (String permission : PERMISSIONS) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                show("请在系统应用权限中允许附近设备", true);
                return;
            }
        }
        requestScan();
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == ENABLE_BLUETOOTH && result == RESULT_OK) requestScan();
    }

    @Override public void connection(boolean ready, String message) {
        linkText = message;
        if (!ready) {
            admin = false; pinReady = false; adminReady = false; uptime = 0; tamper = 0;
            lastDoorRetry = lastAdminRetry = 0;
            cards.clear(); record = null;
        } else {
            resultText = "";
        }
        render();
        if (ready) refresh(false);
    }

    @Override public void device(BluetoothDevice device, String label, int rssi) {
        if (!devices.containsKey(device.getAddress())) {
            devices.put(device.getAddress(), new DeviceEntry(device, label, rssi));
            render();
        }
    }

    @Override public void scanEnded(String message) {
        scanning = false;
        if (devices.isEmpty()) show(message.equals("搜索结束") ? "未发现门锁，请确认距离及固件版本" : message, true);
        else render();
    }

    private void show(String message, boolean error) {
        resultText = message;
        resultError = error;
        render();
    }

    private void refresh(boolean announce) {
        if (!ble.ready() || working || ble.busy()) return;
        ble.send(Protocol.STATE, Protocol.EMPTY, 8, new LockBle.Callback() {
            @Override public void result(int status, byte[] bytes) {
                if (status != Protocol.OK || bytes.length != 8) { show("设备状态响应异常", true); return; }
                admin = (bytes[0] & 1) != 0;
                pinReady = (bytes[0] & 2) != 0;
                adminReady = (bytes[0] & 4) != 0;
                lastDoorRetry = Protocol.u8(bytes[1]);
                lastAdminRetry = Protocol.u8(bytes[2]);
                tamper = Protocol.u8(bytes[3]);
                uptime = Protocol.u32(bytes, 4);
                stateAt = SystemClock.elapsedRealtime();
                if (announce) show("设备状态已更新", false);
                else render();
            }

            @Override public void error(String message) { show(message, true); }
        });
    }

    private interface Success { void done(byte[] data); }
    private interface TextAction { void accept(String value); }

    private void submit(int cmd, byte[] data, int seconds, String prompt, Success success) {
        if (working || ble.busy()) { show("请等待当前设备操作结束", true); return; }
        working = true;
        show(prompt, false);
        ble.send(cmd, data, seconds, new LockBle.Callback() {
            @Override public void result(int status, byte[] bytes) {
                working = false;
                if (status == Protocol.OK) {
                    success.done(bytes);
                    render();
                } else {
                    if (status == Protocol.ADMIN_REQUIRED) admin = false;
                    show(Protocol.message(status, bytes), true);
                    if (status == Protocol.LOCKOUT) refresh(false);
                }
            }

            @Override public void error(String message) { working = false; show(message, true); }
        });
    }

    private void adminLogin() {
        if (!adminReady) { show("门锁固件尚未配置管理员 PIN", true); return; }
        if (retry(true) > 0) { show("管理员 PIN 锁定中，请稍后重试", true); return; }
        pinDialog("管理员 PIN", false, false, pin ->
                submit(Protocol.ADMIN_LOGIN, Protocol.pin(pin), 10, "正在验证管理员…", data -> {
                    admin = true; show("管理员会话已建立", false);
                }));
    }

    private void unlock(int command, byte[] data, String prompt, int seconds) {
        submit(command, data, seconds, prompt, bytes ->
                show("门锁已执行开锁和回锁指令", false));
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
        if (working || !admin || ble.busy()) return;
        cards.clear();
        working = true;
        show("正在读取授权卡…", false);
        readCard(0);
    }

    private void readCard(int index) {
        if (index == 32) { working = false; show("已读取 " + cards.size() + " 张授权卡", false); return; }
        ble.send(Protocol.CARD_AT, new byte[]{(byte) index}, 10, new LockBle.Callback() {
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
        submit(Protocol.LOG_AT, new byte[]{(byte) index}, 10, "正在读取门锁日志…", data -> {
            if (data.length != 14) { show("日志响应格式错误", true); return; }
            record = data.clone();
            logIndex = index;
            resultText = "";
        });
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
        dialog.setOnShowListener(ignored -> {
            if (!templateId) dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
            dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE);
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
                String value = first.getText().toString();
                if (value.isEmpty() || (change && value.length() < 6) ||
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


