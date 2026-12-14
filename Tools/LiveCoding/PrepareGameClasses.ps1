# SPDX-License-Identifier: MIT
# 登録したゲームクラスのソースとヘッダーの版を控え、コンパイル後に本体から公開する関数を選ぶ。
[CmdletBinding(DefaultParameterSetName = 'Collect')]
param(
    [Parameter(Mandatory)][string] $Directory,
    [Parameter(Mandatory, ParameterSetName = 'Collect')][string] $ProjectRoot,
    [Parameter(Mandatory, ParameterSetName = 'Collect')][string] $FrameworkRoot,
    [Parameter(Mandatory, ParameterSetName = 'Collect')][string] $Configuration,
    [Parameter(Mandatory, ParameterSetName = 'Export')][string] $DumpBin
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$utf8 = [Text.UTF8Encoding]::new($false) # 日本語を含むソース名も読み書きできるようにする。

# 登録や公開内容が同じなら、出力の更新時刻を変えずに増分リンクを保つ。
function Write-LiveFile([string] $Name, [string] $Content, [Text.Encoding] $Encoding = $utf8) {
    $path = Join-Path $Directory $Name
    if (!(Test-Path -LiteralPath $path) -or [IO.File]::ReadAllText($path) -cne $Content) {
        [IO.File]::WriteAllText($path, $Content, $Encoding)
    }
}

if ($PSCmdlet.ParameterSetName -eq 'Export') {
    # notype () は関数。データは実行中のエンジンだけに限定し、CRT や削除用デストラクターは共有しない。
    $symbols = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    $defined = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal) # DLL に含める関数。
    foreach ($object in [IO.File]::ReadAllLines((Join-Path $Directory 'Objects.txt'))) {
        $lines = & $DumpBin /nologo /symbols $object
        if ($LASTEXITCODE -ne 0) { throw "Cannot read symbols in $object" }
        # /GL 形式ではシンボル表を読めない。外部関数を呼ばないクラスの表とは区別する。
        if ($lines -notcontains 'COFF SYMBOL TABLE') { throw "Cannot read the COFF symbol table. Check /GL- for $object" }
        foreach ($line in $lines) {
            # MSVC x64 の CEngine::RunningEngine。DLL はこのポインターを経由して本体のサービスを借りる。
            if ($line -cmatch '\bUNDEF\s+notype\s+External\s+\|\s+(\?RunningEngine@CEngine@@0PEAV1@EA)\s') {
                [void]$symbols.Add($Matches[1] + ' DATA')
                continue
            }
            # MSVC の名前で通常の関数、構築・破棄、演算子（FString の /= など）を拾う。
            # new、delete、コンパイラが加える削除用関数は公開しない。
            if ($line -cmatch '\b(UNDEF|SECT[0-9A-F]+)\s+notype\s+\(\)\s+External\s+\|\s+(\?(?:[a-zA-Z_]|\?(?:[014-9A-Z]|_[0-6]))\S+)') {
                $symbol = $Matches[2]
                if ($Matches[1] -ne 'UNDEF') {
                    [void]$defined.Add($symbol)
                }
                elseif ($symbol -cnotmatch '@std@@|@__crt|@__acrt|@_Crt') {
                    [void]$symbols.Add($symbol)
                }
            }
        }
    }
    # 別の登録ソースが定義する関数を公開すると、定義を削除した際に本体の旧版でリンクできてしまう。
    $symbols.ExceptWith($defined)
    # DLL 内で展開される配列と文字列の操作も、本体と同じ確保元を使う。
    foreach ($name in 'MazigatiHostMalloc', 'MazigatiHostRealloc', 'MazigatiHostFree') {
        [void]$symbols.Add($name)
    }
    Write-LiveFile 'Host.def' ("EXPORTS" + [Environment]::NewLine + ($symbols -join [Environment]::NewLine) + [Environment]::NewLine)
    return
}

