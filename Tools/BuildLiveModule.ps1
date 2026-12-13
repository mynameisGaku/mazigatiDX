# SPDX-License-Identifier: MIT
# 指定したゲームの LiveCoding 以下だけを、ゲームやエディターが読み込んでいない世代へビルドする。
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
$source = Join-Path $root 'LiveCoding' # 明示的に対象とした C++ のみを集める。
$stagingRoot = [IO.Path]::GetFullPath((Join-Path $root 'Saved\LiveCoding')) # ゲームの配布物とは別の作業領域。
$stage = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\') # 一回のビルド専用の出力先。
if (![IO.Path]::GetDirectoryName($stage).Equals($stagingRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'OutputDirectory must be a generation directory directly under <ProjectRoot>\Saved\LiveCoding.'
}
if (!(Test-Path -LiteralPath $source -PathType Container) -or !(Get-ChildItem -LiteralPath $source -Filter '*.cpp' -File -Recurse | Select-Object -First 1)) {
    throw "No .cpp files found in $source"
}
foreach ($folder in @((Join-Path $root 'Saved'), $stagingRoot, $stage)) {
    if ((Test-Path -LiteralPath $folder) -and ((Get-Item -LiteralPath $folder -Force).LinkType -in 'Junction', 'SymbolicLink')) {
        throw "Refusing a linked build directory: $folder"
    }
}
$target = Join-Path $stage 'ProjectModule.dll' # 成功時だけホストに渡す DLL。
if ((Test-Path -LiteralPath $target) -or (Test-Path -LiteralPath (Join-Path $stage 'obj'))) {
    throw "The live module build directory is already in use: $stage"
}
$locator = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe' # プロジェクトと同じ Visual Studio 検出方法。
$builder = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1 # エディター本体とは別の MSBuild。
if (!$builder) {
    throw 'MSBuild with MSVC x64 tools was not found.'
}

# ログは呼び出し側が受け取る。ホストが先にログを開いていても、中間ファイルのフォルダーは排他的に作る。
[void][IO.Directory]::CreateDirectory($stage)
New-Item -Path (Join-Path $stage 'obj') -ItemType Directory -ErrorAction Stop | Out-Null
$project = Join-Path $PSScriptRoot 'LiveCoding\LiveModule.vcxproj' # 本体やゲームのソリューションをビルドしない。
& $builder $project /nologo /nr:false /m:1 /v:minimal /t:Build /p:Configuration=Release /p:Platform=x64 "/p:LiveSource=$source" "/p:LiveStage=$stage"
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
if (!(Test-Path -LiteralPath $target -PathType Leaf)) {
    throw "Live module output not found: $target"
}
exit 0
