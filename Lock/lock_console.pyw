import hashlib
import hmac
import http.client
import ipaddress
import queue
import re
import ssl
import threading
import tkinter as tk
from pathlib import Path
from tkinter import messagebox, ttk
from remote_client import remote_status, remote_unlock, validate_remote
from console_settings import load_settings, save_section


def last_lan_address():
    try:
        value = (Path(__file__).resolve().parent / 'lan-address.txt').read_text(encoding='ascii').strip()
        return str(ipaddress.IPv4Address(value))
    except (OSError, ValueError):
        return ''


def local_credentials():
    build = Path(__file__).resolve().parent / 'Source_code/ESP32-S3/build-idf555'
    try:
        header = (build / 'config/sdkconfig.h').read_text(encoding='utf-8')
        cache = (build / 'CMakeCache.txt').read_text(encoding='utf-8')
        token = re.search(r'^#define CONFIG_LOCK_LAN_TOKEN "([0-9a-f]{64})"$', header, re.M)
        cert_dir = re.search(r'^LOCK_LAN_CERT_DIR:PATH=(.+)$', cache, re.M)
        if not token or not cert_dir:
            return '', ''
        cert = (Path(cert_dir[1]) / 'lan-cert.pem').read_text(encoding='ascii')
        image = (build / 'LOCK.bin').read_bytes()
        if token[1].encode('ascii') not in image:
            return '', ''
        pem = cert.strip().encode('ascii')
        if pem not in image and pem.replace(b'\n', b'\r\n') not in image:
            return '', ''
        digest = hashlib.sha256(ssl.PEM_cert_to_DER_cert(cert)).hexdigest()
        return digest, token[1]
    except (OSError, ValueError):
        return '', ''


def validate(address, fingerprint, token, pin):
    try:
        ip = ipaddress.IPv4Address(address.strip())
    except ValueError:
        raise ValueError('请输入门锁的 IPv4 地址。') from None
    if not any(ip in ipaddress.IPv4Network(subnet) for subnet in
               ('192.168.0.0/16', '172.16.0.0/12', '10.0.0.0/8')):
        raise ValueError('请输入门锁的局域网 IPv4 地址。')
    fingerprint = re.sub(r'[\s:]', '', fingerprint).lower()
    if not re.fullmatch(r'[0-9a-f]{64}', fingerprint):
        raise ValueError('请输入完整的门锁证书 SHA-256 指纹。')
    token = token.strip()
    if not re.fullmatch(r'[0-9a-f]{64}', token):
        raise ValueError('请输入完整的局域网令牌。')
    if not re.fullmatch(r'[0-9]{6,15}', pin):
        raise ValueError('门锁开锁 PIN 应为 6–15 位数字。')
    return str(ip), fingerprint, token, pin


def open_lock(address, fingerprint, token, pin):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    # The lock uses a self-signed certificate. Check its exact DER hash before sending credentials.
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE
    connection = http.client.HTTPSConnection(address, 8443, timeout=12, context=context)
    try:
        try:
            connection.connect()
            cert = connection.sock.getpeercert(binary_form=True)
        except OSError:
            return '连不上门锁。请确认电脑和门锁在同一局域网，且 IP 地址仍有效。'
        if not cert or not hmac.compare_digest(hashlib.sha256(cert).hexdigest(), fingerprint):
            return '证书指纹不匹配。请核对 IP 和证书指纹。'
        try:
            (Path(__file__).resolve().parent / 'lan-address.txt').write_text(address + '\n', encoding='ascii')
        except OSError:
            pass  # Saving the address must not prevent a user-requested unlock.
        try:
            connection.request('POST', '/v1/unlock', pin.encode('ascii'), {
                'Authorization': 'Bearer ' + token,
                'Content-Type': 'text/plain',
                'Connection': 'close',
            })
            reply = connection.getresponse()
            if reply.status == 401:
                return '局域网令牌不匹配，请核对门锁的配网信息。'
            if reply.status == 403:
                return '请把电脑切到门锁已配置的 Wi-Fi，再尝试开锁。'
            if reply.status != 200:
                return f'门锁拒绝了请求（HTTP {reply.status}）。'
            match = re.fullmatch(rb'(\d{1,2}) (\d{1,3})', reply.read(24).strip())
            if match:
                status, seconds = map(int, match.groups())
                return {
                    0: '门锁已执行开锁和回锁指令。',
                    2: '门锁 PIN 不正确。',
                    4: '门锁正忙。请用实体键盘退回 SMART LOCK 主菜单后再试。',
                    6: '门锁拒绝了 PIN 格式。',
                    7: f'门锁 PIN 已锁定，请等 {seconds} 秒再试。',
                    9: '门锁执行失败，请检查现场设备状态。',
                    10: '门锁尚未设置开锁 PIN。',
                    11: '开锁请求已过期，请确认现场状态。',
                }.get(status, '未收到明确的开锁结果，请先确认门锁现场状态。')
        except (OSError, http.client.HTTPException):
            pass
        return '未收到明确的开锁结果，请先确认门锁现场状态。'
    finally:
        connection.close()


