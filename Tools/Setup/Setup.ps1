# SPDX-License-Identifier: MIT
# 依存ライブラリの選択窓口。取得と配置の判定はそれぞれの Fetch スクリプトに任せる。
param(
    [string]$Dependency = '',
    [string]$Destination = '',
    [string]$ArchivePath = '',
    [string]$Tag = ''
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if (!$Destination)
{
    $Destination = if ($env:MazigatiDxLibDir) { $env:MazigatiDxLibDir } else { 'C:\DxLib' }
}

# 取得処理を一切呼ばず、使い方だけを表示する。
function Show-SetupHelp
{
    Write-Host @'
Setup.bat                                      ライブラリを選択
Setup.bat DxLib [-Destination DIR] [-ArchivePath ZIP]
Setup.bat ImGui | SDL | Jolt [-Tag v5.6.0]     個別に取得
Setup.bat All                                  4 種類を順に取得
Setup.bat Check                                主なファイルの有無を確認
Setup.bat Help                                 使い方を表示
'@
}

if (!$Dependency -and $args.Count -eq 1 -and $args[0] -in @('--help', '-Help', '-?'))
{
    Show-SetupHelp
    exit 0
}
if ($args.Count)
{
    Show-SetupHelp
    exit 2
}

# ダブルクリックした場合だけ番号選択を待つ。コマンドからの実行は入力不要。
$interactive = !$Dependency
if ($interactive)
{
    Write-Host '1  DxLib    2  ImGui    3  SDL    4  Jolt'
    Write-Host '5  すべて   6  配置を確認          0  終了'
    $selection = Read-Host '番号'
    if (!$selection -or $selection -eq '0') { exit 0 }
    if ($selection -notmatch '^[1-6]$') { exit 2 }
    $Dependency = @('DxLib', 'ImGui', 'SDL', 'Jolt', 'All', 'Check')[[int]$selection - 1]
}

try
{
    if ($Dependency -in @('Help', '/?', '--help', '-Help', '-?'))
    {
        Show-SetupHelp
        exit 0
    }
    if ($Dependency -notin @('DxLib', 'ImGui', 'SDL', 'Jolt', 'All', 'Check') -or
        ($Tag -and $Dependency -ne 'Jolt') -or ($ArchivePath -and $Dependency -notin @('DxLib', 'All')) -or
        ($PSBoundParameters.ContainsKey('Destination') -and $Dependency -notin @('DxLib', 'All', 'Check')))
    {
        Show-SetupHelp
        exit 2
    }

    # Check はファイルの有無だけを調べる。通信、展開、書き込みは行わない。
    if ($Dependency -eq 'Check')
    {
        $files = @(
            (Join-Path $Destination 'DxLib.h'),
            (Join-Path $root 'VendorModules\ImGui\imgui.h'),
            (Join-Path $root 'VendorModules\ImGui\imgui_impl_dx12.cpp'),
            (Join-Path $root 'VendorModules\SDL3\include\SDL3\SDL.h'),
            (Join-Path $root 'VendorModules\SDL3\lib\x64\SDL3.dll'),
            (Join-Path $root 'VendorModules\Jolt\Jolt.h')
        )
        $result = 0
        foreach ($file in $files)
        {
            if (Test-Path -LiteralPath $file -PathType Leaf)
            {
                Write-Host "[OK] $file"
            }
            else
            {
                Write-Host "[Missing] $file"
                $result = 1
            }
        }
        exit $result
    }

    # 通常のセットアップではリポジトリ同梱の Jolt と同じ版を使う。
    $joltTag = if ($Tag) { $Tag } else { 'v5.6.0' }
    $targets = if ($Dependency -eq 'All') { 'DxLib', 'ImGui', 'SDL', 'Jolt' } else { $Dependency }
    foreach ($name in $targets)
    {
        $options = @{}
        if ($name -eq 'DxLib')
        {
            $options.Destination = $Destination
            $options.ArchivePath = $ArchivePath
        }
        if ($name -eq 'Jolt')
        {
            $options.Tag = $joltTag
            $vendor = Join-Path $root 'VendorModules\Jolt'
            $versionFile = Join-Path $vendor 'VERSION.txt'
            if (!$Tag -and (Test-Path -LiteralPath $vendor) -and (!(Test-Path -LiteralPath $versionFile -PathType Leaf) -or [IO.File]::ReadAllText($versionFile).Trim() -ne $joltTag))
            {
                throw "別の Jolt が存在します。変更を退避してから Setup.bat Jolt -Tag $joltTag を指定してください。"
            }
        }
        & (Join-Path $PSScriptRoot "Fetch$name.ps1") @options
        if (!$?) { exit 1 }
    }
}
finally
{
    if ($interactive -and ![Console]::IsInputRedirected)
    {
        [void](Read-Host 'Enter で終了')
    }
}
