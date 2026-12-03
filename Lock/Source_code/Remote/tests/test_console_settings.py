import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[3]
PC = ROOT / 'pc' if (ROOT / 'pc').is_dir() else ROOT
sys.path.insert(0, str(PC))
import console_settings as settings


@unittest.skipUnless(os.name == 'nt', 'Windows DPAPI required')
class ConsoleSettingsTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.path = Path(self.directory.name) / 'settings.bin'

    def test_encrypted_credentials_survive_reload(self):
        values = {'token': 'abc123-secret-token', 'pin': '123456', 'remember_pin': True}
        settings.save_section('lan', values, self.path)
        self.assertEqual(settings.load_settings(self.path)['lan'], values)
        encrypted = self.path.read_bytes()
        self.assertNotIn(values['token'].encode(), encrypted)
        self.assertNotIn(values['pin'].encode(), encrypted)

    def test_unchecking_remember_removes_stored_pin(self):
        settings.save_section('lan', {'pin': '123456', 'remember_pin': True}, self.path)
        settings.save_section('lan', {'pin': '123456', 'remember_pin': False}, self.path)
        self.assertNotIn('pin', settings.load_settings(self.path)['lan'])

    def test_tabs_preserve_each_others_settings(self):
        settings.save_section('lan', {'address': '192.168.100.102'}, self.path)
        settings.save_section('remote', {'origin': 'https://example.com'}, self.path)
        loaded = settings.load_settings(self.path)
        self.assertEqual(loaded['lan']['address'], '192.168.100.102')
        self.assertEqual(loaded['remote']['origin'], 'https://example.com')

    def test_failed_replace_preserves_previous_encrypted_file(self):
        settings.save_section('lan', {'token': 'previous'}, self.path)
        before = self.path.read_bytes()
        with patch.object(settings.os, 'replace', side_effect=OSError('write failed')):
            with self.assertRaises(OSError):
                settings.save_section('lan', {'token': 'replacement'}, self.path)
        self.assertEqual(self.path.read_bytes(), before)
        self.assertEqual(list(self.path.parent.glob('*.tmp')), [])

    def test_invalid_ciphertext_is_not_loaded(self):
        self.path.write_bytes(b'not a DPAPI encrypted settings file')
        self.assertEqual(settings.load_settings(self.path), {})


if __name__ == '__main__':
    unittest.main()