def build_remote_tab(notebook):
    remote = ttk.Frame(notebook, padding=20)
    notebook.add(remote, text='房东远程开锁')
    ttk.Label(remote, text='房东远程开锁', font=('Microsoft YaHei UI', 16, 'bold')).grid(
        row=0, columnspan=2, sticky='w')
    ttk.Label(remote, text='门锁保持联网，电脑可使用其他网络。', padding=(0, 4, 0, 12)).grid(
        row=1, columnspan=2, sticky='w')
    fields = []
    saved = load_settings().get('remote', {})
    saved_values = [saved.get(key, '') for key in ('origin', 'token', 'pin')]
    for row, (label, masked) in enumerate((
            ('HTTPS 服务地址', False), ('远程 App 令牌', True), ('门锁开锁 PIN', True)), 2):
        ttk.Label(remote, text=label).grid(row=row, column=0, sticky='w', padx=(0, 12), pady=5)
        field = ttk.Entry(remote, width=43, show='*' if masked else '')
        field.insert(0, saved_values[row - 2])
        field.grid(row=row, column=1, sticky='ew', pady=5)
        fields.append(field)
    status = tk.StringVar(value='先填写服务地址和 App 令牌，点击查询在线状态。')
    replies = queue.Queue()
    buttons = []
    remember = tk.BooleanVar(value=bool(saved.get('remember_pin')))

    def save():
        try:
            save_section('remote', dict(zip(('origin', 'token', 'pin'),
                         (field.get().strip() for field in fields)), remember_pin=remember.get()))
            status.set('设置已加密保存，下次打开自动填写。')
            return True
        except OSError:
            status.set('设置保存失败，请检查当前 Windows 账户的文件权限。')
            return False

    def poll():
        try:
            message = replies.get_nowait()
        except queue.Empty:
            remote.after(100, poll)
            return
        status.set(message)
        for button in buttons:
            button.configure(state='normal')
        for field in fields:
            field.configure(state='normal')

    def run(task, pending):
        status.set(pending)
        for button in buttons:
            button.configure(state='disabled')
        for field in fields:
            field.configure(state='disabled')

        def worker():
            try:
                replies.put(task())
            except ssl.SSLCertVerificationError:
                replies.put('HTTPS 证书验证失败，请检查服务器域名和证书。')
            except (OSError, http.client.HTTPException, ValueError):
                replies.put('远程通信失败，请检查服务器配置并确认现场状态。')
            except Exception:
                replies.put('操作异常，请确认现场状态。')

        threading.Thread(target=worker, daemon=True).start()
        remote.after(100, poll)

    def check():
        try:
            origin, token = validate_remote(fields[0].get(), fields[1].get())
        except ValueError as error:
            status.set(str(error))
            return
        if not save(): return
        run(lambda: remote_status(origin, token), '正在查询门锁远程状态…')

    def unlock():
        try:
            pin = fields[2].get()
            origin, token = validate_remote(fields[0].get(), fields[1].get(), pin)
        except ValueError as error:
            status.set(str(error))
            return
        if not messagebox.askyesno('确认远程开锁',
                '请确认租客身份和门锁现场情况。\n是否向当前服务关联的门锁发送一次开锁请求？', parent=remote):
            return
        if not save(): return
        if not remember.get(): fields[2].delete(0, tk.END)
        run(lambda: remote_unlock(origin, token, pin), '已发起一次开锁，正在等待门锁回执…')

    check_button = ttk.Button(remote, text='查询在线状态', command=check)
    check_button.grid(row=5, column=0, sticky='w', pady=(12, 6))
    unlock_button = ttk.Button(remote, text='确认远程开锁', command=unlock)
    unlock_button.grid(row=5, column=1, sticky='e', pady=(12, 6))
    buttons.extend((check_button, unlock_button))
    ttk.Label(remote, textvariable=status, wraplength=440, justify='left').grid(
        row=6, columnspan=2, sticky='w', pady=(6, 0))
    ttk.Checkbutton(remote, text='记住开锁 PIN（当前 Windows 账户加密）',
                    variable=remember, command=save).grid(row=7, columnspan=2, sticky='w', pady=(8, 0))
    save_button = ttk.Button(remote, text='保存设置', command=save)
    save_button.grid(row=8, column=1, sticky='e', pady=(8, 0))
    buttons.append(save_button)
    return save


