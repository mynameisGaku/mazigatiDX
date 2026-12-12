# SPDX-License-Identifier: MIT
"""ソリューションと構成ごとの索引。中断時は直前の完了版を保つ。"""
from concurrent.futures import ProcessPoolExecutor, wait, FIRST_COMPLETED
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import sys
import time
import zlib

import analyzer
from solution import environment, evaluate, SKIP

# 型の抽出方法や、保存する位置の形式が変わると再解析する。
VERSION = "1"


def stamp(path):
    try:
        st = os.stat(path)
        return st.st_mtime_ns, st.st_size
    except OSError:
        return -1, -1


def key(value):
    return hashlib.sha256(repr(value).encode()).hexdigest()


def cache_path(sln, config, vendor):
    folder = Path(os.environ["LOCALAPPDATA"]) / "mazigatiDX/ClassViewer"
    # Store 版 Python のファイル仮想化で exe 側の SQLite ジャーナルを参照しないように分ける。
    if not getattr(sys, "frozen", False):
        folder /= "Python-" + key(os.path.normcase(sys.executable))[:12]
    folder.mkdir(parents=True, exist_ok=True)
    return folder / (key((os.path.normcase(sln), config, vendor, VERSION)) + ".sqlite3")


def rebuild(sln, config, progress=print, cancelled=lambda: False, vendor=False, fresh=False, workers=4, database=None, header_include=''):
    """更新した単位と、そのヘッダーを参照していた単位だけを解析する。"""
    started = time.monotonic()
    progress("プロジェクトの設定を取得中")
    tools = environment()
    units, headers, projects, settings = evaluate(sln, config, tools, vendor)
    if header_include:
        folder = Path(header_include).resolve()
        if not folder.is_dir():
            raise ValueError("単独ヘッダー用の追加フォルダーがありません。")
        headers = {k: (*args, "-I" + str(folder)) for k, args in headers.items()}
    members = {file: name for name, file in [*units, *headers]}
    seen = {file: stamp(file) for file in settings | set(members)}
    db = sqlite3.connect(database or cache_path(sln, config, vendor))
    try:
        db.execute("CREATE TABLE IF NOT EXISTS unit(project TEXT, file TEXT, flags TEXT, deps TEXT, result BLOB, PRIMARY KEY(project,file))")
        db.execute("CREATE TABLE IF NOT EXISTS input(file TEXT PRIMARY KEY, modified INTEGER, bytes INTEGER)")
        db.execute("BEGIN IMMEDIATE")
        old = {p: (t, n) for p, t, n in db.execute("SELECT * FROM input")}
        existing = {(p, f): (args, json.loads(deps)) for p, f, args, deps in db.execute("SELECT project,file,flags,deps FROM unit")}
        for file in old.keys() - seen.keys():
            seen[file] = stamp(file)
        changed = {p for p in seen if old.get(p) != seen[p]}
        active, included, errors = set(), set(), {}
        count = 0
        version = (str(tools[1]), stamp(tools[1]), VERSION)
        context = (tools[1], sln.parent, set(members), set() if vendor else SKIP)
        with ProcessPoolExecutor(max_workers=workers, initializer=analyzer.initialize, initargs=context) as pool:
            def index_batch(batch):
                nonlocal count
                queue = []
                for identity, args in batch.items():
                    active.add(identity)
                    digest = key((version, args))
                    previous, deps = existing.get(identity, ("", []))
                    if not fresh and previous == digest and identity[1] not in changed and changed.isdisjoint(deps):
                        included.update(deps)
                    else:
                        queue.append((identity, digest, args))
                total = len(queue)
                busy = {}
                while queue or busy:
                    if cancelled():
                        raise InterruptedError("解析を中止しました")
                    while queue and len(busy) < workers:
                        identity, digest, args = queue.pop()
                        busy[pool.submit(analyzer.analyze, identity[1], args)] = (identity, digest)
                    for future in wait(busy, timeout=0.4, return_when=FIRST_COMPLETED).done:
                        identity, digest = busy.pop(future)
                        file = identity[1]
                        result, deps, error = future.result()
                        progress(f"{'ヘッダー' if batch is not units else 'ソース'} {total-len(queue)-len(busy)} / {total}　{Path(file).name}")
                        count += 1
                        included.update(deps)
                        for path in deps:
                            if path not in seen:
                                seen[path] = stamp(path)
                        if error:
                            errors[file] = error
                            # 失敗した単位は次回必ず再試行する。以前の辺は混ぜない。
                            db.execute("DELETE FROM unit WHERE project=? AND file=?", identity)
                        else:
                            db.execute("INSERT OR REPLACE INTO unit VALUES(?,?,?,?,?)", (*identity, digest, json.dumps(sorted(deps)), result))
            index_batch(units)
            index_batch({k: v for k, v in headers.items() if k[1] not in included})
        for identity in existing.keys() - active:
            db.execute("DELETE FROM unit WHERE project=? AND file=?", identity)
        watch = {p: seen[p] for p in settings | set(members) | included}
        db.execute("DELETE FROM input")
        db.executemany("INSERT INTO input VALUES(?,?,?)", ((p, *s) for p, s in watch.items()))
        progress("型と参照箇所を統合中")
        nodes, refs = {}, set()
        for owner, blob in db.execute("SELECT project,result FROM unit ORDER BY project,file"):
            if cancelled():
                raise InterruptedError("解析を中止しました")
            symbols, edges = json.loads(zlib.decompress(blob))
            for usr, node in symbols.items():
                if usr not in nodes or node[3] > nodes[usr][3]:
                    nodes[usr] = node + [members.get(node[1], owner), usr]
            refs.update(map(tuple, edges))
        if not nodes and errors:
            raise ValueError(next(iter(errors.values())))
        ids = {u: i for i, u in enumerate(sorted(nodes, key=lambda u: (nodes[u][0].lower(), u)))}
        paths = {}

        def display(path):
            if path not in paths:
                try:
                    paths[path] = Path(path).relative_to(sln.parent).as_posix()
                except ValueError:
                    paths[path] = Path(path).as_posix()
            return paths[path]

        for node in nodes.values():
            node[1] = display(node[1])
        entries = [[ids[a], ids[b], kind, fn, text, display(file), line, col]
                   for a, b, kind, fn, text, file, line, col in sorted(refs)]
        data = dict(solution=sln.name, config=config, projects=projects, nodes=[nodes[u] for u in ids],
                    edges=entries, files=len(units), headers=len(headers), scanned=count, reused=len(active)-count,
                    errors={display(p): msg for p, msg in errors.items()}, seconds=round(time.monotonic()-started, 1))
        if cancelled():
            raise InterruptedError("解析を中止しました")
        db.commit()
        return data, watch, {v: k for k, v in paths.items()}, tools[3]
    finally:
        db.close()
