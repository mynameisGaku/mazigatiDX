# SPDX-License-Identifier: MIT
"""ワーカーごとに Clang を初期化し、型・関係・根拠位置を取り出す。"""
from functools import lru_cache
import os
import json
import zlib

import clang.cindex as c

K = c.CursorKind
CLASSES = {k.value for k in (K.CLASS_DECL, K.STRUCT_DECL, K.CLASS_TEMPLATE, K.CLASS_TEMPLATE_PARTIAL_SPECIALIZATION)}
METHODS = {k.value for k in (K.CXX_METHOD, K.CONSTRUCTOR, K.DESTRUCTOR, K.FUNCTION_TEMPLATE, K.CONVERSION_FUNCTION)}
POINTERS = {c.TypeKind.POINTER, c.TypeKind.LVALUEREFERENCE, c.TypeKind.RVALUEREFERENCE}
FIELDS = {"内包", "型引数", "要素", "共有保持", "単独所有"}
OWNERSHIP = {"TUniquePtr": "単独所有", "unique_ptr": "単独所有", "TSharedPtr": "共有保持",
             "shared_ptr": "共有保持", "weak_ptr": "参照", "TWeakPtr": "参照", "TArray": "要素",
             "vector": "要素", "array": "要素", "TOptional": "要素", "optional": "要素"}


def initialize(dll, root, members, excludes):
    """親の処理とゲームの実行を妨げないよう、低優先度の別プロセスで解析する。"""
    global index, local_file
    import ctypes
    ctypes.windll.kernel32.SetPriorityClass(ctypes.windll.kernel32.GetCurrentProcess(), 0x4000)
    c.Config.set_compatibility_check(False)
    c.Config.set_library_file(str(dll))
    index = c.Index.create()
    prefix = os.path.normcase(str(root)) + os.sep

    @lru_cache(maxsize=65536)
    def local_file(name):
        path = os.path.normpath(name)
        if path in members:
            return path
        lower = os.path.normcase(path)
        if lower.startswith(prefix) and not excludes.intersection(lower[len(prefix):].split(os.sep)):
            return path
        return ""


# 関数本体では必要な節だけ Python 側に残す。子への再帰は libclang 内で実行する。
METHOD_USES = {k.value for k in (K.CALL_EXPR, K.PARM_DECL, K.VAR_DECL, K.MEMBER_REF_EXPR, K.TYPE_REF)}


@c.callbacks["cursor_visit"]
def collect_use(child, parent, output):
    if child._kind_id in METHOD_USES:
        output.append(child)
    return 2  # CXChildVisit_Recurse


def method_uses(cursor):
    uses = []
    c.conf.lib.clang_visitChildren(cursor, collect_use, uses)
    for child in uses:
        child._tu = cursor.translation_unit
        yield child


