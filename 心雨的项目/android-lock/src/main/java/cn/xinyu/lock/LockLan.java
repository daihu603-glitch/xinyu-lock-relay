package cn.xinyu.lock;

import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import java.io.IOException;
import java.security.GeneralSecurityException;
import java.security.SecureRandom;
import java.util.Arrays;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import javax.net.ssl.SSLHandshakeException;

final class LockLan {
    interface Observer { void connection(String message, byte[] state); }
    interface Callback {
        void result(int status, byte[] data);
        void error(String message);
    }

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final SecureRandom random = new SecureRandom();
    private final NetworkUnlock network;
    private final Observer observer;
    private NetworkUnlock.Config config;
    private String client;
    private int sequence, generation;
    private boolean ready, busy;
    private boolean recovering;
    private int refreshFailures;

    LockLan(NetworkUnlock network, Observer observer) {
        this.network = network;
        this.observer = observer;
    }

    boolean ready() { return ready; }
    boolean active() { return config != null; }
    boolean busy() { return busy; }
    boolean recovering() { return recovering; }

    void connect(NetworkUnlock.Config target) {
        if (active()) return;
        config = target;
        client = randomHex(16);
        observer.connection("正在验证门锁证书…", null);
        send(Protocol.STATE, Protocol.EMPTY, 10, new Callback() {
            @Override public void result(int status, byte[] data) {
                if (status != Protocol.OK || data.length != 8) {
                    disconnect(status == Protocol.OK ? "设备状态响应长度错误" : Protocol.message(status, data));
                    return;
                }
                ready = true;
                observer.connection("Wi-Fi 已连接 · " + target.lanAddress, data);
            }

            @Override public void error(String message) { connectionFailed(message); }
        });
    }

    void disconnect(String reason) {
        generation++;
        config = null;
        client = null;
        ready = false;
        busy = false;
        recovering = false;
        refreshFailures = 0;
        observer.connection(reason, null);
    }

    void connectionFailed(String message) {
        if (!active()) return;
        if (message.contains("证书") || message.contains("令牌") || message.contains("安全连接")) {
            disconnect(message);
            return;
        }
        if (++refreshFailures < 3 && ready) return;
        recovering = true;
        ready = false;
        observer.connection("局域网通信暂时中断，正在自动重连…", null);
    }

    void recover() {
        if (!active() || !recovering || busy) return;
        send(Protocol.STATE, Protocol.EMPTY, 10, new Callback() {
            @Override public void result(int status, byte[] data) {
                if (status != Protocol.OK) return;
                if (data.length != 8) {
                    disconnect("设备状态响应长度错误");
                    return;
                }
                recovering = false;
                refreshFailures = 0;
                ready = true;
                observer.connection("Wi-Fi 已恢复连接 · " + config.lanAddress, data);
            }
            @Override public void error(String message) { connectionFailed(message); }
        });
    }

    void connectionHealthy() { refreshFailures = 0; }

    void close() {
        generation++;
        worker.shutdownNow();
        ui.removeCallbacksAndMessages(null);
    }

    void send(int command, byte[] data, int seconds, Callback callback) {
        if (!active() || busy) {
            callback.error(active() ? "请等待当前设备操作结束" : "请先通过 Wi-Fi 连接门锁");
            return;
        }
        busy = true;
        int current = generation;
        int seq = sequence = sequence % 255 + 1;
        NetworkUnlock.Config target = config;
        String id = client + randomHex(8);
        String packet = Protocol.uid(Protocol.request(seq, command, data)).toLowerCase(Locale.ROOT);
        worker.execute(() -> {
            try {
                byte[] reply = transact(target, id, packet, seq, seconds);
                ui.post(() -> {
                    if (current != generation) return;
                    busy = false;
                    callback.result(Protocol.u8(reply[2]), Arrays.copyOfRange(reply, 3, reply.length));
                });
            } catch (Exception e) {
                ui.post(() -> {
                    if (current != generation) return;
                    busy = false;
                    callback.error(e instanceof SSLHandshakeException ?
                            "门锁证书验证失败，请核对配网信息和手机日期" :
                            e instanceof GeneralSecurityException ? "无法建立门锁安全连接" :
                            e.getMessage() != null ? e.getMessage() : "门锁连接已中断");
                });
            }
        });
    }

    private byte[] transact(NetworkUnlock.Config target, String id, String packet, int seq, int seconds)
            throws IOException, GeneralSecurityException, InterruptedException {
        return LanTransaction.run((path, body) -> {
            NetworkUnlock.HttpReply reply = network.lanCall(target, path, body, 5000, 40);
            return new LanTransaction.Reply(reply.status, reply.body);
        }, new LanTransaction.Clock() {
            @Override public long now() { return SystemClock.elapsedRealtime(); }
            @Override public void pause(long milliseconds) throws InterruptedException { Thread.sleep(milliseconds); }
        }, id, packet, seq, seconds);
    }

    private String randomHex(int count) {
        byte[] bytes = new byte[count];
        random.nextBytes(bytes);
        return Protocol.uid(bytes).toLowerCase(Locale.ROOT);
    }
}

