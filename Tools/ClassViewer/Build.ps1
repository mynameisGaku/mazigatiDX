# SPDX-License-Identifier: MIT
# ビューアだけを exe にまとめる。ゲームのソリューションやインストール済みの Python 環境は変更しない。
param([string]$Output = (Join-Path $PSScriptRoot '..\..\Intermediate\Binaries\Tools'), [string]$BuildRoot = (Join-Path $PSScriptRoot '..\..\Intermediate\ClassViewer\Build'))
$ErrorActionPreference = 'Stop'
# Store 版 Python が LocalAppData を別の場所へ転送しないよう、ビルド時の作業場所を Intermediate にまとめる。
$BuildRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BuildRoot)
$Output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
# 実行中のビューアを終了させず、既定の保存先が使用中の場合だけ別の場所へ出力する。
if (!$PSBoundParameters.ContainsKey('Output'))
{
    $current = Join-Path $Output 'ClassViewer.exe'
    if (Test-Path -LiteralPath $current -PathType Leaf)
    {
        try
        {
            $file = [IO.File]::Open($current, 'Open', 'ReadWrite', 'None')
            $file.Dispose()
        }
        catch [IO.IOException]
        {
            if (($_.Exception.HResult -band 0xffff) -ne 32)
            {
                throw
            }
            $Output = Join-Path $Output 'Next'
            Write-Warning "ClassViewer.exe is in use. Building in $Output instead."
        }
    }
}
# 直接スクリプトを呼び出した場合も、利用者の一時フォルダー設定を変更しない。
$previous = @{}
foreach ($name in 'TMP', 'TEMP', 'PIP_CACHE_DIR', 'PYINSTALLER_CONFIG_DIR')
{
    $previous[$name] = [Environment]::GetEnvironmentVariable($name)
}
try
{
    # pip と PyInstaller の作業用ファイルも、このビルドの出力先に置く。
    $env:TMP = $env:TEMP = [IO.Directory]::CreateDirectory((Join-Path $BuildRoot 'Temp')).FullName
    $env:PIP_CACHE_DIR = Join-Path $BuildRoot 'PipCache'
    $env:PYINSTALLER_CONFIG_DIR = Join-Path $BuildRoot 'PyInstaller'
    $python = Join-Path $BuildRoot 'env\Scripts\python.exe'
    if (!(Test-Path -LiteralPath $python))
    {
        & python -m venv (Join-Path $BuildRoot 'env')
        if ($LASTEXITCODE)
        {
            throw 'Python 3.11 x64 is required.'
        }
    }
    & $python -m pip install --disable-pip-version-check --only-binary=:all: 'pyinstaller==6.16.0' 'clang==16.0.6'
    if ($LASTEXITCODE)
    {
        throw 'Could not prepare ClassViewer dependencies.'
    }
    & $python -m PyInstaller --onefile --windowed --name ClassViewer --noconfirm --noupx --distpath $Output --workpath (Join-Path $BuildRoot 'work') --specpath $BuildRoot --add-data "$PSScriptRoot\ui;ui" --add-data "$PSScriptRoot\rules.json;." (Join-Path $PSScriptRoot 'viewer.py')
    if ($LASTEXITCODE)
    {
        throw 'ClassViewer packaging failed.'
    }
    $exe = Join-Path $Output 'ClassViewer.exe'
    if (!(Test-Path -LiteralPath $exe -PathType Leaf))
    {
        throw 'ClassViewer.exe was not generated.'
    }
    Write-Host ('Built: ' + (Resolve-Path -LiteralPath $exe).Path)
}
finally
{
    foreach ($name in $previous.Keys)
    {
        [Environment]::SetEnvironmentVariable($name, $previous[$name])
    }
}
