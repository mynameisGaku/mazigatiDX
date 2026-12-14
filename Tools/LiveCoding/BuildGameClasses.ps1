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
. (Join-Path $PSScriptRoot 'WorldClasses.ps1')
. (Join-Path $PSScriptRoot '..\Reflection\GXHeaderTool.ps1')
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
# 以前の本体には除外一覧がないので、新規と既存の対象外ファイルを区別できるときだけ追加を許可する。
$automatic = !$selectionHash -and $info.PSObject.Properties['ExcludedSources'] -and $info.ExcludedSources -is [array]
$excluded = @{} # ビルド対象外、登録外、または本体だけで使う実装。
if ($automatic) {
    foreach ($file in $info.ExcludedSources) { $excluded.Add($file, $true) }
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

# 本体をビルドしてから新しく揃った宣言と実装を、同じ DLL にまとめる。
function Get-AdditionalGameFiles([hashtable] $Files) {
    $added = @{}
    if (!$automatic) { return $added }
    foreach ($relative in $Files.Keys) {
        if ($relative -notmatch '\.(?:h|hpp|hxx)$' -or $relative -like 'Source/Application/*') { continue }
        $implementation = [IO.Path]::ChangeExtension($relative, '.cpp')
        if (!$Files.ContainsKey($implementation) -or $implementation -eq 'Source/main.cpp' -or $registered.ContainsKey($implementation) -or $excluded.ContainsKey($implementation)) { continue }
        if ($headers.ContainsKey($relative)) {
            throw "New implementation for a pre-existing header. Rebuild and restart the game: $implementation"
        }
        $added[$relative] = $true
        $added[$implementation] = $true
    }
    return $added
}

# DLL の初期化時点で本体に登録を残す処理や、オブジェクトの寿命を変える処理は追加しない。
function Confirm-AdditionalGameFile([string] $Path, [string] $Relative) {
    $code = Get-LiveGameCode $Path
    if ($code -cmatch '\b(?:w?main|w?WinMain|DllMain|REGISTER_SUBSYSTEM|NStartupHook\s*::\s*Add|REGISTER_LIVE_GAME_CLASS|REGISTER_LIVE_GAME_SOURCE|REGISTER_WORLD_ACTOR|REGISTER_WORLD_SCRIPT|GX(?:CLASS|STRUCT|ENUM|PROPERTY)|OnSpawn|OnDestroy|OnEnter|OnExit)\s*\(') {
        throw "Added game entry or lifetime hook. Rebuild and restart the game: $Relative"
    }
}

# 既存のヘッダーが別の宣言を読むと、本体と DLL で同じ型の配置が変わりうる。
function Confirm-HeaderIncludes([hashtable] $Added) {
    if (!$Added.Count) { return }
    $newPaths = @{} # 相対パスの . や .. を解決した結果を、コピー先の範囲内で照合する。
    foreach ($file in $Added.Keys) { $newPaths[[IO.Path]::GetFullPath((Join-Path $work $file))] = $file }
    foreach ($relative in $headers.Keys) {
        $path = Join-Path $work $relative
        $text = [IO.File]::ReadAllText($path)
        foreach ($match in [regex]::Matches($text, '(?m)(?:^\s*#\s*include\s*|\b__has_include\s*\(\s*)([<"])([^">\r\n]+)[">]')) {
            $include = $match.Groups[2].Value.Replace('\','/')
            if ([IO.Path]::IsPathRooted($include)) { continue }
            # 引用符ではヘッダーと同じ場所を最初に探す。そこで解決できれば別フォルダーの同名ファイルは影響しない。
            if ($match.Groups[1].Value -eq '"') {
                $local = [IO.Path]::GetFullPath([IO.Path]::Combine([IO.Path]::GetDirectoryName($path), $include))
                if ($newPaths.ContainsKey($local)) {
                    throw "Added file could change an existing include in $relative. Rebuild and restart the game: $($newPaths[$local])"
                }
                if ($local.StartsWith($work + '\', [StringComparison]::OrdinalIgnoreCase) -and [IO.File]::Exists($local)) { continue }
            }
            # 親のソースのフォルダーと /I で指定したコピー先からも参照される可能性がある。
            $suffix = '/' + ($include -replace '^(?:\.{1,2}/)+', '')
            $rooted = [IO.Path]::GetFullPath([IO.Path]::Combine($work, $include))
            foreach ($file in $Added.Keys) {
                if ($newPaths[$rooted] -eq $file -or ('/' + $file).EndsWith($suffix, [StringComparison]::OrdinalIgnoreCase)) {
                    throw "Added file could change an existing include in $relative. Rebuild and restart the game: $file"
                }
            }
        }
    }
}

$sourceHashes = @{} # コンパイル中に上書きされた古い実装や追加クラスを公開しない。

# 最初はビルド用のコピーを検査し、ビルド後には元のファイルをもう一度検査する。
function Confirm-GameClassFiles([switch] $Snapshot) {
    $currentHash = ''
    if (Test-Path -LiteralPath $selection) {
        $item = Get-Item -LiteralPath $selection -Force
        if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Expected a regular file: $selection" }
        $currentHash = Get-GameFileHash $selection
    }
    if ($currentHash -cne $selectionHash) { throw 'LiveCoding.json changed. Rebuild and restart the game.' }
    $files = @{} # 同じ走査結果で対応するヘッダーと実装を選ぶ。
    foreach ($file in Get-GameClassFiles $source) {
        $relative = $file.FullName.Substring($root.TrimEnd('\').Length + 1).Replace('\', '/')
        $files.Add($relative, $file)
    }
    $added = Get-AdditionalGameFiles $files
    # 起動中の本体が持つ生成関数だけを使う。既存の .cpp に追加・変更された登録も検出する。
    $worldClasses = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    if ($Snapshot -and $info.PSObject.Properties['WorldClasses']) {
        foreach ($entry in $info.WorldClasses) { $worldClasses.Add($entry.Name, $entry) }
    }
    $remaining = $registered.Clone() # 削除された登録ソースを検出する。
    $expected = $headers.Clone() # 本体で使ったヘッダーの削除・内容変更は引き続き拒否する。
    $pending = $sourceHashes.Clone() # ビルド中に消えた追加ファイルを見落とさない。
    foreach ($relative in $files.Keys) {
        $file = $files[$relative]
        if ($remaining.ContainsKey($relative)) { $remaining.Remove($relative) }
        elseif (!$added.ContainsKey($relative) -and !$expected.ContainsKey($relative)) {
            if ($file.Extension -eq '.cpp') { continue }
            # 先に宣言だけを保存した場合、同名の実装が揃えば再起動せずに反映できる。
            if ($automatic -and $file.Extension -in '.h','.hpp','.hxx' -and $relative -notlike 'Source/Application/*') {
                $missing = [IO.Path]::ChangeExtension($relative, '.cpp')
                if (!$files.ContainsKey($missing) -and !$excluded.ContainsKey($missing) -and $missing -ne 'Source/main.cpp') {
                    throw "Save the matching implementation and compile again: $missing"
                }
            }
            throw "Header added. Rebuild and restart the game: $relative"
        }

        $path = $file.FullName
        if ($Snapshot) {
            $path = Join-Path $work $relative
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
            [IO.File]::Copy($file.FullName, $path)
            if ($added.ContainsKey($relative)) { Confirm-AdditionalGameFile $path $relative }
            elseif ($file.Extension -eq '.cpp') {
                $code = Get-LiveGameCode $path
                foreach ($entry in Get-LiveWorldClasses $code $relative) {
                    if (!$worldClasses.ContainsKey($entry.Name) -or $worldClasses[$entry.Name].Parent -cne $entry.Parent -or $worldClasses[$entry.Name].Kind -cne $entry.Kind) {
                        throw "World class changed. Rebuild and restart the game: $relative"
                    }
                    [void]$worldClasses.Remove($entry.Name)
                }
                if ($code -cmatch '\bGX(?:PROPERTY|CLASS|ENUM|STRUCT)\s*\(') { throw "GX declarations require a header: $relative" }
            }
        }
        $hash = Get-GameFileHash $path
        if (!$expected.ContainsKey($relative)) {
            if ($Snapshot) { $sourceHashes.Add($relative, $hash) }
            elseif ($sourceHashes[$relative] -cne $hash) { throw "Source changed during compilation. Compile again: $relative" }
            else { $pending.Remove($relative) }
        }
        else {
            if ($hash -ne $expected[$relative]) {
                throw "Header changed. Rebuild and restart the game: $relative"
            }
            $expected.Remove($relative)
        }
    }
    if ($worldClasses.Count) { throw "World class removed. Rebuild and restart the game: $($worldClasses.Keys -join ', ')" }
    if ($remaining.Count -or $expected.Count) {
        throw "Source or header missing. Rebuild and restart the game: $($remaining.Keys -join ', ') $($expected.Keys -join ', ')"
    }
    if ($pending.Count) { throw "Source removed during compilation. Compile again: $($pending.Keys -join ', ')" }
    if ($Snapshot) { Confirm-HeaderIncludes $added }
}

# 既存の作業場所を再利用しない。実行中のゲームが開いたログはこのフォルダーの外にある。
$work = (New-Item -Path (Join-Path $stage 'Work') -ItemType Directory).FullName
try {
    $objects = (New-Item -Path (Join-Path $work 'obj') -ItemType Directory).FullName
    Confirm-GameClassFiles -Snapshot
    # 本体と同じハッシュのコピーだけを使い、DLL には型登録用の実装を含めない。
    if ($info.PSObject.Properties['ReflectionTypes'] -and $info.ReflectionTypes.Count) {
        $gxInputs = [Collections.Generic.SortedDictionary[string,string]]::new([StringComparer]::Ordinal)
        foreach ($relative in $headers.Keys) {
            $text = [IO.File]::ReadAllText((Join-Path $work $relative))
            if ($text -cmatch '\bGX(?:CLASS|STRUCT|ENUM|PROPERTY)\s*\(') { $gxInputs.Add($relative, $text) }
        }
        Invoke-GXHeaderTool (Join-Path $objects 'GX') $gxInputs $false
    }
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
