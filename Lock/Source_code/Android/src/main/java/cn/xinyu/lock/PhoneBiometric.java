package cn.xinyu.lock;

import android.app.Activity;
import android.content.SharedPreferences;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.os.CancellationSignal;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;

import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.Arrays;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

final class PhoneBiometric {
    interface Result { void accept(byte[] pin); }
    interface Error { void accept(String message); }

    private static final int STRONG = BiometricManager.Authenticators.BIOMETRIC_STRONG;
    private static final String ALIAS = "xinyu.lock.phone-biometric.v1";
    private final Activity activity;
    private final SharedPreferences prefs;
    private CancellationSignal pending;

    PhoneBiometric(Activity activity) {
        this.activity = activity;
        prefs = activity.getSharedPreferences("phone_biometric", Activity.MODE_PRIVATE);
    }

    boolean enabled(String device) {
        return device != null && device.equals(prefs.getString("device", ""));
    }

    void cancel() {
        if (pending == null) return;
        CancellationSignal active = pending;
        pending = null;
        active.cancel();
    }

    void remove() throws Exception {
        cancel();
        if (!prefs.edit().clear().commit()) throw new IllegalStateException("Unable to clear biometric settings");
        keyStore().deleteEntry(ALIAS);
    }

    void enable(String device, byte[] pin, Runnable success, Error error) {
        if (!available(error)) { Arrays.fill(pin, (byte) 0); return; }
        try {
            KeyStore store = keyStore();
            SecretKey key = (SecretKey) store.getKey(ALIAS, null);
            if (key == null) {
                KeyGenerator generator = KeyGenerator.getInstance("AES", "AndroidKeyStore");
                generator.init(new KeyGenParameterSpec.Builder(ALIAS,
                        KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                        .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                        .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                        .setUserAuthenticationRequired(true)
                        .setUserAuthenticationParameters(0, KeyProperties.AUTH_BIOMETRIC_STRONG)
                        .setInvalidatedByBiometricEnrollment(true).build());
                key = generator.generateKey();
            }
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, key);
            prompt("启用手机生物识别开锁", cipher, authenticated -> {
                authenticated.updateAAD(device.getBytes(StandardCharsets.US_ASCII));
                byte[] encrypted = authenticated.doFinal(pin);
                if (!prefs.edit().putString("device", device)
                        .putString("iv", Base64.encodeToString(authenticated.getIV(), Base64.NO_WRAP))
                        .putString("pin", Base64.encodeToString(encrypted, Base64.NO_WRAP)).commit()) {
                    throw new IllegalStateException("Unable to save biometric settings");
                }
                success.run();
            }, () -> Arrays.fill(pin, (byte) 0), error);
        } catch (Exception e) {
            Arrays.fill(pin, (byte) 0);
            error.accept("无法启用，请先关闭此功能并重新设置");
        }
    }

    void unlock(String device, Result success, Error error) {
        if (!enabled(device)) { error.accept("请在凭据页启用手机生物识别开锁"); return; }
        if (!available(error)) return;
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.DECRYPT_MODE, (SecretKey) keyStore().getKey(ALIAS, null),
                    new GCMParameterSpec(128, Base64.decode(prefs.getString("iv", ""), Base64.NO_WRAP)));
            byte[] encrypted = Base64.decode(prefs.getString("pin", ""), Base64.NO_WRAP);
            prompt("验证手机指纹或系统人脸", cipher, authenticated -> {
                authenticated.updateAAD(device.getBytes(StandardCharsets.US_ASCII));
                byte[] pin = authenticated.doFinal(encrypted);
                try { success.accept(pin); }
                finally { Arrays.fill(pin, (byte) 0); }
            }, () -> {}, error);
        } catch (Exception e) {
            error.accept("生物识别绑定已失效，请关闭后重新启用");
        }
    }

    private boolean available(Error error) {
        int status = activity.getSystemService(BiometricManager.class).canAuthenticate(STRONG);
        if (status == BiometricManager.BIOMETRIC_SUCCESS) return true;
        if (status == BiometricManager.BIOMETRIC_ERROR_NONE_ENROLLED) {
            error.accept("手机还未录入可用指纹。请去手机系统设置录入，再回 App 绑定。");
        } else if (status == BiometricManager.BIOMETRIC_ERROR_HW_UNAVAILABLE) {
            error.accept("手机指纹传感器暂不可用，请稍后重试。");
        } else {
            error.accept("手机系统未向 App 提供可用的强生物识别。请先用门锁 PIN 开锁。");
        }
        return false;
    }

    private static KeyStore keyStore() throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        return store;
    }

    private interface Authenticated { void run(Cipher cipher) throws Exception; }

    private void prompt(String title, Cipher cipher, Authenticated success, Runnable cleanup, Error error) {
        cancel();
        CancellationSignal signal = new CancellationSignal();
        pending = signal;
        BiometricPrompt prompt = new BiometricPrompt.Builder(activity)
                .setTitle(title)
                .setAllowedAuthenticators(STRONG)
                .setNegativeButton("取消", activity.getMainExecutor(), (dialog, which) -> signal.cancel())
                .build();
        prompt.authenticate(new BiometricPrompt.CryptoObject(cipher), signal, activity.getMainExecutor(),
                new BiometricPrompt.AuthenticationCallback() {
                    @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result) {
                        try {
                            if (pending != signal) return;
                            pending = null;
                            success.run(result.getCryptoObject().getCipher());
                        } catch (Exception e) {
                            error.accept("无法读取或保存门锁凭据，请重新绑定");
                        } finally {
                            cleanup.run();
                        }
                    }

                    @Override public void onAuthenticationError(int code, CharSequence message) {
                        cleanup.run();
                        if (pending != signal) return;
                        pending = null;
                        if (code != BiometricPrompt.BIOMETRIC_ERROR_CANCELED &&
                            code != BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED) {
                            error.accept(message.toString());
                        } else error.accept(null);
                    }
                });
    }
}

