# SPDX-License-Identifier: MIT
# C++ のビルドとその動作検査で同じ x64 版の MSBuild を選ぶ。
$ErrorActionPreference = 'Stop'
$locator = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path -LiteralPath $locator -PathType Leaf)
{
    $builder = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1
    if ($builder) { return $builder }
}

# 更新直後など自動検出できないときだけ、呼び出し元が指定した実行ファイルを使う。
$builder = $env:MSBUILD_EXE_PATH
if ($builder -and [IO.Path]::IsPathRooted($builder) -and [IO.Path]::GetFileName($builder) -eq 'MSBuild.exe' -and [IO.File]::Exists($builder))
{
    return $builder
}
throw 'MSBuild with MSVC x64 tools was not found.'
