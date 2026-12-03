package cn.xinyu.lock;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.BluetoothStatusCodes;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanRecord;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;

import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Collections;
import java.util.UUID;

import javax.crypto.Cipher;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

/** A single authenticated BLE PIN submission, followed by receipt reads only. */
final class LockBle extends BluetoothGattCallback {
    private static final UUID SERVICE = uuid("0"), CHALLENGE = uuid("1"), UNLOCK = uuid("2"), RECEIPT = uuid("3");
    private static final UUID DOOR_RECEIPT = uuid("4");
    private static final ParcelUuid SERVICE_FILTER = new ParcelUuid(SERVICE);
    private static final byte[] REQUEST_DOMAIN = "Xinyu BLE unlock v1".getBytes(StandardCharsets.US_ASCII);
    private static final byte[] RECEIPT_DOMAIN = "Xinyu BLE receipt v1".getBytes(StandardCharsets.US_ASCII);
    private static final int NONCE_SIZE = 12;
    private static final String UNKNOWN = "开锁回执超时或中断，结果未知，请核实门锁状态";
    interface Listener {
        void stage(String message);
        void result(String message, boolean error, int door);
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final byte[] pin, token;
    private final byte[] binding;
    private final Context context;
    private final Listener listener;
    private final BluetoothLeScanner scanner;
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic receipt;
    private byte[] challenge;
    private boolean scanning, submitted, closed, otherLock, legacyLock;
    private int door = -1;

    LockBle(Context context, BluetoothAdapter adapter, String code, String token, Listener listener) {
        this.context = context;
        this.listener = listener;
        this.scanner = adapter.getBluetoothLeScanner();
        this.pin = Protocol.pin(code);
        this.token = Protocol.card(token);
        this.binding = Protocol.bleBinding(this.token);
    }

    private static UUID uuid(String suffix) { return UUID.fromString("e0911422-0a0e-4abd-8b2e-31b4cd9fcbc" + suffix); }

    private final ScanCallback scan = new ScanCallback() {
        @Override public void onScanResult(int type, ScanResult result) {
            handler.post(() -> {
                if (closed || !scanning) return;
                ScanRecord record = result.getScanRecord();
                byte[] found = record == null ? null : record.getServiceData(SERVICE_FILTER);
                if (found == null || found.length != binding.length) {
                    legacyLock = true;
                    return;
                }
                if (!MessageDigest.isEqual(binding, found)) {
                    otherLock = true;
                    return;
                }
                try {
                    scanner.stopScan(this);
                    scanning = false;
                    listener.stage("已找到绑定门锁，正在连接蓝牙…");
                    gatt = result.getDevice().connectGatt(context, false, LockBle.this, BluetoothDevice.TRANSPORT_LE);
                    if (gatt == null) fail("蓝牙连接失败");
                } catch (RuntimeException error) { fail("蓝牙连接失败"); }
            });
        }

        @Override public void onScanFailed(int error) {
            handler.post(() -> { if (!closed && scanning) fail("蓝牙扫描失败，请检查附近设备权限"); });
        }
    };

    void start() {
        try {
            if (scanner == null) { fail("请先开启手机蓝牙"); return; }
            ScanFilter filter = new ScanFilter.Builder().setServiceUuid(SERVICE_FILTER).build();
            scanning = true;
            listener.stage("正在搜索已绑定门锁…");
            scanner.startScan(Collections.singletonList(filter),
                    new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scan);
            handler.postDelayed(() -> {
                if (!scanning) return;
                if (otherLock) fail("附近门锁与已保存凭据不匹配，请确认目标门锁和配网信息");
                else if (legacyLock) fail("发现旧版门锁，请先升级固件以启用固定蓝牙绑定");
                else fail("未发现已绑定门锁，请靠近门锁并确认设备已通电");
            }, 6500);
            handler.postDelayed(() -> fail("蓝牙连接超时"), 27000);
        } catch (RuntimeException error) { fail("蓝牙不可用，请检查附近设备权限"); }
    }

    private void onGatt(BluetoothGatt target, Runnable action) {
        handler.post(() -> {
            if (closed || target != gatt) return;
            try { action.run(); }
            catch (RuntimeException error) { fail("蓝牙通信异常"); }
        });
    }

    @Override public void onConnectionStateChange(BluetoothGatt target, int status, int state) {
        onGatt(target, () -> {
            if (status != BluetoothGatt.GATT_SUCCESS || state != BluetoothProfile.STATE_CONNECTED) {
                fail("蓝牙连接已断开");
            } else {
                listener.stage("蓝牙已连接，正在读取门锁验证信息…");
                if (!target.requestMtu(64)) fail("无法协商蓝牙数据长度");
            }
        });
    }

    @Override public void onMtuChanged(BluetoothGatt target, int mtu, int status) {
        onGatt(target, () -> {
            if (status != BluetoothGatt.GATT_SUCCESS || mtu < 46 || !target.discoverServices()) {
                fail("无法发现蓝牙开锁服务");
            }
        });
    }

    @Override public void onServicesDiscovered(BluetoothGatt target, int status) {
        onGatt(target, () -> {
            BluetoothGattService service = target.getService(SERVICE);
            if (status != BluetoothGatt.GATT_SUCCESS || service == null) {
                fail("门锁蓝牙开锁服务不可用");
                return;
            }
            BluetoothGattCharacteristic nonce = service.getCharacteristic(CHALLENGE);
            receipt = service.getCharacteristic(DOOR_RECEIPT);
            if (receipt == null) receipt = service.getCharacteristic(RECEIPT);
            if (nonce == null || receipt == null || service.getCharacteristic(UNLOCK) == null ||
                    !target.readCharacteristic(nonce)) fail("无法读取门锁蓝牙凭据");
        });
    }

