package cn.xinyu.lock;

import android.annotation.SuppressLint;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.os.SystemClock;

import java.util.Arrays;
import java.util.Collections;
import java.util.UUID;

@SuppressLint("MissingPermission")
final class LockBle {
    static final UUID SERVICE = UUID.fromString("5d8c6f70-b824-4911-a481-a3e986220001");
    private static final UUID EXCHANGE = UUID.fromString("5d8c6f70-b824-4911-a481-a3e986220002");

    interface Observer {
        void connection(boolean ready, String text);
        void device(BluetoothDevice device, String label, int rssi);
        void scanEnded(String text);
    }

    interface Callback {
        void result(int status, byte[] data);
        void error(String message);
    }

    private static final class Request {
        final int sequence;
        final long deadline;
        final Callback callback;

        Request(int sequence, long deadline, Callback callback) {
            this.sequence = sequence;
            this.deadline = deadline;
            this.callback = callback;
        }
    }

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Context context;
    private final BluetoothAdapter adapter;
    private final Observer observer;
    private BluetoothLeScanner scanner;
    private BluetoothGatt link;
    private BluetoothGattCharacteristic channel;
    private Request pending;
    private boolean ready;
    private int sequence;
    private final Runnable scanExpiry = () -> stopScan("搜索结束");

    LockBle(Context context, Observer observer) {
        this.context = context.getApplicationContext();
        this.observer = observer;
        BluetoothManager manager = this.context.getSystemService(BluetoothManager.class);
        adapter = manager == null ? null : manager.getAdapter();
    }

    boolean enabled() { return adapter != null && adapter.isEnabled(); }
    boolean ready() { return ready; }
    boolean active() { return link != null; }
    boolean scanning() { return scanner != null; }
    boolean busy() { return pending != null; }

    private final ScanCallback discovery = new ScanCallback() {
        @Override public void onScanResult(int type, ScanResult result) {
            main.post(() -> {
                if (scanner == null) return;
                ScanRecord record = result.getScanRecord();
                String name = record == null ? null : record.getDeviceName();
                observer.device(result.getDevice(), name == null ? "Xinyu LOCK" : name, result.getRssi());
            });
        }

        @Override public void onScanFailed(int code) {
            main.post(() -> stopScan("搜索失败（" + code + "）"));
        }
    };

    void scan() {
        if (!enabled()) {
            observer.scanEnded("请先打开系统蓝牙");
            return;
        }
        stopScan(null);
        scanner = adapter.getBluetoothLeScanner();
        if (scanner == null) {
            observer.scanEnded("当前设备无法搜索蓝牙");
            return;
        }
        ScanFilter filter = new ScanFilter.Builder().setServiceUuid(new ParcelUuid(SERVICE)).build();
        ScanSettings settings = new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build();
        try {
            scanner.startScan(Collections.singletonList(filter), settings, discovery);
            main.postDelayed(scanExpiry, 12000);
        } catch (RuntimeException error) {
            stopScan("无法开始搜索，请检查蓝牙权限");
        }
    }

    void stopScan(String message) {
        main.removeCallbacks(scanExpiry);
        BluetoothLeScanner current = scanner;
        scanner = null;
        if (current != null) {
            try { current.stopScan(discovery); } catch (RuntimeException ignored) {}
        }
        if (message != null) observer.scanEnded(message);
    }

    void connect(BluetoothDevice device) {
        stopScan(null);
        disconnect(null);
        observer.connection(false, "连接中，请按提示完成配对");
        try {
            link = device.connectGatt(context, false, gattCallbacks, BluetoothDevice.TRANSPORT_LE);
        } catch (RuntimeException error) {
            observer.connection(false, "无法连接，检查权限或蓝牙设置");
            return;
        }
        if (link == null) {
            observer.connection(false, "蓝牙连接未启动");
            return;
        }
        BluetoothGatt attempt = link;
        main.postDelayed(() -> {
            if (link == attempt && !ready) disconnect("配对或连接超时");
        }, 65000);
    }

    void disconnect(String message) {
        BluetoothGatt old = link;
        link = null;
        ready = false;
        channel = null;
        sequence = 0;
        if (old != null) {
            try { old.disconnect(); } catch (RuntimeException ignored) {}
            old.close();
        }
        Request interrupted = pending;
        pending = null;
        if (message != null) observer.connection(false, message);
        if (interrupted != null) interrupted.callback.error("连接中断，请核对设备实际结果后重试");
    }

    void close() {
        stopScan(null);
        disconnect(null);
        main.removeCallbacksAndMessages(null);
    }

