# SPDX-License-Identifier: MIT
"""ローカル専用のクラス参照ビューア。ウィンドウ単位で解析対象と監視状態を持つ。"""
import argparse
import json
import os
import secrets
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from indexdb import rebuild, stamp, worker_limit, MAX_WORKERS
from solution import HIDDEN, solution

HERE = Path(__file__).resolve().parent
ASSETS = {"index.html", "viewer.html", "viewer.css", "viewer.js", "graph.js", "explore.js", "shell.js"}


def pick_solution():
    """選択時だけ Windows のダイアログを開く。作業ディレクトリは変更しない。"""
    import ctypes as ct
    from ctypes.wintypes import DWORD, WORD, LPWSTR, LPCWSTR, HWND, LPARAM

    class OpenFileName(ct.Structure):
        _fields_ = [("size", DWORD), ("owner", HWND), ("instance", ct.c_void_p),
                    ("filter", LPCWSTR), ("custom", LPWSTR), ("customSize", DWORD),
                    ("filterIndex", DWORD), ("file", LPWSTR), ("capacity", DWORD),
                    ("titleBuffer", LPWSTR), ("titleSize", DWORD), ("folder", LPCWSTR),
                    ("caption", LPCWSTR), ("flags", DWORD), ("fileOffset", WORD),
                    ("extOffset", WORD), ("extension", LPCWSTR), ("data", LPARAM),
                    ("hook", ct.c_void_p), ("template", LPCWSTR), ("reserved", ct.c_void_p),
                    ("reservedFlags", DWORD), ("flagsEx", DWORD)]

    buffer = ct.create_unicode_buffer(32768)
    request = OpenFileName()
    request.size = ct.sizeof(request)
    request.filter = "Visual Studio Solution (*.sln)\0*.sln\0\0"
    request.caption = "信頼する Visual Studio ソリューションを選択"
    request.file = ct.cast(buffer, LPWSTR)
    request.capacity = len(buffer)
    request.flags = 0x80000 | 0x1000 | 0x800 | 0x8  # Explorer 形式、存在するファイル、作業場所固定。
    dlg = ct.windll.comdlg32
    if dlg.GetOpenFileNameW(ct.byref(request)):
        return buffer.value
    if dlg.CommDlgExtendedError():
        raise OSError("ファイル選択画面を開けません。")
    return ""


def editor_command(editor, locations, file, line):
    """表示している索引のソースだけを Visual Studio に渡す。"""
    source = locations.get(file)
    if not source or not Path(source).is_file() or type(line) is not int or not 1 <= line <= 2147483647:
        raise ValueError("参照先が見つかりません。再解析してください。")
    if Path(source).suffix.lower() not in {".h", ".hpp", ".hh", ".hxx", ".cpp", ".cc", ".cxx", ".inl", ".ipp", ".ixx", ".tpp", ".inc"}:
        raise ValueError("C++ のソースとヘッダーだけを開けます。")
    if not editor.is_file():
        raise ValueError("Visual Studio IDE がありません。")
    return [str(editor), "/Edit", source, "/Command", f"Edit.Goto {line}"]


