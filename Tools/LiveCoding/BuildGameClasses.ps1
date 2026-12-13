# SPDX-License-Identifier: MIT
# 本体のビルドで決まったクラスと通常の実装を、次の世代の DLL にビルドする。
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string] $ProjectRoot,
    [Parameter(Mandatory = $true)][string] $OutputDirectory,
    [Parameter(Mandatory = $true)][string] $GameExecutable
)

Set-StrictMode -Version Latest
# 非表示で起動した MSBuild の日本語診断を、専用コンソールと同じ UTF-8 で受け取る。
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath $ProjectRoot).FullName # 今回実行しているゲームのルート。
$source = Join-Path $root 'Source' # ゲームの通常のソースのみを対象にする。
$saved = Join-Path $root 'Saved'
$generations = Join-Path $saved 'LiveClasses'
$stage = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\') # このビルド専用の作業領域。
if (![IO.Path]::GetDirectoryName($stage).Equals($generations, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'OutputDirectory must be a generation directory directly under <ProjectRoot>\Saved\LiveClasses.'
}
foreach ($folder in $source, $saved, $generations, $stage) {
    if ((Test-Path -LiteralPath $folder) -and ((Get-Item -LiteralPath $folder -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Refusing linked directory: $folder"
    }
}
[void][IO.Directory]::CreateDirectory($stage)
if (Get-ChildItem -LiteralPath $stage -Force | Where-Object { $_.Name -ne 'Build.log' }) {
    throw "Generation directory is already in use: $stage"
}

# 参照する設定とインポートライブラリは、起動中の実行ファイルの隣から取得する。
$game = Get-Item -LiteralPath $GameExecutable
if ($game.PSIsContainer -or $game.Extension -ne '.exe') {
    throw "Expected the running game executable: $GameExecutable"
}
$manifest = [IO.Path]::ChangeExtension($game.FullName, '.live.json')
$imports = [IO.Path]::ChangeExtension($game.FullName, '.live.lib')
$info = ConvertFrom-Json -InputObject ([IO.File]::ReadAllText($manifest))
$configuration = $info.Configuration # 本体と C++ ランタイムの種類をそろえる。
if ($configuration -cnotin 'Debug', 'Release' -or !$info.Sources -or $info.Headers -isnot [PSCustomObject]) {
    throw "Invalid live class manifest. Rebuild the game: $manifest"
}
$selection = Join-Path $root 'LiveCoding.json' # 本体ビルド時に対象を決めたゲームの設定。
$selectionHash = if ($info.PSObject.Properties['SourceSelectionHash']) { $info.SourceSelectionHash } else { '' } # 設定に対応する前の本体も扱う。
$registered = @{} # 本体と同じ .cpp の相対パス。設定で選んだ通常の実装も含む。
foreach ($file in $info.Sources) {
    $registered.Add($file, $true)
}
$headers = @{} # 本体のビルド時に読んだヘッダーとその SHA-256。
foreach ($header in $info.Headers.PSObject.Properties) {
    $headers.Add($header.Name, $header.Value)
}

# 実際の Source を起点にたどる。設定ファイルのパスは照合にしか使わない。
function Get-GameClassFiles([string] $Folder) {
    foreach ($entry in Get-ChildItem -LiteralPath $Folder -Force) {
        if ($Folder -eq $source -and $entry.Name -eq 'SelfTest') {
            continue
        }
        if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Refusing linked source: $($entry.FullName)"
        }
        if ($entry.PSIsContainer) {
            Get-GameClassFiles $entry.FullName
        }
        elseif ($entry.Extension -in '.cpp', '.h', '.hpp', '.inl', '.hxx') {
            $entry
        }
    }
}

# 起動元の PowerShell モジュール構成に依存せず、ビルド時と同じ方法で SHA-256 を求める。
function Get-GameFileHash([string] $Path) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    $stream = [IO.File]::OpenRead($Path)
    try { return [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '') }
    finally { $stream.Dispose(); $algorithm.Dispose() }
}

$sourceHashes = @{} # コンパイル中に上書きされた古い実装を公開しない。

# 最初はビルド用のコピーを検査し、ビルド後には元のファイルをもう一度検査する。
function Confirm-GameClassFiles([switch] $Snapshot) {
    $currentHash = ''
    if (Test-Path -LiteralPath $selection) {
        $item = Get-Item -LiteralPath $selection -Force
        if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Expected a regular file: $selection" }
        $currentHash = Get-GameFileHash $selection
    }
    if ($currentHash -cne $selectionHash) { throw 'LiveCoding.json changed. Rebuild and restart the game.' }
    $remaining = $registered.Clone() # 削除された登録ソースを検出する。
    $expected = $headers.Clone() # ヘッダーの追加・削除・内容変更は本体の再ビルドが必要。
    foreach ($file in Get-GameClassFiles $source) {
        $relative = $file.FullName.Substring($root.TrimEnd('\').Length + 1).Replace('\', '/')
        if ($file.Extension -eq '.cpp') {
            if (!$remaining.ContainsKey($relative)) { continue }
            $remaining.Remove($relative)
        }
        elseif (!$expected.ContainsKey($relative)) {
            throw "Header added. Rebuild and restart the game: $relative"
        }

        $path = $file.FullName
        if ($Snapshot) {
            $path = Join-Path $work $relative
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
            [IO.File]::Copy($file.FullName, $path)
        }
        $hash = Get-GameFileHash $path
        if ($file.Extension -eq '.cpp') {
            if ($Snapshot) { $sourceHashes.Add($relative, $hash) }
            elseif ($sourceHashes[$relative] -cne $hash) { throw "Source changed during compilation. Compile again: $relative" }
        }
        else {
            if ($hash -ne $expected[$relative]) {
                throw "Header changed. Rebuild and restart the game: $relative"
            }
            $expected.Remove($relative)
        }
    }
    if ($remaining.Count -or $expected.Count) {
        throw "Source or header missing. Rebuild and restart the game: $($remaining.Keys -join ', ') $($expected.Keys -join ', ')"
    }
}

# 既存の作業場所を再利用しない。実行中のゲームが開いたログはこのフォルダーの外にある。
$work = (New-Item -Path (Join-Path $stage 'Work') -ItemType Directory).FullName
try {
    $objects = (New-Item -Path (Join-Path $work 'obj') -ItemType Directory).FullName
    Confirm-GameClassFiles -Snapshot
    [IO.File]::Copy($imports, (Join-Path $objects 'GameHost.lib'))
    $locator = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $builder = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1
    if (!$builder) { throw 'MSBuild with MSVC x64 tools was not found.' }
    $project = Join-Path $PSScriptRoot 'GameClasses.vcxproj' # ツールと同じ開発ツリーのヘッダーを使う。
    & $builder $project /nologo /nr:false /m:1 /v:minimal /t:Build "/p:Configuration=$configuration" /p:Platform=x64 "/p:LiveStage=$work" | ForEach-Object {
        # 診断に一時コピーの名前が出た場合は、編集元のファイルを開けるようにする。
        $_.Replace("$work\Source\", "$source\")
    }
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    # 保存がビルドと重なって型が変わった場合は完成した DLL を渡さない。
    Confirm-GameClassFiles
    [IO.File]::Copy((Join-Path $objects 'GameClasses.dll'), (Join-Path $stage 'GameClasses.dll'))
}
finally {
    # 成功・失敗のどちらでも、今回作ったソースのコピーと中間ファイルだけを消す。
    $owned = Get-Item -LiteralPath $work -Force
    foreach ($folder in $saved, $generations, $stage, $work) {
        if ((Get-Item -LiteralPath $folder -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Refusing linked build directory: $folder"
        }
    }
    if ($owned.Parent.FullName -ne $stage -or $owned.Name -ne 'Work' -or (Get-ChildItem -LiteralPath $work -Recurse -Force -Attributes ReparsePoint)) {
        throw "Unsafe build directory: $work"
    }
    Remove-Item -LiteralPath $owned.FullName -Recurse -Force
}
exit 0
