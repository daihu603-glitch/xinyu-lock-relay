package cn.xinyu.lock;

import java.io.IOException;
import java.security.GeneralSecurityException;
import javax.net.ssl.SSLHandshakeException;

/** One submission, followed only by queries for that same operation. */
final class LanTransaction {
    static final String UNKNOWN = "未收到门锁的最终回执，结果未知。请先核实现场状态，再重新操作";

    interface Transport {
        Reply call(String path, String body) throws IOException, GeneralSecurityException;
    }

    interface Clock {
        long now();
        void pause(long milliseconds) throws InterruptedException;
    }

    static final class Reply {
        final int status;
        final String body;
        Reply(int status, String body) { this.status = status; this.body = body; }
    }

    static final class AuthorizationException extends IOException {
        AuthorizationException() { super("局域网访问令牌不匹配，请核对联网设置"); }
    }

    static byte[] run(Transport transport, Clock clock, String id, String packet, int seq, int seconds)
            throws IOException, GeneralSecurityException, InterruptedException {
        long deadline = clock.now() + seconds * 1000L;
        boolean accepted = false;
        try {
            Reply submitted = transport.call("/v1/control", id + packet);
            if (submitted.status == 401) throw new AuthorizationException();
            if (submitted.status == 403) throw new RejectedException("配网热点只能用于配网，请切换到门锁所在的 Wi-Fi，再连接门锁");
            if (submitted.status == 409) return new byte[]{Protocol.VERSION, (byte) seq, Protocol.BUSY};
            accepted = submitted.status == 202;
            if (submitted.status != 202 && submitted.status < 500) {
                throw new RejectedException("门锁拒绝请求（HTTP " + submitted.status + "），请核对网络和固件");
            }
        } catch (SSLHandshakeException | AuthorizationException | RejectedException e) {
            throw e;
        } catch (IOException uncertain) {
            // The request may have arrived. Never send a second unlock or PIN attempt.
        }
        while (clock.now() < deadline) {
            clock.pause(400);
            try {
                Reply reply = transport.call("/v1/result", id);
                if (reply.status == 401) throw new RejectedException("查询回执时局域网令牌被拒绝。" + UNKNOWN);
                // If the submission response was lost, its handler can still be running.
                if (reply.status == 404 && !accepted) continue;
                if (reply.status == 202 || reply.status >= 500) continue;
                if (reply.status == 200 && reply.body.matches("(?:[0-9a-f]{2}){3,20}")) {
                    byte[] data = Protocol.card(reply.body);
                    if (data[0] == Protocol.VERSION && Protocol.u8(data[1]) == seq) return data;
                }
                throw new RejectedException(UNKNOWN);
            } catch (SSLHandshakeException | AuthorizationException | RejectedException e) {
                throw e;
            } catch (IOException transientFailure) {
                // A reset while reading a result is safe to retry with the same operation ID.
            }
        }
        throw new IOException(UNKNOWN);
    }

    private static final class RejectedException extends IOException {
        RejectedException(String message) { super(message); }
    }

    private LanTransaction() {}
}