def main():
    root = tk.Tk()
    root.title('心雨智能门锁上位机')
    root.resizable(False, False)
    notebook = ttk.Notebook(root)
    notebook.grid(sticky='nsew')
    frame = ttk.Frame(notebook, padding=20)
    notebook.add(frame, text='局域网开锁')
    save_remote = build_remote_tab(notebook)
    ttk.Label(frame, text='电脑开锁', font=('Microsoft YaHei UI', 16, 'bold')).grid(row=0, columnspan=2, sticky='w')
    ttk.Label(frame, text='让电脑与门锁接入同一局域网。', padding=(0, 3, 0, 10)).grid(
        row=1, columnspan=2, sticky='w')
    fingerprint, token = local_credentials()
    saved = load_settings().get('lan', {})
    fields = []
    for row, (label, value, masked) in enumerate((
        ('门锁 IPv4', saved.get('address', last_lan_address()), False),
        ('证书 SHA-256 指纹', saved.get('fingerprint', fingerprint), False),
        ('局域网令牌', saved.get('token', token), True),
        ('门锁开锁 PIN', saved.get('pin', ''), True),
    ), start=2):
        ttk.Label(frame, text=label).grid(row=row, column=0, sticky='w', padx=(0, 12), pady=5)
        entry = ttk.Entry(frame, width=43, show='*' if masked else '')
        entry.insert(0, value)
        entry.grid(row=row, column=1, sticky='ew', pady=5)
        fields.append(entry)
    status = tk.StringVar(value='输入门锁开锁 PIN 后点击开锁。')
    replies = queue.Queue()
    remember = tk.BooleanVar(value=bool(saved.get('remember_pin')))

    def save():
        try:
            save_section('lan', dict(zip(('address', 'fingerprint', 'token', 'pin'),
                         (field.get().strip() for field in fields)), remember_pin=remember.get()))
            status.set('设置已加密保存，下次打开自动填写。')
            return True
        except OSError:
            status.set('设置保存失败，请检查当前 Windows 账户的文件权限。')
            return False

    def poll_reply():
        try:
            status.set(replies.get_nowait())
        except queue.Empty:
            root.after(100, poll_reply)
            return
        send.configure(state='normal')
        fields[-1].focus_set()

    def submit():
        if send.instate(('disabled',)):
            return
        try:
            request = validate(*(field.get() for field in fields))
        except ValueError as error:
            status.set(str(error))
            return
        if not save(): return
        if not remember.get(): fields[-1].delete(0, tk.END)
        status.set('正在等待门锁回执…')
        send.configure(state='disabled')

        def worker():
            try:
                replies.put(open_lock(*request))
            except Exception:
                replies.put('通信异常，请先核对门锁现场状态。')

        threading.Thread(target=worker, daemon=True).start()
        root.after(100, poll_reply)

    send = ttk.Button(frame, text='开锁', command=submit)
    send.grid(row=6, column=1, sticky='e', pady=(10, 6))
    ttk.Label(frame, textvariable=status, wraplength=410, justify='left').grid(
        row=7, columnspan=2, sticky='w', pady=(4, 0))
    fields[-1].bind('<Return>', lambda _: submit())
    fields[-1].focus_set()
    ttk.Checkbutton(frame, text='记住开锁 PIN（当前 Windows 账户加密）',
                    variable=remember, command=save).grid(row=8, columnspan=2, sticky='w', pady=(8, 0))
    ttk.Button(frame, text='保存设置', command=save).grid(row=9, column=1, sticky='e', pady=(8, 0))

    def close():
        if save() and save_remote(): root.destroy()

    root.protocol('WM_DELETE_WINDOW', close)
    root.mainloop()


if __name__ == '__main__':
    main()