class Session:
    def __init__(self):
        self.lock = threading.RLock()
        self.cancel = threading.Event()
        self.shutdown = threading.Event()
        self.busy = self.auto = False
        self.version = 0
        self.workers = 0  # 0 なら解析のたびに空きメモリと論理 CPU 数から決定する。
        self.selection = self.current = None
        self.files = {}
        self.status = "ソリューションを選択してください"
        self.snapshot = b"{}"
        self.last_seen = time.monotonic()

    def choose(self, path):
        path = path.resolve()
        configs = solution(path)[1]
        with self.lock:
            self.selection = path
        return {"name": str(path), "configs": configs, "workers": self.workers, "recommended": worker_limit()}

    def start(self, options, fresh=False):
        with self.lock:
            if self.busy or self.shutdown.is_set():
                raise ValueError("既に解析中です。")
            self.busy = True
            self.cancel.clear()
            self.status = "解析を準備中"
        threading.Thread(target=self.scan, args=(options, fresh), daemon=False).start()

    def scan(self, options, fresh):
        def update(msg):
            with self.lock:
                self.status = msg

        path, config, vendor, extra = options
        try:
            data, files, locations, editor = rebuild(path, config, update, self.cancel.is_set, vendor, fresh, workers=self.workers, header_include=extra)
            # ビルドの掃除をしてもソリューションごとの規約を残す。
            rules = path.parent / "Saved/Tools/rules.json"
            if not rules.is_file() and getattr(sys, "frozen", False):
                rules = Path(sys.executable).with_name("rules.json")
            data["rules"] = json.loads((rules if rules.is_file() else HERE / "rules.json").read_text(encoding="utf-8-sig"))
            if not isinstance(data["rules"], list) or any(
                not isinstance(rule, dict) or not all(isinstance(rule.get(k), str) and rule[k] for k in ("name", "from", "to"))
                or not isinstance(rule.get("kinds", []), list) for rule in data["rules"]
            ):
                raise ValueError("rules.json の規約名とフォルダー、関係の種類を確認してください。")
            configs = solution(path)[1]
            snapshot = json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode()
            with self.lock:
                self.current = options
                self.available = configs
                self.files, self.locations, self.editor = files, locations, editor
                self.snapshot = snapshot
                self.version += 1
                mode = "統合済み" if data["merged"] else (f"最大 {data['workers']} 並列" if data["workers"] else "再統合")
                self.status = f"{path.name}　{config}　{mode}　解析 {data['scanned']}　再利用 {data['reused']}　失敗 {len(data['errors'])}　{data['seconds']} 秒"
        except Exception as exc:
            with self.lock:
                self.auto = False
                self.status = f"更新できませんでした　{exc}"
        finally:
            with self.lock:
                self.busy = False

    def handle(self, op, body):
        if op == "pick":
            path = pick_solution()
            return self.choose(Path(path)) if path else {}
        with self.lock:
            if op == "scan":
                if not self.selection or (body.get("name") != str(self.selection) and
                                          (not self.current or body.get("name") != str(self.current[0]))):
                    raise ValueError("ソリューションを選択してください。")
                if self.busy or self.shutdown.is_set():
                    raise ValueError("既に解析中です。")
                workers = body.get("workers", self.workers)
                worker_limit(workers)
                self.workers = workers
                self.start((Path(body["name"]), body["config"], bool(body.get("vendor")), body.get("include", "")), bool(body.get("fresh")))
                self.auto = bool(body.get("auto"))
            elif op == "watch":
                self.auto = bool(body["auto"])
            elif op == "stop":
                self.auto = False
                self.cancel.set()
            elif op == "exit":
                self.shutdown.set()
                self.cancel.set()
            elif op == "jump":
                if body["version"] != self.version or not self.version:
                    raise ValueError("表示を更新してください。")
                subprocess.Popen(editor_command(self.editor, self.locations, body["file"], body["line"]), creationflags=HIDDEN)
            elif op == "data":
                return self.snapshot
            elif op != "status":
                raise ValueError("未対応の操作です。")
            current = None
            if self.current:
                sln, config, vendor, extra = self.current
                current = dict(name=str(sln), config=config, vendor=vendor, include=extra, configs=self.available, workers=self.workers, recommended=worker_limit())
            return dict(busy=self.busy, version=self.version, status=self.status, auto=self.auto, current=current)

    def monitor(self, server):
        """更新中は次の監視を始めず、変更が集中する保存直後は少し待つ。"""
        while not self.shutdown.wait(2):
            if time.monotonic() - self.last_seen > 180 and not self.busy:
                break
            with self.lock:
                if not self.auto or self.busy or not self.current:
                    continue
                files = self.files
            if any(stamp(p) != old for p, old in files.items()):
                if self.shutdown.wait(0.6):
                    break
                with self.lock:
                    if self.auto and not self.busy and files is self.files:
                        self.start(self.current)
        server.shutdown()


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, payload, mime="application/json", status=200):
        if not isinstance(payload, bytes):
            payload = json.dumps(payload, ensure_ascii=False).encode()
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("Content-Security-Policy", "default-src 'self'; style-src 'self' 'unsafe-inline'; object-src 'none'; base-uri 'none'; frame-ancestors 'self'")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def route(self):
        if self.headers.get("Host") == self.server.host and self.path.startswith(self.server.prefix):
            return self.path[len(self.server.prefix):].split("?")[0]
        return None

    def do_GET(self):
        if self.path == "/favicon.ico":
            return self.send(b"", status=204)
        file = self.route()
        if file not in ASSETS:
            return self.send({}, status=404)
        mime = {".html": "text/html", ".js": "text/javascript", ".css": "text/css"}[Path(file).suffix]
        self.send((HERE / "ui" / file).read_bytes(), mime)

    def do_POST(self):
        op = self.route()
        if not op or self.headers.get("Origin") != "http://" + self.server.host or self.headers.get("X-Viewer") != "1":
            return self.send({}, status=403)
        try:
            length = int(self.headers.get("Content-Length", 0))
            if not 0 < length <= 16384:
                raise ValueError("要求サイズが不正です。")
            self.server.session.last_seen = time.monotonic()
            result = self.server.session.handle(op, json.loads(self.rfile.read(length)))
        except Exception as exc:
            return self.send({"error": str(exc)}, status=400)
        self.send(result)


