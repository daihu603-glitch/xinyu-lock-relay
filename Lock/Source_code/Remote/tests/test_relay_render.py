import os
from unittest import TestCase
from unittest.mock import patch
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import relay


class RenderStartupTests(TestCase):
    def test_render_port_and_explicit_all_interfaces(self):
        self.check_start(['relay.py', '--host', '0.0.0.0'], '10000', ('0.0.0.0', 10000))

    def test_local_default_remains_loopback(self):
        self.check_start(['relay.py'], '', ('127.0.0.1', 8787))

    def test_explicit_port_overrides_environment(self):
        self.check_start(['relay.py', '--port', '9999'], '10000', ('127.0.0.1', 9999))

    def check_start(self, arguments, port, expected):
        environment = {'XINYU_DEVICE_TOKEN': 'a' * 64, 'XINYU_APP_TOKEN': 'b' * 64}
        if port:
            environment['PORT'] = port
        with patch.dict(os.environ, environment, clear=True), patch.object(sys, 'argv', arguments), \
                patch.object(relay, 'RelayServer') as server, patch.object(relay, 'UnlockRelay'):
            relay.main()
            self.assertEqual(server.call_args.args[0], expected)
            server.return_value.__enter__.return_value.serve_forever.assert_called_once()

