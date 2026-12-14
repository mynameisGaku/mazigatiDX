# SPDX-License-Identifier: MIT
# 指定したゲームの Source/LiveCoding 以下だけを、ゲームやエディターが読み込んでいない世代へビルドする。
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string] $ProjectRoot,
    [Parameter(Mandatory = $true)][string] $OutputDirectory
)

Set-StrictMode -Version Latest
# 非表示で起動した MSBuild の日本語診断を、専用コンソールと同じ UTF-8 で受け取る。
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath $ProjectRoot -ErrorAction Stop).FullName # 編集中のゲームのルート。
$source = Join-Path $root 'Source\LiveCoding' # 明示的に対象とした C++ のみを集める。
$stagingRoot = [IO.Path]::GetFullPath((Join-Path $root 'Intermediate\LiveCoding')) # ゲームの配布物とは別の作業領域。
$stage = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\') # 一回のビルド専用の出力先。
if (![IO.Path]::GetDirectoryName($stage).Equals($stagingRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'OutputDirectory must be a generation directory directly under <ProjectRoot>\Intermediate\LiveCoding.'
}
if (!(Test-Path -LiteralPath $source -PathType Container) -or !(Get-ChildItem -LiteralPath $source -Filter '*.cpp' -File -Recurse | Select-Object -First 1)) {
    throw "No .cpp files found in $source"
}
foreach ($folder in @((Join-Path $root 'Intermediate'), $stagingRoot, $stage)) {
    if ((Test-Path -LiteralPath $folder) -and ((Get-Item -LiteralPath $folder -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Refusing a linked build directory: $folder"
    }
}
$target = Join-Path $stage 'ProjectModule.dll' # 成功時だけホストに渡す DLL。
if ((Test-Path -LiteralPath $target) -or (Test-Path -LiteralPath (Join-Path $stage 'obj'))) {
    throw "The live module build directory is already in use: $stage"
}
$builder = & (Join-Path $PSScriptRoot 'FindMSBuild.ps1')

# ログは呼び出し側が受け取る。ホストが先にログを開いていても、中間ファイルのフォルダーは排他的に作る。
[void][IO.Directory]::CreateDirectory($stage)
$objects = (New-Item -Path (Join-Path $stage 'obj') -ItemType Directory -ErrorAction Stop).FullName
$project = Join-Path $PSScriptRoot 'LiveCoding\LiveModule.vcxproj' # 本体やゲームのソリューションをビルドしない。
$originalTemp, $originalTmp = $env:TEMP, $env:TMP
try {
    # コンパイラーの一時ファイルもこの世代の中に限定する。
    $env:TEMP = $env:TMP = $objects
    & $builder $project /nologo /nr:false /m:1 /v:minimal /t:Build /p:Configuration=Release /p:Platform=x64 "/p:LiveSource=$source" "/p:LiveStage=$stage"
}
finally {
    $env:TEMP, $env:TMP = $originalTemp, $originalTmp
}
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
if (!(Test-Path -LiteralPath $target -PathType Leaf)) {
    throw "Live module output not found: $target"
}
exit 0
