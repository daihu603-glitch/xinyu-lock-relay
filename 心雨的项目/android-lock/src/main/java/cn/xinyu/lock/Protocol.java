package cn.xinyu.lock;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;

final class Protocol {
    static final int VERSION = 1, MAX_DATA = 17;
    static final int STATE = 1, UNLOCK_PIN = 2, VERIFY_FINGER = 3, VERIFY_FACE = 4,
            VERIFY_CARD = 5, ADMIN_LOGIN = 6, ADMIN_LOGOUT = 7, SET_PIN = 8,
            ADD_CARD = 9, CARD_AT = 10, REMOVE_CARD = 11, ENROLL_FINGER = 12,
            DELETE_FINGER = 13, ENROLL_FACE = 14, DELETE_FACE = 15, LOG_AT = 16, LOG_V2 = 17,
            LAST_OPEN = 18, CHECK_PIN = 19;
    static final int STATE_CAN_CHECK_PIN = 0x20;
    static final int STATE_DOOR_AJAR = 0x40;
    static final int OK = 0, PENDING = 1, DENIED = 2, ADMIN_REQUIRED = 3, BUSY = 4,
            TIMEOUT = 5, INVALID = 6, LOCKOUT = 7, NOT_FOUND = 8, ERROR = 9,
            NOT_CONFIGURED = 10, CANCELLED = 11;
    static final byte[] EMPTY = {};

    static byte[] request(int seq, int cmd, byte[] data) {
        if (seq < 1 || seq > 255 || data.length > MAX_DATA) throw new IllegalArgumentException();
        byte[] result = new byte[3 + data.length];
        result[0] = VERSION;
        result[1] = (byte) seq;
        result[2] = (byte) cmd;
        System.arraycopy(data, 0, result, 3, data.length);
        return result;
    }

    static byte[] pin(String pin) { return pin.getBytes(StandardCharsets.US_ASCII); }
    static byte[] bleBinding(byte[] key) {
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            digest.update("Xinyu BLE binding v1".getBytes(StandardCharsets.US_ASCII));
            return Arrays.copyOf(digest.digest(key), 8);
        } catch (NoSuchAlgorithmException error) {
            throw new IllegalStateException(error);
        }
    }
    static byte[] id(int id) { return new byte[]{(byte) id, (byte) (id >>> 8)}; }
    static int u8(byte value) { return value & 255; }
    static int u16(byte[] bytes, int pos) { return u8(bytes[pos]) | u8(bytes[pos+1]) << 8; }
    static long u32(byte[] bytes, int pos) {
        return (long) u8(bytes[pos]) | (long) u8(bytes[pos+1]) << 8 |
                (long) u8(bytes[pos+2]) << 16 | (long) u8(bytes[pos+3]) << 24;
    }

    static String uid(byte[] data) {
        final char[] digits = "0123456789ABCDEF".toCharArray();
        char[] out = new char[data.length * 2];
        for (int i = 0; i < data.length; i++) {
            out[2*i] = digits[u8(data[i]) >>> 4];
            out[2*i+1] = digits[u8(data[i]) & 15];
        }
        return new String(out);
    }

    static byte[] card(String uid) {
        byte[] out = new byte[uid.length() / 2];
        for (int i = 0; i < out.length; i++) out[i] = (byte) Integer.parseInt(uid.substring(i*2, i*2+2), 16);
        return out;
    }

    static String message(int status, byte[] data) {
        switch (status) {
            case DENIED: return "验证失败，设备未授权";
            case ADMIN_REQUIRED: return "管理员会话已失效，请重新登录";
            case BUSY: return "门锁正在处理其他操作";
            case TIMEOUT: return "设备操作超时，请检查采集模块";
            case INVALID: return "参数无效，请检查后重试";
            case LOCKOUT: return data.length == 1 ? "尝试次数过多，请在 " + u8(data[0]) + " 秒后重试" : "操作暂时锁定";
            case NOT_FOUND: return "设备中没有这条记录";
            case NOT_CONFIGURED: return "设备尚未配置该 PIN";
            case CANCELLED: return "已在门锁上取消";
            default: return "设备报告操作失败，请检查门锁";
        }
    }

    private Protocol() {}
}

