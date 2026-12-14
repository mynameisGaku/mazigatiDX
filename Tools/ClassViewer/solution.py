# SPDX-License-Identifier: MIT
"""Visual Studio の構成をビルドせずに評価する。信頼できるソリューションに限る。"""
import json
import os
import re
import subprocess
from pathlib import Path

HIDDEN = getattr(subprocess, "CREATE_NO_WINDOW", 0)
SKIP = {"vendormodules", "thirdparty", "node_modules", "intermediate", ".git", ".vs"}


def run(command, cwd=None):
    """子プロセスの失敗を診断に残す。ユーザーのコンソールは開かない。"""
    proc = subprocess.run(command, cwd=cwd, capture_output=True, creationflags=HIDDEN, timeout=120)
    raw = proc.stdout + (proc.stderr if proc.returncode else b"")
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        text = raw.decode("mbcs", "replace")
    if proc.returncode:
        raise RuntimeError(text[-2000:] or f"終了コード {proc.returncode}")
    return text.strip()


def environment():
    """MSBuild と Clang を同じ Visual Studio から取得する。"""
    where = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    for folder in run([where, "-all", "-products", "*", "-prerelease", "-property", "installationPath", "-utf8"]).splitlines():
        base = Path(folder)
        build = base / "MSBuild/Current/Bin/amd64/MSBuild.exe"
        llvm = base / "VC/Tools/Llvm/x64"
        if build.is_file() and (llvm / "bin/libclang.dll").is_file():
            resource = run([llvm / "bin/clang.exe", "-print-resource-dir"])
            return build, llvm / "bin/libclang.dll", resource, base / "Common7/IDE/devenv.exe"
    raise RuntimeError("Visual Studio の C++ デスクトップ開発、MSBuild、Windows 用 C++ Clang ツールが必要です。")


def solution(path):
    """ファイル選択時はテキストだけを読む。構成ごとの ActiveCfg は解析開始後に使う。"""
    if path.suffix.lower() != ".sln" or not path.is_file():
        raise ValueError("Visual Studio の .sln を選択してください。")
    raw = path.read_bytes()
    try:
        text = raw.decode("utf-16" if raw.startswith((b"\xff\xfe", b"\xfe\xff")) else "utf-8-sig")
    except UnicodeDecodeError:
        text = raw.decode("mbcs")
    projects = re.findall(r'^\s*Project\([^\n]*?=\s*"([^"]+)"\s*,\s*"([^"]+\.vcxproj)"\s*,\s*"([^"]+)"', text, re.M | re.I)
    configs = re.search(r'GlobalSection\(SolutionConfigurationPlatforms\).*?\n(.*?)EndGlobalSection', text, re.S)
    names = [line.split("=")[0].strip() for line in configs[1].splitlines() if "=" in line] if configs else []
    mapping = { (guid.upper(), key): value.strip() for guid, key, value in re.findall(r'^\s*(\{[^}]+\})\.(.+?)\.ActiveCfg\s*=\s*(.+)$', text, re.M) }
    if not projects or not names:
        raise ValueError("C++ プロジェクトまたはソリューション構成がありません。")
    return projects, names, mapping


def paths(text, base):
    for item in text.split(";"):
        if item.strip():
            yield str((base / item.strip().strip('"')).resolve())


