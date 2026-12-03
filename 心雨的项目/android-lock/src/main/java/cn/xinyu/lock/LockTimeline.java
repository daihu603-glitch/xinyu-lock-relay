package cn.xinyu.lock;

import java.time.Instant;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.util.Locale;

import org.json.JSONObject;

final class LockTimeline {
    private static final DateTimeFormatter CHINA = DateTimeFormatter
            .ofPattern("yyyy-MM-dd HH:mm:ss", Locale.CHINA)
            .withZone(ZoneId.of("Asia/Shanghai"));

    static String chinaTime(long epoch) {
        return CHINA.format(Instant.ofEpochSecond(epoch)) + "（北京时间）";
    }

    static String eventTime(long epoch, long boot, long elapsed) {
        return epoch > 0 ? chinaTime(epoch) : "未校时 · 第 " + boot + " 次启动后 " + elapsed + " 秒";
    }

    static String eventTime(JSONObject event) {
        return eventTime(event.optLong("epoch"), event.optLong("boot"), event.optLong("elapsed"));
    }

    static String door(int state) {
        return state == 1 ? "门已关" : state == 2 || state == 3 ? "门已打开" : "门磁状态未知";
    }

    static String eventTitle(int method, int result) {
        String[] methods = {"实体键盘密码", "指纹", "人脸", "授权卡", "外网远程",
                "管理员验证", "震动告警", "局域网 Wi-Fi", "门磁", "蓝牙密码"};
        String[] results = {"拒绝", "成功", "超时", "锁定", "舵机异常"};
        if (method == 8) return result == 3 ? "门长时间未关" : result == 2 ? "门已打开" : "门已关闭";
        if (method == 6) return result == 3 ? "重度震动告警" : "中度震动告警";
        if (result == 1 && (method >= 0 && method <= 4 || method == 7)) {
            return methods[method] + "开锁成功";
        }
        return (method >= 0 && method < methods.length ? methods[method] : "访问事件") + " · " +
                (result >= 0 && result < results.length ? results[result] : "未知结果");
    }

    static boolean newerVersion(String next, String current) {
        if (!next.matches("[0-9]{1,5}(\\.[0-9]{1,5}){2}") ||
                !current.matches("[0-9]{1,5}(\\.[0-9]{1,5}){2}")) return false;
        String[] proposed = next.split("\\."), installed = current.split("\\.");
        for (int i = 0; i < proposed.length; i++) {
            int difference = Integer.parseInt(proposed[i]) - Integer.parseInt(installed[i]);
            if (difference != 0) return difference > 0;
        }
        return false;
    }

    private LockTimeline() {}
}
