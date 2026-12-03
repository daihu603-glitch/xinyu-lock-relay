import importlib.util
from pathlib import Path
import sys
import unittest
from unittest.mock import patch
import ssl

ROOT = Path(__file__).resolve().parents[3]
PC = ROOT / 'pc' if (ROOT / 'pc').is_dir() else ROOT
sys.path.insert(0, str(PC))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import remote_client as client
from relay import UnlockRelay, Handler, RelayServer
import http.client
import threading

ORIGIN = 'https://lock.example.com'
APP_TOKEN = 'a' * 64
DEVICE_TOKEN = 'd' * 64
PIN = '123456'


class RemoteConsoleTests(unittest.TestCase):
    def setUp(self):
        self.relay = UnlockRelay()
        self.server = RelayServer(('127.0.0.1', 0), Handler)
        self.server.relay = self.relay
        self.server.auth = {'app': ('Bearer ' + APP_TOKEN).encode(),
                            'device': ('Bearer ' + DEVICE_TOKEN).encode()}
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.submissions = 0
        self.lose_reply = False
        self.finish = True
        self.result = '0 0'

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()
        self.relay.database.close()

    def exchange(self, path, body=None, token=APP_TOKEN):
        connection = http.client.HTTPConnection(*self.server.server_address, timeout=2)
        try:
            connection.request('POST' if body is not None else 'GET', path, body,
                               {'Authorization': 'Bearer ' + token})
            reply = connection.getresponse()
            return reply.status, reply.read().decode('ascii')
        finally:
            connection.close()

    def transport(self, origin, token, path, payload=None):
        self.assertEqual(origin, ORIGIN)
        status, body = self.exchange(path, payload, token)
        if path == '/v1/app/unlock':
            self.submissions += 1
            if status == 202:
                claimed, command = self.exchange('/v1/device/claim', '', DEVICE_TOKEN)
                self.assertEqual(claimed, 200)
                request_id, ttl, pin = command.split()
                self.assertEqual(pin, PIN)
                if self.finish:
                    self.exchange('/v1/device/result', request_id + ' ' + self.result, DEVICE_TOKEN)
                else:
                    self.relay.requests[request_id]['created'] -= 20
            if self.lose_reply:
                raise OSError('submission reply lost')
        return status, body

    def online(self):
        self.exchange('/v1/device/heartbeat', '1.3.3 1 0 1704067200 0 1', DEVICE_TOKEN)

    def test_online_and_success_with_actual_relay_http(self):
        self.online()
        with patch.object(client, 'remote_call', self.transport):
            self.assertIn('在线', client.remote_status(ORIGIN, APP_TOKEN))
            self.assertIn('已执行', client.remote_unlock(ORIGIN, APP_TOKEN, PIN))
        self.assertEqual(self.submissions, 1)

    def test_health_check_needs_no_unlock_credentials(self):
        self.assertEqual(self.exchange('/healthz', token=''), (200, 'ok'))
        self.assertEqual(len(self.relay.requests), 0)
        self.assertEqual(self.exchange('/v1/app/status', token='')[0], 401)

    def test_lost_submission_reply_polls_same_request_without_replay(self):
        self.online()
        self.lose_reply = True
        with patch.object(client, 'remote_call', self.transport):
            self.assertIn('已执行', client.remote_unlock(ORIGIN, APP_TOKEN, PIN))
        self.assertEqual(self.submissions, 1)
        self.assertEqual(len(self.relay.requests), 1)

    def test_offline_and_invalid_app_token_are_rejected(self):
        with patch.object(client, 'remote_call', self.transport):
            self.assertIn('离线', client.remote_unlock(ORIGIN, APP_TOKEN, PIN))
            self.assertIn('令牌不匹配', client.remote_unlock(ORIGIN, 'b' * 64, PIN))
        self.assertEqual(len(self.relay.requests), 0)

    def test_device_token_cannot_submit_app_unlock(self):
        self.online()
        self.assertEqual(self.exchange('/v1/app/unlock', '0' * 32 + ' ' + PIN, DEVICE_TOKEN)[0], 401)

    def test_device_pin_denial_is_shown(self):
        self.online()
        self.result = '2 0'
        with patch.object(client, 'remote_call', self.transport):
            self.assertIn('PIN 错误', client.remote_unlock(ORIGIN, APP_TOKEN, PIN))

    def test_missing_device_result_never_claims_success(self):
        self.online()
        self.finish = False
        with patch.object(client, 'remote_call', self.transport):
            self.assertEqual(client.remote_unlock(ORIGIN, APP_TOKEN, PIN), client.UNKNOWN)
        self.assertEqual(self.submissions, 1)

    def test_busy_expired_and_lockout(self):
        with patch.object(client, 'remote_call', return_value=(409, 'busy')):
            self.assertIn('忙', client.remote_unlock(ORIGIN, APP_TOKEN, PIN))
        with patch.object(client, 'remote_call', side_effect=[(202, ''), (200, 'expired')]):
            self.assertIn('未领取', client.remote_unlock(ORIGIN, APP_TOKEN, PIN))
        self.assertIn('等待 30 秒', client.result_message('result 7 30'))

    def test_https_origin_and_credentials_validation(self):
        for origin in ('http://lock.example.com', 'https://user:pass@lock.example.com',
                       'https://lock.example.com/path', 'https://lock.example.com:bad'):
            with self.assertRaises(ValueError):
                client.validate_remote(origin, APP_TOKEN, PIN)
        with self.assertRaises(ValueError):
            client.validate_remote(ORIGIN, 'invalid', PIN)

    def test_public_https_uses_verified_context_and_closes_connection(self):
        with patch.object(client.http.client, 'HTTPSConnection') as connection:
            instance = connection.return_value
            instance.getresponse.return_value.status = 200
            instance.getresponse.return_value.read.return_value = b'{}'
            client.remote_call(ORIGIN, APP_TOKEN, '/v1/app/status')
            context = connection.call_args.kwargs['context']
            self.assertTrue(context.check_hostname)
            self.assertEqual(context.verify_mode, ssl.CERT_REQUIRED)
            instance.close.assert_called_once()


if __name__ == '__main__':
    unittest.main()

