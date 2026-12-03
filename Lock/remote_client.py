"""Internet unlocking through the existing single-lock HTTPS relay."""
import http.client
import json
import re
import ssl
import time
import uuid
from urllib.parse import urlsplit

UNKNOWN = '未收到明确开锁结果，请联系现场确认后再操作。'


def validate_remote(origin, token, pin=None):
    origin = origin.strip().rstrip('/')
    try:
        parts = urlsplit(origin)
        valid = (parts.scheme == 'https' and parts.hostname and
                 parts.username is None and parts.password is None and
                 not parts.path and not parts.query and not parts.fragment)
        port = parts.port
    except ValueError:
        valid = False
    if not valid or any(char.isspace() for char in origin):
        raise ValueError('请输入 HTTPS 服务地址，例如 https://lock.example.com。')
    token = token.strip()
    if not re.fullmatch(r'[0-9a-f]{64}', token):
        raise ValueError('请输入远程服务的 App 令牌（64 位小写十六进制）。')
    if pin is not None and not re.fullmatch(r'[0-9]{6,15}', pin):
        raise ValueError('门锁开锁 PIN 应为 6–15 位数字。')
    return origin, token


def remote_call(origin, token, path, payload=None):
    parts = urlsplit(origin)
    connection = http.client.HTTPSConnection(
        parts.hostname, parts.port or 443, timeout=3.5,
        context=ssl.create_default_context())
    try:
        headers = {'Authorization': 'Bearer ' + token, 'Connection': 'close'}
        if payload is not None:
            headers['Content-Type'] = 'text/plain'
        connection.request('GET' if payload is None else 'POST', path,
                           body=None if payload is None else payload.encode('ascii'), headers=headers)
        reply = connection.getresponse()
        data = reply.read(16385)
        if len(data) > 16384:
            raise ValueError('远程服务响应过长。')
        return reply.status, data.decode('ascii')
    finally:
        connection.close()


def remote_status(origin, token):
    origin, token = validate_remote(origin, token)
    status, payload = remote_call(origin, token, '/v1/app/status')
    if status == 401:
        return 'App 令牌不匹配，请核对远程服务配置。'
    if status != 200:
        return f'远程服务返回 HTTP {status}。'
    state = json.loads(payload)
    if not isinstance(state, dict):
        raise ValueError('远程状态格式错误。')
    if not state.get('online'):
        return '门锁远程离线，请检查门锁网络、服务地址和设备令牌。'
    return '门锁远程在线 · 固件 ' + str(state.get('version', '未知'))


def result_message(payload):
    match = re.fullmatch(r'result (0|[2-9]|1[01]) ([0-9]{1,2})', payload.strip())
    if not match:
        return UNKNOWN
    status, seconds = map(int, match.groups())
    return {
        0: '门锁已执行开锁和回锁指令，请现场确认锁舌状态。',
        2: '开锁 PIN 错误。',
        4: '门锁忙，请让现场退出菜单或等待操作结束。',
        6: '门锁拒绝了 PIN 格式。',
        7: f'PIN 已锁定，请等待 {seconds} 秒。',
        9: '门锁执行失败，请检查现场设备。',
        10: '门锁尚未设置开锁 PIN。',
        11: '请求已过期，请确认现场状态。',
    }.get(status, UNKNOWN)


def remote_unlock(origin, token, pin):
    origin, token = validate_remote(origin, token, pin)
    request_id = uuid.uuid4().hex
    try:
        status, _ = remote_call(origin, token, '/v1/app/unlock', request_id + ' ' + pin)
        if status == 401:
            return 'App 令牌不匹配，请核对远程服务配置。'
        if status == 503:
            return '门锁离线，本次请求未下发。'
        if status in (409, 429):
            return '远程通道忙，请稍后重新确认开锁。'
        if status != 202 and status < 500:
            return f'远程服务拒绝请求（HTTP {status}）。'
    except ssl.SSLCertVerificationError:
        return '远程服务器证书验证失败，请核对 HTTPS 域名和证书。'
    except (OSError, http.client.HTTPException, ValueError):
        # Submission may have reached the server. Query this ID without resending.
        pass
    deadline = time.monotonic() + 19
    while time.monotonic() < deadline:
        try:
            status, payload = remote_call(origin, token, '/v1/app/requests/' + request_id)
            if status == 401:
                return 'App 令牌不匹配，请核对远程服务配置。'
            if status == 200:
                if payload.startswith('result '):
                    return result_message(payload)
                if payload == 'expired':
                    return '请求已过期，门锁未领取。'
                if payload == 'unknown':
                    return UNKNOWN
        except (OSError, http.client.HTTPException, ValueError):
            pass
        time.sleep(0.65)
    return UNKNOWN

