# SPDX-License-Identifier: MIT
# Jolt の取得用。直接実行時にタグを省くと最新リリースを選ぶ。
param([string]$Tag = '')

$ErrorActionPreference = 'Stop'
$ProgressPreference    = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$root    = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$repo    = 'jrouwe/JoltPhysics'
$destDir = Join-Path $root 'VendorModules\Jolt'
$headers = @{ 'User-Agent' = 'FetchJolt' }

# ---- Resolve release ----
if ([string]::IsNullOrWhiteSpace($tag)) {
    Write-Host 'Resolving latest release...'
    $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/releases/latest" -Headers $headers
    $tag = $release.tag_name
}
Write-Host "  Tag : $tag"
Write-Host ''

# 同じ版を使っている場合にローカルの編集を消さない。
$versionFile = Join-Path $destDir 'VERSION.txt'
if ((Test-Path -LiteralPath $versionFile -PathType Leaf) -and [IO.File]::ReadAllText($versionFile).Trim() -eq $Tag -and (Test-Path -LiteralPath (Join-Path $destDir 'Jolt.h') -PathType Leaf))
{
    Write-Host "Jolt Physics $Tag is already installed."
    exit 0
}

# ---- Download ----
. (Join-Path $root 'Tools\Intermediate.ps1')
$tempDir = New-FrameworkIntermediateWorkspace -Root $root -Name 'Fetch' -Prefix 'Jolt'
try {
    $zipPath = Join-Path $tempDir 'jolt.zip'
    $zipUrl  = "https://github.com/$repo/archive/refs/tags/$tag.zip"
    Write-Host "Downloading $zipUrl ..."
    Invoke-WebRequest -Uri $zipUrl -OutFile $zipPath -Headers $headers -UseBasicParsing
    Write-Host '  OK' -ForegroundColor Green

    # ---- Extract ----
    Write-Host 'Extracting...'
    $extractDir = Join-Path $tempDir 'src'
    Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir -Force
    $repoDir = Get-ChildItem -LiteralPath $extractDir -Directory | Select-Object -First 1
    $srcJolt = Join-Path $repoDir.FullName 'Jolt'
    if (-not (Test-Path (Join-Path $srcJolt 'Jolt.h'))) {
        Write-Error "Jolt/Jolt.h not found in archive: $zipUrl"
        exit 1
    }
    Write-Host '  OK' -ForegroundColor Green

    # ---- Install ----
    # VendorModules/Jolt = リポジトリの Jolt/ ディレクトリ
    # (インクルードパス $(SolutionDir)VendorModules により <Jolt/Jolt.h> で参照できる)
    Write-Host "Installing to $destDir ..."
    $vendor = [IO.Directory]::CreateDirectory((Join-Path $root 'VendorModules'))
    if ($vendor.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked vendor directory: $vendor" }
    if (Test-Path -LiteralPath $destDir) {
        $current = Get-Item -LiteralPath $destDir -Force
        if ($current.Parent.FullName -ne $vendor.FullName -or $current.Name -ne 'Jolt' -or ($current.Attributes -band [IO.FileAttributes]::ReparsePoint) -or !(Test-Path -LiteralPath (Join-Path $destDir 'Jolt.h') -PathType Leaf)) {
            throw "Unexpected Jolt installation: $destDir"
        }
        Assert-FrameworkDirectoryTree -Path $current.FullName
        Remove-Item -LiteralPath $current.FullName -Recurse -Force
    }
    Copy-Item -LiteralPath $srcJolt -Destination $destDir -Recurse
    Copy-Item -LiteralPath (Join-Path $repoDir.FullName 'LICENSE') -Destination (Join-Path $destDir 'LICENSE') -ErrorAction SilentlyContinue
    [IO.File]::WriteAllText((Join-Path $destDir 'VERSION.txt'), "$tag`r`n")
    Write-Host '  OK' -ForegroundColor Green
}
finally {
    Remove-FrameworkIntermediateWorkspace -Root $root -Name 'Fetch' -Prefix 'Jolt' -Path $tempDir
}

Write-Host ''
Write-Host '============================================' -ForegroundColor Cyan
Write-Host "  Jolt Physics $tag installed!" -ForegroundColor Cyan
Write-Host '============================================' -ForegroundColor Cyan
Write-Host 'Next: run GenerateProjectFiles.bat to add Jolt sources to the project.'