def serve(session, launch=True, url_file=None):
    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        server.host = "127.0.0.1:" + str(server.server_port)
        server.prefix = "/" + secrets.token_urlsafe(24) + "/"
        server.session = session
        url = "http://" + server.host + server.prefix + "index.html"
        if launch:
            edge = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft/Edge/Application/msedge.exe"
            if edge.is_file():
                subprocess.Popen([edge, "--app=" + url], creationflags=HIDDEN)
            else:
                os.startfile(url)
        else:
            print(url, flush=True)
            if url_file:
                with url_file.open("x", encoding="utf-8") as stream:
                    stream.write(url)
        threading.Thread(target=session.monitor, args=(server,), daemon=True).start()
        server.serve_forever()


def main():
    parser = argparse.ArgumentParser(description="C++ クラス参照ビューア")
    parser.add_argument("--url-file", type=Path, help="非表示で起動した検証用の URL を新規ファイルへ保存")
    parser.add_argument("--no-open", action="store_true", help="ブラウザーを起動せずに URL を表示")
    parser.add_argument("--solution", type=Path, help="信頼する .sln を起動時に解析")
    parser.add_argument("--config", default="Release|x64")
    parser.add_argument("--index", action="store_true", help="索引更新のみ。結果の概要を表示して終了")
    parser.add_argument("--vendor", action="store_true")
    parser.add_argument("--header-include", default="")
    parser.add_argument("--fresh", action="store_true")
    parser.add_argument("--workers", type=int, choices=range(MAX_WORKERS+1), default=0, metavar="0..32",
                        help="解析の並列数の上限。0 は CPU と空きメモリから自動決定")
    args = parser.parse_args()
    if args.index and not args.solution:
        parser.error("--index には --solution が必要です。")
    session = Session()
    session.workers = args.workers
    if args.solution:
        session.choose(args.solution)
        options = (session.selection, args.config, args.vendor, args.header_include)
        if args.index:
            data = rebuild(options[0], args.config, vendor=args.vendor, fresh=args.fresh, workers=args.workers, header_include=args.header_include)[0]
            print(f"{len(data['nodes'])} 型 / {len(data['edges'])} 件 / {data['seconds']} 秒 / 再利用 {data['reused']}")
            for file, error in data["errors"].items():
                print(file, error)
            return int(bool(data["errors"]))
        session.start(options, args.fresh)
    serve(session, launch=not bool(args.no_open or args.url_file), url_file=args.url_file)


if __name__ == "__main__":
    import multiprocessing
    multiprocessing.freeze_support()
    sys.exit(main())
