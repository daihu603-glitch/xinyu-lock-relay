"""Per-Windows-user encrypted desktop connection settings."""
import ctypes
from ctypes import wintypes
import json
import os
from pathlib import Path
import tempfile


class _Blob(ctypes.Structure):
    _fields_ = [('size', wintypes.DWORD), ('data', ctypes.POINTER(ctypes.c_ubyte))]


def _protect(value, decrypt=False):
    crypt = ctypes.WinDLL('crypt32', use_last_error=True)
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    buffer = (ctypes.c_ubyte * len(value)).from_buffer_copy(value)
    source = _Blob(len(value), buffer)
    output = _Blob()
    name = 'CryptUnprotectData' if decrypt else 'CryptProtectData'
    call = getattr(crypt, name)
    call.argtypes = [ctypes.POINTER(_Blob), ctypes.c_void_p, ctypes.c_void_p,
                     ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(_Blob)]
    call.restype = wintypes.BOOL
    kernel.LocalFree.argtypes = [ctypes.c_void_p]
    kernel.LocalFree.restype = ctypes.c_void_p
    # No machine-wide flag: only this Windows user can decrypt these settings.
    if not call(ctypes.byref(source), None, None, None, None, 1, ctypes.byref(output)):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        return ctypes.string_at(output.data, output.size)
    finally:
        kernel.LocalFree(output.data)


def settings_path():
    return Path(os.environ['LOCALAPPDATA']) / 'XinyuLock' / 'console-settings.bin'


def load_settings(path=None):
    path = Path(path) if path is not None else settings_path()
    try:
        data = json.loads(_protect(path.read_bytes(), decrypt=True).decode('utf-8'))
        if not isinstance(data, dict):
            return {}
        return {key: value for key, value in data.items()
                if key in ('lan', 'remote') and isinstance(value, dict)}
    except (OSError, ValueError, UnicodeError):
        return {}


def save_section(section, values, path=None):
    if section not in ('lan', 'remote'):
        raise ValueError('Unknown settings section')
    path = Path(path) if path is not None else settings_path()
    settings = load_settings(path)
    saved = dict(values)
    if not saved.get('remember_pin'):
        saved.pop('pin', None)
    settings[section] = saved
    encrypted = _protect(json.dumps(settings, ensure_ascii=False).encode('utf-8'))
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary = tempfile.mkstemp(prefix='console-', suffix='.tmp', dir=path.parent)
    try:
        with os.fdopen(descriptor, 'wb') as stream:
            stream.write(encrypted)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        Path(temporary).unlink(missing_ok=True)
