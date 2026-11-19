"""Single-lock HTTPS relay. Run behind a trusted HTTPS reverse proxy."""
import argparse
import hmac
import json
from pathlib import Path
import shutil
import sqlite3
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
import re
from threading import Lock
from time import monotonic, time

ID = re.compile(r"[0-9a-f]{32}")
TOKEN = re.compile(r"[0-9a-f]{64}")
PIN = re.compile(r"[0-9]{6,15}")
CLAIM_SECONDS = 5
RESULT_SECONDS = 18
KEEP_SECONDS = 90
NOTIFICATION_FILTER = ("(method = 6 OR (method IN (0, 1, 2, 3, 4, 7) AND result = 1) "
                       "OR (method = 8 AND result = 2))")


class UnlockRelay:
    def __init__(self, database=":memory:", ota_dir=None):
        self.lock = Lock()
        self.requests = {}
        self.last_poll = None
        self.updating_until = 0
        self.ota_dir = Path(ota_dir) if ota_dir else None
        self.database = sqlite3.connect(database, check_same_thread=False)
        self.database.row_factory = sqlite3.Row
        self.database.executescript("""
            CREATE TABLE IF NOT EXISTS events (
                id INTEGER PRIMARY KEY AUTOINCREMENT, source TEXT NOT NULL,
                seq INTEGER NOT NULL, boot INTEGER NOT NULL, elapsed INTEGER NOT NULL,
                epoch INTEGER NOT NULL, method INTEGER NOT NULL, result INTEGER NOT NULL,
                UNIQUE(source, boot, seq)
            );
            CREATE TABLE IF NOT EXISTS device (
                id INTEGER PRIMARY KEY CHECK(id = 1), version TEXT, boot INTEGER,
                door INTEGER, epoch INTEGER, ota INTEGER, ota_supported INTEGER, seen INTEGER
            );
        """)

    def available_version(self):
        if not self.ota_dir:
            return ""
        try:
            with (self.ota_dir / "manifest.txt").open(encoding="ascii") as manifest:
                fields = manifest.read(257).split()
            if (len(fields) == 3 and re.fullmatch(r"[0-9]{1,5}(\.[0-9]{1,5}){2}", fields[0])
                    and re.fullmatch(r"[0-9a-f]{64}", fields[1])
                    and re.fullmatch(r"[0-9a-f]{16,160}", fields[2])
                    and (self.ota_dir / "LOCK.bin").is_file()):
                return fields[0]
        except (OSError, UnicodeError):
            pass
        return ""

    def telemetry(self, path, payload, now):
        fields = payload.split()
        if path == "/v1/device/heartbeat":
            if (len(fields) != 6 or not re.fullmatch(r"[0-9]{1,5}(\.[0-9]{1,5}){2}", fields[0]) or
                    any(not re.fullmatch(r"[0-9]{1,10}", part) for part in fields[1:])):
                return 400, "invalid"
            boot, door, epoch, ota, supported = map(int, fields[1:])
            if door > 2 or ota > 4 or supported > 1 or any(n > 0xffffffff for n in (boot, epoch)):
                return 400, "invalid"
            with self.database:
                self.database.execute("REPLACE INTO device VALUES (1,?,?,?,?,?,?,?)",
                                      (fields[0], boot, door, epoch, ota, supported, int(time())))
            self.last_poll = now
            if ota != 1:
                self.updating_until = 0
            return 204, ""
        if path == "/v1/device/updating" and not fields:
            self.updating_until = now + 210
            with self.database:
                self.database.execute("UPDATE device SET ota = 1 WHERE id = 1")
            return 204, ""
        if path == "/v1/device/event":
            if (len(fields) != 7 or not re.fullmatch(r"[0-9a-f]{16}", fields[0]) or
                    any(not re.fullmatch(r"[0-9]{1,10}", part) for part in fields[1:])):
                return 400, "invalid"
            seq, boot, elapsed, epoch, method, result = map(int, fields[1:])
            if not seq or method > 9 or result > 15 or any(n > 0xffffffff for n in (seq, boot, elapsed, epoch)):
                return 400, "invalid"
            with self.database:
                self.database.execute("INSERT OR IGNORE INTO events (source,seq,boot,elapsed,epoch,method,result) "
                                      "VALUES (?,?,?,?,?,?,?)", (fields[0], seq, boot, elapsed, epoch, method, result))
                self.database.execute("DELETE FROM events WHERE id < "
                                      "(SELECT id FROM events ORDER BY id DESC LIMIT 1 OFFSET 4095)")
            return 204, ""
        if path == "/v1/app/status":
            row = self.database.execute("SELECT * FROM device WHERE id = 1").fetchone()
            state = dict(row) if row else {}
            state["online"] = self.last_poll is not None and now - self.last_poll <= 12
            state["available"] = self.available_version()
            last_open = self.database.execute("SELECT * FROM events WHERE method=8 AND result=2 "
                                              "ORDER BY id DESC LIMIT 1").fetchone()
            state["last_open"] = dict(last_open) if last_open else None
            if state.get("ota") == 1 and now >= self.updating_until:
                state["ota"] = 2
            return 200, json.dumps(state, separators=(",", ":"))
        if path == "/v1/app/events":
            rows = self.database.execute("SELECT * FROM events ORDER BY id DESC LIMIT 64")
            return 200, json.dumps([dict(row) for row in rows], separators=(",", ":"))
        if path == "/v1/app/alerts/latest":
            row = self.database.execute("SELECT COALESCE(MAX(id), 0) FROM events WHERE " +
                                        NOTIFICATION_FILTER).fetchone()
            return 200, str(row[0])
        prefix = "/v1/app/alerts/"
        if path.startswith(prefix) and re.fullmatch(r"[0-9]{1,18}", path[len(prefix):]):
            rows = self.database.execute("SELECT * FROM events WHERE " + NOTIFICATION_FILTER +
                                         " AND id > ? ORDER BY id LIMIT 32", (int(path[len(prefix):]),))
            return 200, json.dumps([dict(row) for row in rows], separators=(",", ":"))
        return None

    def prune(self, now):
        for request_id, command in list(self.requests.items()):
            age = now - command["created"]
            if age >= KEEP_SECONDS:
                del self.requests[request_id]
            elif command["state"] == "pending" and age >= CLAIM_SECONDS:
                command.update(state="expired", pin=None)
            elif command["state"] == "claimed" and age >= RESULT_SECONDS:
                command["state"] = "unknown"

    def dispatch(self, path, payload):
        with self.lock:
            now = monotonic()
            self.prune(now)
            reply = self.telemetry(path, payload, now)
            if reply is not None:
                return reply

            if path == "/v1/device/claim":
                if payload:
                    return 400, "invalid"
                self.last_poll = now
                for request_id, command in self.requests.items():
                    if command["state"] == "pending":
                        ttl = int((CLAIM_SECONDS - (now - command["created"])) * 1000)
                        pin = command["pin"]
                        command.update(state="claimed", pin=None)
                        if ttl > 0:
                            operation = "ota " if command.get("maintenance") else ""
                            return 200, f"{request_id} {ttl} {operation}{pin}"
                        command["state"] = "expired"
                return 204, ""

            if path == "/v1/device/result":
                fields = payload.split()
                if (len(fields) != 3 or not ID.fullmatch(fields[0]) or
                        not re.fullmatch(r"0|[2-9]|1[01]", fields[1]) or
                        not re.fullmatch(r"[0-9]{1,2}", fields[2])):
                    return 400, "invalid"
                command = self.requests.get(fields[0])
                result = f"result {fields[1]} {fields[2]}"
                if command and command["state"] in ("claimed", "unknown"):
                    command["state"] = result
                    return 204, ""
                if command and command["state"] == result:
                    return 204, ""
                return 409, "unknown"

            if path in ("/v1/app/unlock", "/v1/app/ota"):
                fields = payload.split()
                if len(fields) != 2 or not ID.fullmatch(fields[0]) or not PIN.fullmatch(fields[1]):
                    return 400, "invalid"
                request_id, pin = fields
                if request_id in self.requests:
                    return 409, "duplicate"
                if any(item["state"] in ("pending", "claimed") for item in self.requests.values()):
                    return 409, "busy"
                if now < self.updating_until:
                    return 409, "busy"
                if self.last_poll is None or now - self.last_poll > 7:
                    return 503, "offline"
                maintenance = path.endswith("/ota")
                if maintenance and not self.available_version():
                    return 404, "no update"
                if len(self.requests) >= 64:
                    return 429, "busy"
                self.requests[request_id] = {"created": now, "state": "pending", "pin": pin, "maintenance": maintenance}
                return 202, ""

            prefix = "/v1/app/requests/"
            if path.startswith(prefix) and ID.fullmatch(path[len(prefix):]):
                command = self.requests.get(path[len(prefix):])
                if command:
                    state = command["state"]
                    return 200, "pending" if state == "claimed" else state
            return 404, "unknown"