def extract(tu):
    """翻訳単位内では USR で型を統合する。呼び出しは静的に解決できた宣言に限る。"""
    nodes, edges = {}, set()

    def location(cursor):
        file = cursor.location.file
        return local_file(file.name) if file else ""

    # 同一翻訳単位内の同じ宣言だけを再利用する。マクロや設定が違う別の単位に持ち越さない。
    declarations = {}

    def register(cursor):
        if not cursor or cursor._kind_id not in CLASSES:
            return ""
        code = cursor.hash
        hit = declarations.get(code)
        if hit and hit[0] == cursor:
            return hit[1]
        usr = resolve(cursor)
        # 定義がない前方宣言は、同じ型のどの宣言位置を表示するかが走査順で変わる。
        if not usr or nodes[usr][3]:
            declarations[code] = (cursor, usr)
        return usr

    def resolve(cursor):
        if not cursor.spelling:
            return ""
        if cursor._kind_id in (K.CLASS_DECL.value, K.STRUCT_DECL.value):
            cursor = c.conf.lib.clang_getSpecializedCursorTemplate(cursor) or cursor
        usr = cursor.get_usr()
        if not usr or cursor.spelling.startswith("("):
            return ""
        if usr in nodes and nodes[usr][3]:
            return usr
        definition = cursor.get_definition() or cursor
        source = location(definition)
        if not source:
            return ""
        parts = [cursor.spelling]
        parent = cursor.semantic_parent
        while parent and parent._kind_id != K.TRANSLATION_UNIT.value:
            if parent.spelling:
                parts.append(parent.spelling)
            parent = parent.semantic_parent
        nodes[usr] = ("::".join(reversed(parts)), source, definition.location.line, int(definition.is_definition()))
        return usr

    def types(t, relation, depth=0):
        if depth > 10:
            return
        t = t.get_canonical()
        if t.kind in POINTERS:
            yield from types(t.get_pointee(), "参照" if relation in FIELDS else relation, depth + 1)
            return
        if t.kind == c.TypeKind.CONSTANTARRAY:
            yield from types(t.element_type, relation, depth + 1)
            return
        decl = t.get_declaration()
        if not decl:
            return
        dest = register(decl)
        if dest:
            yield dest, relation
        if relation == "継承":
            return
        sub = OWNERSHIP.get(decl.spelling, "型引数") if relation in FIELDS else relation
        for i in range(t.get_num_template_arguments()):
            arg = t.get_template_argument_type(i)
            if arg.kind != c.TypeKind.INVALID:
                yield from types(arg, sub, depth + 1)

    def method(x, owner):
        """関数の宣言と本体を分け、同じ行の異なる呼び出しは列番号で区別する。"""
        signature = x.displayname

        def add(dest, relation, note, item):
            if dest and dest != owner:
                file = location(item)
                if file:
                    edges.add((owner, dest, relation, signature, note, file, item.location.line, item.location.column))

        for dest, relation in types(x.result_type, "戻り値"):
            add(dest, relation, x.result_type.spelling, x)
        for y in method_uses(x):
            kind = y._kind_id
            if kind == K.CALL_EXPR.value:
                ref = y.referenced
                if ref:
                    add(register(ref.semantic_parent), "呼出", ref.spelling + "()", y)
                    if ref.spelling in ("GetAppSubsystem", "GetSubsystem"):
                        for dest, relation in types(y.type, "取得"):
                            add(dest, relation, ref.spelling + "<" + nodes[dest][0] + ">()", y)
            elif kind in (K.PARM_DECL.value, K.VAR_DECL.value):
                for dest, relation in types(y.type, "引数" if kind == K.PARM_DECL.value else "局所"):
                    add(dest, relation, y.type.spelling + " " + y.spelling, y)
            elif kind == K.MEMBER_REF_EXPR.value:
                ref = y.referenced
                if ref and ref._kind_id == K.FIELD_DECL.value:
                    add(register(ref.semantic_parent), "メンバー", ref.spelling, y)
            elif kind == K.TYPE_REF.value:
                add(register(y.referenced), "型指定", y.spelling, y)

    def visit(x):
        kind = x._kind_id
        if kind in (K.NAMESPACE.value, K.LINKAGE_SPEC.value, K.UNEXPOSED_DECL.value):
            for item in x.get_children():
                visit(item)
        elif kind in CLASSES:
            owner = register(x)
            if not owner or not x.is_definition():
                return
            for item in x.get_children():
                if item._kind_id in CLASSES or item._kind_id in METHODS:
                    visit(item)
                if item._kind_id not in (K.CXX_BASE_SPECIFIER.value, K.FIELD_DECL.value):
                    continue
                relation = "継承" if item._kind_id == K.CXX_BASE_SPECIFIER.value else "内包"
                for dest, label in types(item.type, relation):
                    if dest != owner:
                        edges.add((owner, dest, label, "", item.spelling + " · " + item.type.spelling,
                                   location(item), item.location.line, item.location.column))
        elif kind in METHODS:
            owner = register(x.semantic_parent)
            if owner:
                method(x, owner)

    for cursor in tu.cursor.get_children():
        if location(cursor):
            visit(cursor)
    declarations.clear()
    return nodes, sorted(edges)


def analyze(file, args):
    """解析に失敗した場合は古い結果に成功印を付けない。"""
    try:
        tu = index.parse(file, args=args)
        errors = [str(d) for d in tu.diagnostics if d.severity >= 3]
        deps = {local_file(h.include.name) for h in tu.get_includes()}
        deps.discard("")
        if errors:
            return None, deps, "\n".join(errors[:3])
        blob = json.dumps(extract(tu), ensure_ascii=False, separators=(",", ":")).encode()
        return zlib.compress(blob, 1), deps, ""
    except Exception as exc:
        return None, set(), str(exc) or type(exc).__name__