    @Override public void onCharacteristicRead(BluetoothGatt target, BluetoothGattCharacteristic characteristic,
                                                byte[] value, int status) {
        receive(target, characteristic, value, status);
    }

    @Override @SuppressWarnings("deprecation")
    public void onCharacteristicRead(BluetoothGatt target, BluetoothGattCharacteristic characteristic, int status) {
        if (Build.VERSION.SDK_INT < 33) receive(target, characteristic, characteristic.getValue(), status);
    }

    private void receive(BluetoothGatt target, BluetoothGattCharacteristic characteristic, byte[] value, int status) {
        byte[] data = value == null ? new byte[0] : value.clone();
        onGatt(target, () -> {
            if (status != BluetoothGatt.GATT_SUCCESS) { fail("无法读取门锁蓝牙数据"); return; }
            try {
                if (CHALLENGE.equals(characteristic.getUuid()) && !submitted && data.length == NONCE_SIZE) {
                    challenge = data;
                    writePin(target, characteristic.getService().getCharacteristic(UNLOCK));
                } else if ((RECEIPT.equals(characteristic.getUuid()) || DOOR_RECEIPT.equals(characteristic.getUuid())) && submitted) {
                    if (data.length == 1 && data[0] == 1) {
                        handler.postDelayed(() -> onGatt(target, this::readReceipt), 400);
                    } else {
                        processReceipt(data);
                    }
                } else {
                    fail("门锁蓝牙数据格式错误");
                }
            } catch (GeneralSecurityException error) { fail("无法验证门锁蓝牙数据"); }
        });
    }

    @SuppressWarnings("deprecation")
    private void writePin(BluetoothGatt target, BluetoothGattCharacteristic unlock) throws GeneralSecurityException {
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.ENCRYPT_MODE, new SecretKeySpec(token, "AES"));
        cipher.updateAAD(withChallenge(REQUEST_DOMAIN));
        byte[] ciphertext = cipher.doFinal(pin);
        byte[] encrypted = Arrays.copyOf(cipher.getIV(), NONCE_SIZE + ciphertext.length);
        System.arraycopy(ciphertext, 0, encrypted, NONCE_SIZE, ciphertext.length);
        Arrays.fill(pin, (byte) 0);
        boolean sent;
        if (Build.VERSION.SDK_INT >= 33) {
            sent = target.writeCharacteristic(unlock, encrypted, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)
                    == BluetoothStatusCodes.SUCCESS;
        } else {
            unlock.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
            unlock.setValue(encrypted);
            sent = target.writeCharacteristic(unlock);
        }
        if (sent) submitted = true;
        else fail("无法提交蓝牙开锁请求");
    }

    @Override public void onCharacteristicWrite(BluetoothGatt target, BluetoothGattCharacteristic characteristic,
                                                 int status) {
        onGatt(target, () -> {
            if (!UNLOCK.equals(characteristic.getUuid())) return;
            if (status == BluetoothGatt.GATT_INSUFFICIENT_AUTHENTICATION) {
                complete("门锁蓝牙认证失败，请核对配网信息", true);
            } else if (status == BluetoothGatt.GATT_SUCCESS) {
                listener.stage("门锁已收到请求，正在等待开锁回执…");
                readReceipt();
            }
            else fail("蓝牙提交异常");
        });
    }

    private void readReceipt() {
        if (!gatt.readCharacteristic(receipt)) fail("无法读取开锁回执");
    }

    private void processReceipt(byte[] data) throws GeneralSecurityException {
        if ((data.length != 31 && data.length != 32) || data[0] != 0) { fail("无效开锁回执"); return; }
        byte[] nonce = Arrays.copyOfRange(data, 1, 1 + NONCE_SIZE);
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.DECRYPT_MODE, new SecretKeySpec(token, "AES"), new GCMParameterSpec(128, nonce));
        cipher.updateAAD(withChallenge(RECEIPT_DOMAIN));
        byte[] plain = cipher.doFinal(data, 1 + NONCE_SIZE, data.length - 1 - NONCE_SIZE);
        if (plain.length == 3) door = Protocol.u8(plain[2]);
        int status = Protocol.u8(plain[0]);
        if (status == Protocol.OK) complete("门锁已执行开锁和回锁指令", false);
        else if (status == Protocol.DENIED) complete("开锁 PIN 不正确", true);
        else if (status == Protocol.NOT_FOUND || status == Protocol.TIMEOUT) fail("开锁回执过期");
        else complete(Protocol.message(status, new byte[]{plain[1]}), true);
    }

    private byte[] withChallenge(byte[] domain) {
        byte[] aad = Arrays.copyOf(domain, domain.length + NONCE_SIZE);
        System.arraycopy(challenge, 0, aad, domain.length, NONCE_SIZE);
        return aad;
    }

    private void fail(String reason) { complete(submitted ? UNKNOWN : reason, true); }
    private void complete(String message, boolean error) {
        if (closed) return;
        close();
        listener.result(message, error, door);
    }

    void close() {
        closed = true;
        handler.removeCallbacksAndMessages(null);
        Arrays.fill(pin, (byte) 0);
        Arrays.fill(token, (byte) 0);
        try { if (scanning) scanner.stopScan(scan); } catch (SecurityException ignored) { }
        try { if (gatt != null) gatt.close(); } catch (SecurityException ignored) { }
    }
}
