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
function Write-LiveFile([string] $Name, [string] $Content) {
    $path = Join-Path $Directory $Name
    if (!(Test-Path -LiteralPath $path) -or [IO.File]::ReadAllText($path) -cne $Content) {
        [IO.File]::WriteAllText($path, $Content, $utf8)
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

$root = (Get-Item -LiteralPath $ProjectRoot).FullName.TrimEnd('\') + '\'
$source = Join-Path $root 'Source'
$sources = [Collections.Generic.List[string]]::new() # ビルドに参加しているファイルだけが候補。
$hasClass = $false # 補助ソースだけでは実行時の差し替え先がない。
$objects = [Collections.Generic.List[string]]::new() # 対応するオブジェクトファイル。
foreach ($inputLine in [IO.File]::ReadAllLines((Join-Path $Directory 'Inputs.txt'))) {
    $path, $output, $excluded = $inputLine.Split('|')
    $path = [IO.Path]::GetFullPath($path)
    if ($excluded -eq 'true' -or !$path.StartsWith($source + '\', [StringComparison]::OrdinalIgnoreCase)) { continue }
    $relative = $path.Substring($root.Length).Replace('\','/')
    if ($relative -like 'Source/SelfTest/*' -or $relative -notlike '*.cpp' -or ![IO.File]::Exists($path)) { continue }
    # コメントと文字列を除き、行頭から始まる登録だけを対象とする。
    $code = [regex]::Replace([IO.File]::ReadAllText($path), '(?s:/\*.*?\*/)|//[^\r\n]*|"(?:\\.|[^"\\])*"', ' ')
    if ($code -cmatch '(?m)^[ \t]*REGISTER_LIVE_GAME_CLASS[ \t]*\([ \t]*[a-zA-Z_]\w*(?:::\w+)*[ \t]*\)[ \t]*;?[ \t]*\r?$') {
        $hasClass = $true
    }
    elseif ($code -cnotmatch '(?m)^[ \t]*REGISTER_LIVE_GAME_SOURCE[ \t]*\([ \t]*\)[ \t]*;?[ \t]*\r?$') {
        continue
    }
    $sources.Add($path)
    if (!$output) { throw "Missing ObjectFileName for $relative" }
    if (![IO.Path]::IsPathRooted($output)) { $output = Join-Path $root $output }
    if ($output.EndsWith('\') -or $output.EndsWith('/')) { $output = Join-Path $output ([IO.Path]::GetFileNameWithoutExtension($path) + '.obj') }
    $objects.Add([IO.Path]::GetFullPath($output))
}
if (!$hasClass) { $sources.Clear() }
Write-LiveFile 'Sources.txt' ($sources -join [Environment]::NewLine)
if (!$sources.Count) { return }
Write-LiveFile 'Objects.txt' ($objects -join [Environment]::NewLine)

# コンパイル前のヘッダーの内容を記録する。別管理の自己検査ディレクトリには入らない。
$headers = [ordered]@{}
$directories = [Collections.Generic.Stack[string]]::new()
$directories.Push($source)
while ($directories.Count) {
    foreach ($item in Get-ChildItem -LiteralPath $directories.Pop() -Force) {
        if ($item.PSIsContainer) {
            if ($item.FullName -ne "$source\SelfTest" -and !$item.LinkType) { $directories.Push($item.FullName) }
        } elseif ($item.Extension -in '.h','.hpp','.inl','.hxx') {
            $relative = $item.FullName.Substring($root.Length).Replace('\','/')
            $algorithm = [Security.Cryptography.SHA256]::Create()
            $stream = $item.OpenRead()
            try { $headers[$relative] = [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '') }
            finally { $stream.Dispose(); $algorithm.Dispose() }
        }
    }
}
$manifest = [ordered]@{
    Configuration = $Configuration
    Sources = @($sources | ForEach-Object { $_.Substring($root.Length).Replace('\','/') })
    Headers = $headers
    FrameworkRoot = (Get-Item -LiteralPath $FrameworkRoot).FullName
    ProjectRoot = $root.TrimEnd('\')
}
Write-LiveFile 'Host.json' ($manifest | ConvertTo-Json -Depth 4)