def arguments(item, props, base, platform, resource):
    """ファイルごとの言語規格、定義、インクルード順を再現する。"""
    standards = {"stdcpp14": "c++14", "stdcpp17": "c++17", "stdcpp20": "c++20", "stdcpp23": "c++23", "stdcpp23preview": "c++23", "stdcpplatest": "c++2c"}
    target = {"win32": "i686", "x64": "x86_64", "arm64": "aarch64"}.get(platform.lower())
    if not target:
        raise ValueError(f"未対応のプラットフォーム {platform}")
    version = ".".join(props.get("VCToolsVersion", "").split(".")[:2])
    version = "19." + version[3:] if version.startswith("14.") else "19.40"
    args = ["-x", "c++", "-std=" + standards.get(item.get("LanguageStandard"), "c++14"),
            "--target=" + target + "-pc-windows-msvc", "-fms-compatibility", "-fms-extensions",
            "-fms-compatibility-version=" + version, "-resource-dir=" + resource, "-D_MT", "-w", "-ferror-limit=5"]
    runtime = item.get("RuntimeLibrary", "MultiThreadedDLL")
    if "DLL" in runtime:
        args.append("-D_DLL")
    if "Debug" in runtime:
        args.append("-D_DEBUG")
    for field, prefix in (("PreprocessorDefinitions", "-D"), ("UndefinePreprocessorDefinitions", "-U")):
        args.extend(prefix + p.strip() for p in item.get(field, "").split(";") if p.strip())
    args.extend("-I" + p for p in paths(item.get("AdditionalIncludeDirectories", ""), base))
    for p in paths(props.get("IncludePath", "") + ";" + props.get("ExternalIncludePath", ""), base):
        args.extend(("-isystem", p))
    for p in paths(item.get("ForcedIncludeFiles", ""), base):
        args.extend(("-include", p))
    return tuple(args)


def evaluate(sln, config, tools, vendor=False):
    """翻訳単位、ヘッダー、プロジェクト別の登録数、設定ファイルを集める。"""
    projects, names, mapping = solution(sln)
    if config not in names:
        raise ValueError("構成を選び直してください。")
    build, _, resource, _ = tools
    units, headers, summary, settings = {}, {}, {}, {str(sln)}
    for name, relative, guid in projects:
        project = (sln.parent / relative).resolve()
        mapped = mapping.get((guid.upper(), config), config)
        if not re.fullmatch(r"[\w .()+-]+\|[\w .()+-]+", mapped):
            raise ValueError(f"未対応の構成名 {mapped}")
        cfg, platform = mapped.split("|")
        raw = run([build, project, "/nologo", "/nr:false", "/p:DesignTimeBuild=true", "/p:Configuration=" + cfg, "/p:Platform=" + platform,
                   "/p:SolutionDir=" + str(sln.parent) + "\\", "/p:SolutionPath=" + str(sln),
                   "/p:SolutionName=" + sln.stem, "/p:SolutionFileName=" + sln.name,
                   "-getItem:ClCompile,ClInclude", "-getProperty:IncludePath,ExternalIncludePath,VCToolsVersion,MSBuildAllProjects"], project.parent)
        result = json.loads(raw)
        props = result["Properties"]
        settings.add(str(project))
        settings.update(paths(props.get("MSBuildAllProjects", ""), project.parent))
        # MSBuildAllProjects は一部のインポートしか返さないため、ローカルの共有設定も監視する。
        for folder in (project.parent, project.parent / "Build"):
            for pat in ("*.props", "*.targets"):
                settings.update(str(f) for f in folder.glob(pat))
        label = name if name not in summary else relative
        summary[label] = [0, 0]
        cache = {}
        for kind, table in enumerate((units, headers)):
            for item in result["Items"][("ClCompile", "ClInclude")[kind]]:
                file = Path(item["FullPath"])
                if item.get("ExcludedFromBuild", "").lower() == "true":
                    continue
                if not vendor and SKIP.intersection(p.lower() for p in file.parts):
                    continue
                if not kind and (file.suffix.lower() in {".c", ".asm"} or item.get("CompileAs") == "CompileAsC"):
                    continue
                summary[label][kind] += 1
                if not kind:
                    key = tuple(item.get(x) for x in ("LanguageStandard", "RuntimeLibrary", "PreprocessorDefinitions",
                                                       "UndefinePreprocessorDefinitions", "AdditionalIncludeDirectories", "ForcedIncludeFiles"))
                    if key not in cache:
                        cache[key] = arguments(item, props, project.parent, platform, resource)
                    table[label, str(file)] = cache[key]
                else:
                    table[label, str(file)] = None
        default = next(iter(cache.values()), None) or arguments({}, props, project.parent, platform, resource)
        for key in headers:
            if key[0] == label:
                headers[key] = default
    if not units and not headers:
        raise ValueError("対象の C++ ソースまたはヘッダーがありません。")
    return units, headers, summary, settings