    private final BluetoothGattCallback gattCallbacks = new BluetoothGattCallback() {
        @Override public void onConnectionStateChange(BluetoothGatt gatt, int status, int state) {
            main.post(() -> {
                if (link != gatt) return;
                if (status == BluetoothGatt.GATT_SUCCESS && state == BluetoothProfile.STATE_CONNECTED) {
                    if (!gatt.discoverServices()) disconnect("设备服务发现未启动");
                } else if (state == BluetoothProfile.STATE_DISCONNECTED || status != BluetoothGatt.GATT_SUCCESS) {
                    disconnect("设备已断开，首次连接请先在门锁按 * 开启配对");
                }
            });
        }

        @Override public void onServicesDiscovered(BluetoothGatt gatt, int status) {
            main.post(() -> {
                if (link != gatt) return;
                BluetoothGattService service = gatt.getService(SERVICE);
                if (status != BluetoothGatt.GATT_SUCCESS || service == null ||
                        (channel = service.getCharacteristic(EXCHANGE)) == null) {
                    disconnect("设备缺少 LOCK 管理服务，请核对固件版本");
                    return;
                }
                waitForBond(gatt, SystemClock.elapsedRealtime() + 60000);
            });
        }

        @Override public void onCharacteristicWrite(BluetoothGatt gatt, BluetoothGattCharacteristic c, int status) {
            main.post(() -> {
                if (link != gatt || pending == null || !EXCHANGE.equals(c.getUuid())) return;
                if (status != BluetoothGatt.GATT_SUCCESS) {
                    disconnect("命令写入失败，请重新连接");
                } else {
                    poll(pending, 120);
                }
            });
        }

        @Override public void onCharacteristicRead(BluetoothGatt gatt, BluetoothGattCharacteristic c,
                                                   byte[] value, int status) {
            byte[] bytes = value == null ? Protocol.EMPTY : value.clone();
            main.post(() -> onRead(gatt, c, bytes, status));
        }

        @Override public void onCharacteristicRead(BluetoothGatt gatt, BluetoothGattCharacteristic c, int status) {
            if (Build.VERSION.SDK_INT < 33) {
                byte[] value = c.getValue();
                byte[] bytes = value == null ? Protocol.EMPTY : value.clone();
                main.post(() -> onRead(gatt, c, bytes, status));
            }
        }
    };

    private void waitForBond(BluetoothGatt gatt, long deadline) {
        if (link != gatt || ready) return;
        if (SystemClock.elapsedRealtime() > deadline) {
            disconnect("设备未完成安全配对");
            return;
        }
        if (gatt.getDevice().getBondState() == BluetoothDevice.BOND_BONDED &&
                gatt.readCharacteristic(channel)) return;
        main.postDelayed(() -> waitForBond(gatt, deadline), 350);
    }

    private void onRead(BluetoothGatt gatt, BluetoothGattCharacteristic c, byte[] value, int status) {
        if (link != gatt || !EXCHANGE.equals(c.getUuid())) return;
        if (!ready) {
            if (status == BluetoothGatt.GATT_SUCCESS && value.length >= 3 && value[0] == Protocol.VERSION) {
                ready = true;
                observer.connection(true, "已连接 · 安全配对");
            } else if (status == BluetoothGatt.GATT_INSUFFICIENT_AUTHENTICATION ||
                    status == BluetoothGatt.GATT_INSUFFICIENT_ENCRYPTION) {
                main.postDelayed(() -> waitForBond(gatt, SystemClock.elapsedRealtime() + 2000), 350);
            } else {
                disconnect("设备通信版本不兼容或配对失败");
            }
            return;
        }
        Request active = pending;
        if (active == null) return;
        if (status != BluetoothGatt.GATT_SUCCESS || value.length < 3 || value.length > 20 ||
                value[0] != Protocol.VERSION || Protocol.u8(value[1]) != active.sequence) {
            disconnect("设备响应异常，请重新连接后核对结果");
            return;
        }
        int result = Protocol.u8(value[2]);
        if (result == Protocol.PENDING) {
            poll(active, 260);
        } else {
            pending = null;
            active.callback.result(result, Arrays.copyOfRange(value, 3, value.length));
        }
    }

    void send(int command, byte[] data, int seconds, Callback callback) {
        if (!ready || link == null) { callback.error("请先连接门锁"); return; }
        if (pending != null) { callback.error("正在等待设备响应"); return; }
        sequence = sequence % 255 + 1;
        Request active = new Request(sequence, SystemClock.elapsedRealtime() + seconds * 1000L, callback);
        pending = active;
        byte[] packet = Protocol.request(sequence, command, data);
        try {
            boolean started;
            if (Build.VERSION.SDK_INT >= 33) {
                started = link.writeCharacteristic(channel, packet, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)
                        == BluetoothStatusCodes.SUCCESS;
            } else {
                channel.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
                channel.setValue(packet);
                started = link.writeCharacteristic(channel);
            }
            if (!started) {
                pending = null;
                callback.error("写入未发出，请重试");
                return;
            }
        } catch (RuntimeException error) {
            disconnect("蓝牙写入失败");
            return;
        }
        main.postDelayed(() -> {
            if (pending == active) disconnect("等待结果超时，请在门锁上核对操作结果");
        }, seconds * 1000L);
    }

    private void poll(Request request, long delay) {
        main.postDelayed(() -> {
            if (pending != request || link == null) return;
            if (SystemClock.elapsedRealtime() >= request.deadline) {
                disconnect("等待结果超时，请在门锁上核对操作结果");
            } else if (!link.readCharacteristic(channel)) {
                poll(request, 250);
            }
        }, delay);
    }
}