# 配列の各項目は Source 以下の相対パス。末尾の / でフォルダーとファイルを区別する。
function Get-SourceRules([object] $Entries, [string] $Name) {
    if ($Entries -isnot [array]) { throw "LiveCoding.json: $Name must be an array." }
    foreach ($entry in $Entries) {
        if ($entry -isnot [string]) { throw "LiveCoding.json: expected a path in $Name." }
        $rule = $entry.Replace('\','/')
        if ($rule -notmatch '^Source/' -or $rule -match '(^|/)\.{1,2}(/|$)|//|[:*?"<>|\x00-\x1F]' -or $rule -notmatch '(/|\.cpp)$' -or $rule -match '^Source/SelfTest/') {
            throw "LiveCoding.json: use Source/Folder/ or Source/Folder/File.cpp in $Name. Invalid path: $entry"
        }
        $rule
    }
}

# 実際のビルド対象と比較するだけで、設定からファイルを列挙したり開いたりしない。
function Test-SourceRule([string] $Relative, [string[]] $Rules) {
    foreach ($rule in $Rules) {
        if ($rule.EndsWith('/')) {
            if ($Relative.StartsWith($rule, [StringComparison]::OrdinalIgnoreCase)) { return $true }
        }
        elseif ($Relative.Equals($rule, [StringComparison]::OrdinalIgnoreCase)) { return $true }
    }
    return $false
}

. (Join-Path $PSScriptRoot 'WorldClasses.ps1')
. (Join-Path $PSScriptRoot '..\Reflection\GXHeaderTool.ps1')
$gxInputs = [Collections.Generic.SortedDictionary[string,string]]::new([StringComparer]::Ordinal) # ハッシュを求めたゲームのヘッダーだけを解析する。
$root = (Get-Item -LiteralPath $ProjectRoot).FullName.TrimEnd('\') + '\'
$source = Join-Path $root 'Source'
$settings = Join-Path $root 'LiveCoding.json' # ゲームごとに任意で置く。配布用の Config には含めない。
$selectionHash = '' # 本体ビルド後に設定が変わったら DLL の更新を保留する。
$automatic = !(Test-Path -LiteralPath $settings) # 設定がなければ MSBuild が今回コンパイルするゲームの実装を使う。
$include = @()
$exclude = @()
if (!$automatic) {
    $item = Get-Item -LiteralPath $settings -Force
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Expected a regular file: $settings" }
    $bytes = [IO.File]::ReadAllBytes($settings) # 署名と解析に同じ内容を使う。
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { $selectionHash = [BitConverter]::ToString($algorithm.ComputeHash($bytes)).Replace('-', '') }
    finally { $algorithm.Dispose() }
    $config = ConvertFrom-Json -InputObject ($utf8.GetString($bytes).TrimStart([char]0xFEFF))
    if ($config -isnot [PSCustomObject] -or !$config.PSObject.Properties['Include']) { throw 'LiveCoding.json requires an Include array.' }
    foreach ($key in $config.PSObject.Properties.Name) {
        if ($key -notin 'Include','Exclude') { throw "Unknown LiveCoding.json setting: $key" }
    }
    $include = @(Get-SourceRules $config.Include 'Include')
    if ($config.PSObject.Properties['Exclude']) { $exclude = @(Get-SourceRules $config.Exclude 'Exclude') }
}
$sources = [Collections.Generic.List[string]]::new() # ビルドに参加しているファイルだけが候補。
$worldClasses = [Collections.Generic.SortedDictionary[string,object]]::new([StringComparer]::Ordinal) # 登録順や表示言語にかかわらず型名順に公開する。
$owner = '' # 監視一覧を一度だけ組み込む登録クラスの実装ファイル。
$selected = [Collections.Generic.List[string]]::new() # 自分で登録していない通常のゲームソース。
$excludedSources = [Collections.Generic.SortedSet[string]]::new([StringComparer]::OrdinalIgnoreCase) # 未登録の既存ファイルと、構成ごとに外した実装。
$objects = [Collections.Generic.List[string]]::new() # 対応するオブジェクトファイル。
foreach ($inputLine in [IO.File]::ReadAllLines((Join-Path $Directory 'Inputs.txt'))) {
    $path, $output, $excluded = $inputLine.Split('|')
    $path = [IO.Path]::GetFullPath($path)
    if (!$path.StartsWith($source + '\', [StringComparison]::OrdinalIgnoreCase)) { continue }
    $relative = $path.Substring($root.Length).Replace('\','/')
    if ($relative -like 'Source/SelfTest/*' -or $relative -like 'Source/LiveCoding/*' -or $relative -notlike '*.cpp') { continue }
    if ($excluded -eq 'true' -or ![IO.File]::Exists($path)) {
        [void]$excludedSources.Add($relative)
        continue
    }
    # コメントと文字列を除き、行頭から始まる登録だけを対象とする。
    $code = Get-LiveGameCode $path
    if ($code -cmatch '\bGX(?:PROPERTY|CLASS|ENUM|STRUCT)\s*\(') { throw "GX declarations require a header: $relative" }
    $entries = @(Get-LiveWorldClasses $code $relative)
    foreach ($entry in $entries) {
        if ($worldClasses.ContainsKey($entry.Name)) { throw "Duplicate world class '$($entry.Name)' in $relative" }
        $worldClasses.Add($entry.Name, $entry)
    }
    if ($entries.Count -or $code -cmatch '(?m)^[ \t]*REGISTER_LIVE_GAME_CLASS[ \t]*\([ \t]*[a-zA-Z_]\w*(?:::\w+)*[ \t]*\)[ \t]*;?[ \t]*\r?$') {
        if (!$owner) { $owner = $path }
    }
    elseif ($code -cnotmatch '(?m)^[ \t]*REGISTER_LIVE_GAME_SOURCE[ \t]*\([ \t]*\)[ \t]*;?[ \t]*\r?$') {
        if ($automatic) {
            # プロセスの入口や起動時の登録を DLL ごとに繰り返さない。本体に関数のアドレスが残るのを防ぐ。
            if ($relative -match '^Source/(Application/|main\.cpp$)') { continue }
            if ($code -cmatch '\b(?:w?main|w?WinMain|DllMain|REGISTER_SUBSYSTEM|NStartupHook\s*::\s*Add)\s*\(') { continue }
            # 未登録の物体の生成・破棄は本体だけで行う。物理などの所有者まで DLL に複製しない。
            if ($code -cmatch '::\s*(?:OnSpawn|OnDestroy|OnEnter|OnExit)\s*\(') { continue }
        }
        elseif (!(Test-SourceRule $relative $include) -or (Test-SourceRule $relative $exclude)) { continue }
        $selected.Add($relative)
    }
    $sources.Add($path)
    if (!$output) { throw "Missing ObjectFileName for $relative" }
    if (![IO.Path]::IsPathRooted($output)) { $output = Join-Path $root $output }
    if ($output.EndsWith('\') -or $output.EndsWith('/')) { $output = Join-Path $output ([IO.Path]::GetFileNameWithoutExtension($path) + '.obj') }
    $objects.Add([IO.Path]::GetFullPath($output))
}
if (!$owner) {
    Write-LiveFile 'Sources.txt' ''
    Write-LiveFile 'WatchOwner.txt' ''
    return
}
Write-LiveFile 'Sources.txt' ($sources -join [Environment]::NewLine)
Write-LiveFile 'Objects.txt' ($objects -join [Environment]::NewLine)

# コンパイル前のヘッダーの内容を記録する。別管理の自己検査ディレクトリには入らない。
$headers = [ordered]@{}
$directories = [Collections.Generic.Stack[string]]::new()
$directories.Push($source)
while ($directories.Count) {
    foreach ($item in Get-ChildItem -LiteralPath $directories.Pop() -Force) {
        if ($item.PSIsContainer) {
            if ($item.FullName -notin "$source\SelfTest","$source\LiveCoding" -and !$item.LinkType) { $directories.Push($item.FullName) }
        } elseif ($automatic -and $item.Extension -eq '.cpp') {
            [void]$excludedSources.Add($item.FullName.Substring($root.Length).Replace('\','/'))
        } elseif ($item.Extension -in '.h','.hpp','.inl','.hxx') {
            $relative = $item.FullName.Substring($root.Length).Replace('\','/')
            $algorithm = [Security.Cryptography.SHA256]::Create()
            $bytes = [IO.File]::ReadAllBytes($item.FullName) # 署名を取った内容と同じ宣言を使う。
            try { $headers[$relative] = [BitConverter]::ToString($algorithm.ComputeHash($bytes)).Replace('-', '') }
            finally { $algorithm.Dispose() }
            $text = $utf8.GetString($bytes).TrimStart([char]0xFEFF)
            if ($text -cmatch '\bGX(?:CLASS|STRUCT|ENUM|PROPERTY)\s*\(') { $gxInputs.Add($relative, $text) }
        }
    }
}
$relativeSources = @($sources | ForEach-Object { $_.Substring($root.Length).Replace('\','/') })
foreach ($relative in $relativeSources) { [void]$excludedSources.Remove($relative) }

# 監視側と DLL の両方に同じ除外一覧を渡す。空の一覧でも自動選択の有無を区別する。
if ($automatic -or $selected.Count) {
    $lines = [Collections.Generic.List[string]]::new()
    $lines.Add('// SPDX-License-Identifier: MIT')
    $lines.Add('#pragma once')
    $lines.Add('#include "Library/Framework/LiveCoding/LiveGameSource.h"')
    $lines.Add('// このゲームのビルド対象から選んだ保存監視用のファイル。')
    for ($i = 0; $i -lt $selected.Count; ++$i) {
        $lines.Add(('static const FLiveGameSource GSelectedLiveSource{0}( "{1}" );' -f $i, $selected[$i]))
    }
    if ($automatic) {
        $names = @($excludedSources | ForEach-Object { '"' + $_.Substring('Source/'.Length) + '"' }) + 'nullptr'
        $lines.Add('// 本体をビルドした時点で対象外だった実装は、新しく保存しても取り込まない。')
        $lines.Add(('static const char* const GExcludedLiveSources[] = {{ {0} }};' -f ($names -join ', ')))
        $lines.Add('static const bool GWatchNewLiveSources = FLiveGameSource::WatchNewSources( GExcludedLiveSources );')
    }
    Write-LiveFile 'WatchSources.h' (($lines -join [Environment]::NewLine) + [Environment]::NewLine) ([Text.UTF8Encoding]::new($true))
    Write-LiveFile 'WatchOwner.txt' $owner
}
else {
    Write-LiveFile 'WatchOwner.txt' ''
}
$gxDirectory = Join-Path $Directory 'GX'
$originalTemp, $originalTmp = $env:TEMP, $env:TMP
try {
    # ヘッダー解析ツールの C# コンパイル時に作る一時ファイルも、この構成の中間フォルダーに置く。
    $env:TEMP = $env:TMP = [IO.Path]::GetFullPath($Directory)
    $gxTypes = @(Invoke-GXHeaderTool $gxDirectory $gxInputs $true)
}
finally {
    $env:TEMP, $env:TMP = $originalTemp, $originalTmp
}
$gxSource = if ($gxTypes.Count) { Join-Path $gxDirectory 'GXReflection.generated.cpp' } else { '' }
Write-LiveFile 'GXSource.txt' $gxSource
Add-GXClassProperties $gxTypes $worldClasses
$manifest = [ordered]@{
    Configuration = $Configuration
    SourceSelectionHash = $selectionHash
    Sources = $relativeSources
    WorldClasses = @($worldClasses.Values)
    ReflectionTypes = $gxTypes
    Headers = $headers
    FrameworkRoot = (Get-Item -LiteralPath $FrameworkRoot).FullName
    ProjectRoot = $root.TrimEnd('\')
}
if ($automatic) { $manifest['ExcludedSources'] = @($excludedSources) }
Write-LiveFile 'Host.json' ($manifest | ConvertTo-Json -Depth 12)