class RelayServer(ThreadingHTTPServer):
    def service_actions(self):
        with self.relay.lock:
            self.relay.prune(monotonic())


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def setup(self):
        self.request.settimeout(5)
        super().setup()

    def log_message(self, *args):
        pass

    def reply(self, status, text):
        data = text.encode("ascii")
        self.send_response(status)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        if data:
            self.wfile.write(data)

    def handle_api(self, method):
        path = self.path
        device_post = ("/v1/device/claim", "/v1/device/result", "/v1/device/heartbeat",
                       "/v1/device/event", "/v1/device/updating")
        ota_download = ("/v1/device/ota/manifest", "/v1/device/ota/image")
        if (method == "POST" and path in device_post) or (method == "GET" and path in ota_download):
            role = "device"
        elif (method == "POST" and path in ("/v1/app/unlock", "/v1/app/ota") or
              method == "GET" and (path.startswith(("/v1/app/requests/", "/v1/app/alerts/")) or
                                   path in ("/v1/app/status", "/v1/app/events"))):
            role = "app"
        else:
            self.close_connection = True
            self.reply(404, "unknown")
            return

        provided = self.headers.get("Authorization", "").encode("latin-1")
        if not hmac.compare_digest(provided, self.server.auth[role]):
            self.close_connection = True
            self.reply(401, "unauthorized")
            return
        length = self.headers.get("Content-Length", "0")
        if (self.headers.get("Transfer-Encoding") or not re.fullmatch(r"[0-9]{1,3}", length) or int(length) > 256
                or (method == "GET" and int(length) != 0)):
            self.close_connection = True
            self.reply(400, "invalid")
            return
        try:
            raw = self.rfile.read(int(length))
            if len(raw) != int(length):
                self.close_connection = True
                self.reply(400, "invalid")
                return
            data = raw.decode("ascii")
        except (UnicodeError, TimeoutError):
            self.close_connection = True
            self.reply(400, "invalid")
            return
        if path in ota_download:
            self.send_ota_file(path.endswith("/image"))
        else:
            self.reply(*self.server.relay.dispatch(path, data))

    def send_ota_file(self, image):
        relay = self.server.relay
        if not relay.available_version():
            self.reply(404, "no update")
            return
        path = relay.ota_dir / ("LOCK.bin" if image else "manifest.txt")
        try:
            handle = path.open("rb")
        except OSError:
            self.reply(404, "no update")
            return
        with handle:
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(os.fstat(handle.fileno()).st_size))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            shutil.copyfileobj(handle, self.wfile, 16384)

    def do_POST(self):
        self.handle_api("POST")

    def do_GET(self):
        if self.path == "/healthz":
            self.reply(200, "ok")
            return
        self.handle_api("GET")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=os.environ.get("PORT", "8787"))
    parser.add_argument("--database", default="lock-events.sqlite3")
    parser.add_argument("--ota-dir", type=Path)
    args = parser.parse_args()
    device_token = os.environ.get("XINYU_DEVICE_TOKEN", "")
    app_token = os.environ.get("XINYU_APP_TOKEN", "")
    if not TOKEN.fullmatch(device_token) or not TOKEN.fullmatch(app_token) or device_token == app_token:
        parser.error("Set distinct XINYU_DEVICE_TOKEN and XINYU_APP_TOKEN values (64 lowercase hex digits each).")
    with RelayServer((args.host, args.port), Handler) as server:
        server.auth = {"device": f"Bearer {device_token}".encode("ascii"),
                       "app": f"Bearer {app_token}".encode("ascii")}
        server.relay = UnlockRelay(args.database, args.ota_dir)
        server.serve_forever()


if __name__ == "__main__":
    main()
