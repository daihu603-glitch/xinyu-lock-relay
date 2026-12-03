package cn.xinyu.lock;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import javax.net.ssl.SSLHandshakeException;

public final class LanTransactionTest {
    private static final String ID = "00112233445566778899aabbccddeeff0011223344556677";
    private static int passed;

    private static final class Clock implements LanTransaction.Clock {
        long time;
        public long now() { return time; }
        public void pause(long milliseconds) { time += milliseconds; }
    }

    private static final class Transport implements LanTransaction.Transport {
        final List<Object> replies = new ArrayList<>();
        final List<String> paths = new ArrayList<>();
        final List<String> bodies = new ArrayList<>();
        public LanTransaction.Reply call(String path, String body) throws IOException {
            paths.add(path); bodies.add(body);
            Object result = replies.isEmpty() ? new IOException("Connection reset") : replies.remove(0);
            if (result instanceof IOException) throw (IOException) result;
            return (LanTransaction.Reply) result;
        }
        void reply(int status, String body) { replies.add(new LanTransaction.Reply(status, body)); }
        int submissions() { return (int) paths.stream().filter("/v1/control"::equals).count(); }
    }

    private static void check(boolean value) {
        if (!value) throw new AssertionError("LAN regression assertion failed");
    }

    private static byte[] run(Transport transport) throws Exception {
        return LanTransaction.run(transport, new Clock(), ID, "010102", 1, 3);
    }

    private static void lostSubmissionIsNotReplayed() throws Exception {
        Transport t = new Transport();
        t.replies.add(new IOException("Connection reset"));
        t.reply(404, "");
        t.reply(200, "010100");
        check(run(t)[2] == Protocol.OK);
        check(t.submissions() == 1 && t.bodies.get(1).equals(ID));
        passed++;
    }

    private static void lostPollRetriesSameOperation() throws Exception {
        Transport t = new Transport();
        t.reply(202, "");
        t.replies.add(new IOException("Connection reset"));
        t.reply(202, "");
        t.reply(200, "010100");
        check(run(t)[2] == Protocol.OK && t.submissions() == 1);
        for (int i = 1; i < t.bodies.size(); ++i) check(t.bodies.get(i).equals(ID));
        passed++;
    }

    private static void denialIsReturnedWithoutAnotherPinAttempt() throws Exception {
        Transport t = new Transport(); t.reply(202, ""); t.reply(200, "010102");
        check(run(t)[2] == Protocol.DENIED && t.submissions() == 1);
        passed++;
    }

    private static void authenticationFailureStops() throws Exception {
        Transport t = new Transport(); t.reply(401, "");
        try { run(t); throw new AssertionError("401 accepted"); }
        catch (LanTransaction.AuthorizationException expected) { check(t.paths.size() == 1); }
        passed++;
    }

    private static void certificateFailureStops() throws Exception {
        Transport t = new Transport(); t.replies.add(new SSLHandshakeException("mismatch"));
        try { run(t); throw new AssertionError("certificate accepted"); }
        catch (SSLHandshakeException expected) { check(t.paths.size() == 1); }
        passed++;
    }

    private static void timeoutNeverClaimsUnlockOrReplays() throws Exception {
        Transport t = new Transport(); t.reply(202, "");
        try { run(t); throw new AssertionError("timeout accepted"); }
        catch (IOException expected) { check(expected.getMessage().contains("结果未知")); }
        check(t.submissions() == 1 && t.paths.size() > 2);
        passed++;
    }

    private static void wrongSequenceIsRejected() throws Exception {
        Transport t = new Transport(); t.reply(202, ""); t.reply(200, "010200");
        try { run(t); throw new AssertionError("wrong sequence accepted"); }
        catch (IOException expected) { check(expected.getMessage().contains("结果未知")); }
        check(t.submissions() == 1); passed++;
    }

    public static void main(String[] args) throws Exception {
        byte[] key = new byte[32];
        for (int i = 0; i < key.length; ++i) key[i] = (byte) i;
        check(Protocol.uid(Protocol.bleBinding(key)).equals("A3DC6E2EF8D31BD4"));
        key[0] = 1;
        check(!Protocol.uid(Protocol.bleBinding(key)).equals("A3DC6E2EF8D31BD4"));
        Transport hotspot = new Transport();
        hotspot.reply(403, "");
        try { run(hotspot); throw new AssertionError("setup AP accepted"); }
        catch (IOException expected) { check(expected.getMessage().contains("配网热点") && hotspot.paths.size() == 1); }
        passed++;
        Transport expiredToken = new Transport();
        expiredToken.reply(202, ""); expiredToken.reply(401, "");
        try { run(expiredToken); throw new AssertionError("missing receipt accepted"); }
        catch (IOException expected) { check(expected.getMessage().contains("结果未知") && expiredToken.submissions() == 1); }
        passed++;
        lostSubmissionIsNotReplayed(); lostPollRetriesSameOperation();
        denialIsReturnedWithoutAnotherPinAttempt(); authenticationFailureStops();
        certificateFailureStops(); timeoutNeverClaimsUnlockOrReplays(); wrongSequenceIsRejected();
        System.out.println("LAN transaction: " + passed + " tests passed; BLE binding vectors passed");
    }
}
