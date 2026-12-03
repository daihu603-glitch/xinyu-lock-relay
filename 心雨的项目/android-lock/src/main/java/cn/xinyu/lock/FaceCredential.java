package cn.xinyu.lock;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.AtomicFile;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.Key;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.spec.GCMParameterSpec;

final class FaceCredential {
    private static final String ALIAS = "xinyu.lock.face-unlock.v1";
    private static final int IV_SIZE = 12;
    final byte[] pin;
    final float[] embedding;

    private FaceCredential(byte[] pin, float[] embedding) {
        this.pin = pin;
        this.embedding = embedding;
    }

    void clear() {
        Arrays.fill(pin, (byte) 0);
        Arrays.fill(embedding, 0);
    }

    private static AtomicFile file(Context context, String device) {
        if (device == null || !device.matches("[0-9a-f]{64}")) throw new IllegalArgumentException("Invalid lock identity");
        return new AtomicFile(new File(context.getFilesDir(), "face-unlock-" + device + ".enc"));
    }

    static boolean exists(Context context, String device) {
        return device != null && file(context, device).getBaseFile().isFile();
    }

    static void delete(Context context, String device) {
        file(context, device).delete();
        new AtomicFile(new File(context.getFilesDir(), "phone_face_sample.enc")).delete();
    }

    static void save(Context context, String device, byte[] pin, float[] embedding) throws Exception {
        AtomicFile file = file(context, device);
        if (pin.length < 6 || pin.length > 15 || embedding.length != FaceModels.FEATURES) {
            throw new IllegalArgumentException("Invalid face credential");
        }
        ByteBuffer payload = ByteBuffer.allocate(1 + pin.length + 4 * embedding.length);
        payload.put((byte) pin.length).put(pin);
        for (float value : embedding) payload.putFloat(value);
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, key(true));
            cipher.updateAAD(device.getBytes(StandardCharsets.US_ASCII));
            FileOutputStream output = file.startWrite();
            try {
                output.write(cipher.getIV());
                output.write(cipher.doFinal(payload.array()));
                file.finishWrite(output);
            } catch (Exception e) {
                file.failWrite(output);
                throw e;
            }
            new AtomicFile(new File(context.getFilesDir(), "phone_face_sample.enc")).delete();
        } finally { Arrays.fill(payload.array(), (byte) 0); }
    }

    static FaceCredential load(Context context, String device) throws Exception {
        byte[] stored = file(context, device).readFully();
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.DECRYPT_MODE, key(false), new GCMParameterSpec(128, stored, 0, IV_SIZE));
        cipher.updateAAD(device.getBytes(StandardCharsets.US_ASCII));
        byte[] plain = cipher.doFinal(stored, IV_SIZE, stored.length - IV_SIZE);
        try {
            ByteBuffer payload = ByteBuffer.wrap(plain);
            int length = payload.get() & 255;
            if (length < 6 || length > 15 || payload.remaining() != length + 4 * FaceModels.FEATURES) {
                throw new IllegalStateException("Invalid face credential");
            }
            byte[] pin = new byte[length];
            payload.get(pin);
            float[] embedding = new float[FaceModels.FEATURES];
            for (int i = 0; i < embedding.length; i++) embedding[i] = payload.getFloat();
            return new FaceCredential(pin, embedding);
        } finally { Arrays.fill(plain, (byte) 0); }
    }

    private static Key key(boolean create) throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        Key key = store.getKey(ALIAS, null);
        if (key != null) return key;
        if (!create) throw new IllegalStateException("Face credential key missing");
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(ALIAS, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build());
        return generator.generateKey();
    }
}
