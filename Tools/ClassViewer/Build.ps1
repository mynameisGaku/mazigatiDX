# SPDX-License-Identifier: MIT
# ビューアだけを exe にまとめる。ゲームのソリューションやインストール済みの Python 環境は変更しない。
param([string]$Output = (Join-Path $PSScriptRoot '..\..\Saved\Tools'), [string]$BuildRoot = (Join-Path $env:LOCALAPPDATA 'mazigatiDX\ClassViewerBuild'))
$ErrorActionPreference = 'Stop'
$python = Join-Path $BuildRoot 'env\Scripts\python.exe'
if (!(Test-Path -LiteralPath $python)) {
    & python -m venv (Join-Path $BuildRoot 'env')
    if ($LASTEXITCODE) { throw 'Python 3.11 x64 is required.' }
}
& $python -m pip install --disable-pip-version-check --only-binary=:all: 'pyinstaller==6.16.0' 'clang==16.0.6'
if ($LASTEXITCODE) { throw 'Could not prepare ClassViewer dependencies.' }
& $python -m PyInstaller --onefile --windowed --name ClassViewer --noconfirm --noupx --distpath $Output --workpath (Join-Path $BuildRoot 'work') --specpath $BuildRoot --add-data "$PSScriptRoot\ui;ui" --add-data "$PSScriptRoot\rules.json;." (Join-Path $PSScriptRoot 'viewer.py')
if ($LASTEXITCODE) { throw 'ClassViewer packaging failed.' }
