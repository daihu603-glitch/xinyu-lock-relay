package cn.xinyu.lock;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.SystemClock;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;

import org.json.JSONArray;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.Proxy;
import java.net.URI;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.security.MessageDigest;
import java.security.cert.Certificate;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.Arrays;
import java.util.UUID;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLHandshakeException;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509TrustManager;
import javax.net.ssl.SSLSocketFactory;

final class NetworkUnlock {
    private static final String KEY_ALIAS = "xinyu.lock.network.v1";
    private static final String UNKNOWN = "未收到门锁回执，开锁结果未知。请先核实现场状态";
    private final Context context;
    private final SharedPreferences settings;
    // Activity and notification service share the ESP32's HTTPS connection budget.
    private static final java.util.concurrent.locks.ReentrantLock LAN_IO =
            new java.util.concurrent.locks.ReentrantLock(true);
    private static String cachedFingerprint;
    private static SSLSocketFactory cachedTls;

    static final class Config {
        final String lanAddress, fingerprint, lanToken, relay, relayToken;

        Config(String lanAddress, String fingerprint, String lanToken, String relay, String relayToken) {
            this.lanAddress = lanAddress.trim();
            this.fingerprint = fingerprint.replace(":", "").trim();
            this.lanToken = lanToken.trim();
            this.relay = relay.trim().replaceFirst("/$", "");
            this.relayToken = relayToken.trim();
        }

        boolean lanReady() { return !lanAddress.isEmpty(); }
        boolean remoteReady() { return !relay.isEmpty(); }

        String validationError() {
            if (lanReady() || !fingerprint.isEmpty() || !lanToken.isEmpty()) {
                if (!isLanAddress(lanAddress) || !fingerprint.matches("[0-9a-fA-F]{64}") ||
                        !lanToken.matches("[0-9a-f]{64}")) {
                    return "请填写门锁内网 IPv4、证书 SHA-256 指纹和 64 位局域网令牌";
                }
            }
            if (remoteReady() || !relayToken.isEmpty()) {
                try {
                    URI uri = new URI(relay);
                    if (!"https".equals(uri.getScheme()) || uri.getHost() == null ||
                            uri.getUserInfo() != null || !uri.getPath().isEmpty() ||
                            uri.getQuery() != null || uri.getFragment() != null || uri.getPort() > 65535 ||
                            !relayToken.matches("[0-9a-f]{64}")) {
                        return "请填写 HTTPS 服务地址和 64 位 App 令牌";
                    }
                } catch (Exception e) {
                    return "远程服务地址格式有误";
                }
            }
            return null;
        }
    }

    static final class Result {
        final String message;
        final boolean error;

        Result(String message, boolean error) {
            this.message = message;
            this.error = error;
        }
    }

    static final class HttpReply {
        final int status;
        final String body;

        HttpReply(int status, String body) {
            this.status = status;
            this.body = body;
        }
    }

    NetworkUnlock(Context context) {
        this.context = context.getApplicationContext();
        settings = this.context.getSharedPreferences("network_unlock", Context.MODE_PRIVATE);
    }

    Config load() {
        try {
            String value = settings.getString("config", "");
            if (!value.isEmpty()) {
                byte[] stored = Base64.decode(value, Base64.NO_WRAP);
                Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
                cipher.init(Cipher.DECRYPT_MODE, key(false), new GCMParameterSpec(128, stored, 0, 12));
                JSONArray values = new JSONArray(new String(cipher.doFinal(stored, 12, stored.length - 12),
                        StandardCharsets.UTF_8));
                Config config = new Config(values.getString(0), values.getString(1), values.getString(2),
                        values.getString(3), values.getString(4));
                if (config.validationError() == null) return config;
            }
        } catch (Exception ignored) {
            // A missing or invalidated keystore entry requires re-entering connection settings.
        }
        return new Config("", "", "", "", "");
    }

    void save(Config config) throws Exception {
        JSONArray values = new JSONArray(Arrays.asList(config.lanAddress, config.fingerprint,
                config.lanToken, config.relay, config.relayToken));
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.ENCRYPT_MODE, key(true));
        byte[] iv = cipher.getIV();
        if (iv.length != 12) throw new GeneralSecurityException("Unexpected IV size");
        byte[] encrypted = cipher.doFinal(values.toString().getBytes(StandardCharsets.UTF_8));
        byte[] stored = Arrays.copyOf(iv, iv.length + encrypted.length);
        System.arraycopy(encrypted, 0, stored, iv.length, encrypted.length);
        if (!settings.edit().putString("config", Base64.encodeToString(stored, Base64.NO_WRAP)).commit()) {
            throw new IOException("Settings write failed");
        }
    }

    private static SecretKey key(boolean create) throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        SecretKey current = (SecretKey) store.getKey(KEY_ALIAS, null);
        if (current != null || !create) return current;
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(KEY_ALIAS,
                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setKeySize(256).setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
        return generator.generateKey();
    }

    private static boolean isLanAddress(String address) {
        String[] parts = address.split("\\.", -1);
        if (parts.length != 4) return false;
        int[] numbers = new int[4];
        for (int i = 0; i < parts.length; i++) {
            if (!parts[i].matches("0|[1-9][0-9]{0,2}")) return false;
            numbers[i] = Integer.parseInt(parts[i]);
            if (numbers[i] > 255) return false;
        }
        return numbers[0] == 10 || (numbers[0] == 192 && numbers[1] == 168) ||
                (numbers[0] == 172 && numbers[1] >= 16 && numbers[1] <= 31);
    }

    HttpReply lanCall(Config config, String path, String body, int timeout, int maxBytes)
            throws IOException, GeneralSecurityException {
        LAN_IO.lock();
        try {
            return lanCallSerial(config, path, body, timeout, maxBytes);
        } finally {
            LAN_IO.unlock();
        }
    }

    private HttpReply lanCallSerial(Config config, String path, String body, int timeout, int maxBytes)
            throws IOException, GeneralSecurityException {
        ConnectivityManager manager = context.getSystemService(ConnectivityManager.class);
        InetAddress address = InetAddress.getByName(config.lanAddress);
        Network wifi = null;
        for (Network candidate : manager.getAllNetworks()) {
            NetworkCapabilities capabilities = manager.getNetworkCapabilities(candidate);
            LinkProperties links = manager.getLinkProperties(candidate);
            if (capabilities != null && capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) &&
                    links != null && links.getRoutes().stream().anyMatch(route -> !route.hasGateway() && route.matches(address))) {
                wifi = candidate;
                break;
            }
        }
        if (wifi == null) throw new IOException("请先连接门锁所在的 Wi-Fi");
        URL url = new URL("https://" + config.lanAddress + ":8443" + path);
        HttpsURLConnection connection = (HttpsURLConnection) wifi.openConnection(url, Proxy.NO_PROXY);
        String fingerprint = config.fingerprint.toLowerCase(java.util.Locale.ROOT);
        byte[] expected = Protocol.card(fingerprint);
        if (cachedTls == null || !fingerprint.equals(cachedFingerprint)) {
            X509TrustManager pinned = new X509TrustManager() {
            @Override public X509Certificate[] getAcceptedIssuers() { return new X509Certificate[0]; }
            @Override public void checkClientTrusted(X509Certificate[] chain, String authType)
                    throws CertificateException {
                throw new CertificateException("Client certificates are unsupported");
            }
            @Override public void checkServerTrusted(X509Certificate[] chain, String authType)
                    throws CertificateException {
                if (chain == null || chain.length == 0 || !matchesPin(chain[0], expected)) {
                    throw new CertificateException("Lock certificate mismatch");
                }
                chain[0].checkValidity();
            }
        };
            SSLContext tls = SSLContext.getInstance("TLS");
            tls.init(null, new TrustManager[]{pinned}, null);
            cachedTls = tls.getSocketFactory();
            cachedFingerprint = fingerprint;
        }
        connection.setSSLSocketFactory(cachedTls);
        connection.setHostnameVerifier((host, session) -> {
            try {
                return host.equals(config.lanAddress) && matchesPin(session.getPeerCertificates()[0], expected);
            } catch (Exception e) {
                return false;
            }
        });
        return exchange(connection, config.lanToken, body, timeout, maxBytes);
    }

    private static boolean matchesPin(Certificate certificate, byte[] expected) {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(certificate.getEncoded());
            return MessageDigest.isEqual(digest, expected);
        } catch (GeneralSecurityException e) {
            return false;
        }
    }

    Result remote(Config config, String pin) throws InterruptedException {
        return remoteCommand(config, pin, false);
    }

    Result upgrade(Config config, String pin) throws InterruptedException {
        return remoteCommand(config, pin, true);
    }

    private Result remoteCommand(Config config, String pin, boolean ota) throws InterruptedException {
        String id = UUID.randomUUID().toString().replace("-", "");
        try {
            HttpReply submitted = remoteCall(config, ota ? "/v1/app/ota" : "/v1/app/unlock", id + " " + pin);
            if (submitted.status == 401) return failure("远程访问令牌不匹配");
            if (submitted.status == 503) return failure("门锁离线，远程请求未下发");
            if (submitted.status == 409 || submitted.status == 429) return failure("远程通道忙，请稍后重试");
            if (submitted.status != 202 && submitted.status < 500) return failure("远程服务拒绝了请求");
        } catch (SSLHandshakeException e) {
            return failure("远程服务器证书验证失败");
        } catch (IOException ignored) {
            // A lost submission reply is checked with the same ID. Never resend the unlock.
        }

        long deadline = SystemClock.elapsedRealtime() + 19000;
        while (SystemClock.elapsedRealtime() < deadline) {
            try {
                HttpReply current = remoteCall(config, "/v1/app/requests/" + id, null);
                if (current.status == 200) {
                    if (current.body.startsWith("result ")) return ota && current.body.equals("result 0 0")
                            ? new Result("管理员验证通过，门锁开始校验升级包", false)
                            : deviceResult(current.body.substring(7));
                    if ("expired".equals(current.body)) return failure("远程请求已过期，门锁未领取");
                    if ("unknown".equals(current.body)) return failure(UNKNOWN);
                }
            } catch (IOException ignored) {
                // Polling reads the existing request only.
            }
            Thread.sleep(650);
        }
        return failure(UNKNOWN);
    }

    static String relayData(Config config, String path) throws IOException {
        HttpsURLConnection connection = (HttpsURLConnection) new URL(config.relay + path).openConnection();
        HttpReply reply = exchange(connection, config.relayToken, null, 5000, 16384);
        if (reply.status != 200) throw new IOException("HTTP " + reply.status);
        return reply.body;
    }

    private static HttpReply remoteCall(Config config, String path, String body) throws IOException {
        HttpsURLConnection connection = (HttpsURLConnection) new URL(config.relay + path).openConnection();
        return exchange(connection, config.relayToken, body, 3500);
    }

    private static HttpReply exchange(HttpsURLConnection connection, String token, String body, int timeout)
            throws IOException {
        return exchange(connection, token, body, timeout, 64);
    }

    private static HttpReply exchange(HttpsURLConnection connection, String token, String body,
                                      int timeout, int maxBytes) throws IOException {
        try {
            connection.setInstanceFollowRedirects(false);
            connection.setUseCaches(false);
            connection.setConnectTimeout(3500);
            connection.setReadTimeout(timeout);
            connection.setRequestProperty("Authorization", "Bearer " + token);
            connection.setRequestProperty("Connection", "close");
            if (body != null) {
                byte[] payload = body.getBytes(StandardCharsets.US_ASCII);
                connection.setRequestMethod("POST");
                connection.setRequestProperty("Content-Type", "text/plain");
                connection.setDoOutput(true);
                connection.setFixedLengthStreamingMode(payload.length);
                try (OutputStream output = connection.getOutputStream()) {
                    output.write(payload);
                }
            }
            int status = connection.getResponseCode();
            if (status != 200) return new HttpReply(status, "");
            try (InputStream input = connection.getInputStream();
                 ByteArrayOutputStream output = new ByteArrayOutputStream()) {
                byte[] buffer = new byte[512];
                for (int count; (count = input.read(buffer)) != -1;) {
                    if (output.size() + count > maxBytes) throw new IOException("Unexpected response size");
                    output.write(buffer, 0, count);
                }
                return new HttpReply(status, output.toString("US-ASCII").trim());
            }
        } finally {
            connection.disconnect();
        }
    }

    private static Result deviceResult(String body) {
        if (!body.matches("(0|[2-9]|1[01]) [0-9]{1,2}")) return failure(UNKNOWN);
        String[] fields = body.split(" ");
        int status = Integer.parseInt(fields[0]);
        int seconds = Integer.parseInt(fields[1]);
        if (status == Protocol.OK) return new Result("门锁已执行开锁和回锁指令", false);
        if (status == Protocol.TIMEOUT) return failure(UNKNOWN);
        if (status == Protocol.CANCELLED) return failure("请求已过期，门锁未执行");
        if (status == Protocol.ERROR) return failure("门锁报告操作异常，请核实现场状态");
        return failure(Protocol.message(status, new byte[]{(byte) seconds}));
    }

    private static Result failure(String message) { return new Result(message, true); }
}
