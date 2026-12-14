# Dear ImGui (docking ブランチのリリースタグ) を固定バージョン・固定ハッシュで取得し、本体とバックエンドを VendorModules/ImGui へ配置する。
# 自前のファイル（imgui_impl_dxlib.hpp / imgui_ja_gryph_ranges.cpp など）は上書きしない。
#
# バージョンを上げるとき: $imguiTag を新しいタグ（例: v1.93.1-docking）にして $archiveHash を空にして実行すると、
# 取得したアーカイブのハッシュが表示されるので、内容を確認したうえで $archiveHash に書き戻す。
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
$imguiTag = 'v1.93.0-docking'
$archiveHash = '302CCB19CF6FF803EBC970B4F96D59C95DD3A32169453AD5C503CAB67C057992'
$destination = Join-Path $projectRoot 'VendorModules\ImGui'
$versionFile = Join-Path $destination 'VERSION.txt'

# 本体（リポジトリ直下）と、使うバックエンド（backends 配下）。imgui_demo.cpp は使わないので入れない。
$coreFiles = @('imgui.h', 'imgui.cpp', 'imgui_internal.h', 'imgui_draw.cpp', 'imgui_tables.cpp', 'imgui_widgets.cpp',
               'imstb_rectpack.h', 'imstb_textedit.h', 'imstb_truetype.h', 'imconfig.h', 'LICENSE.txt')
$backendFiles = @('imgui_impl_win32.h', 'imgui_impl_win32.cpp', 'imgui_impl_dx11.h', 'imgui_impl_dx11.cpp',
                  'imgui_impl_dx9.h', 'imgui_impl_dx9.cpp', 'imgui_impl_dx12.h', 'imgui_impl_dx12.cpp')

# 既存のカスタマイズやリンク先を上書きしない。欠けたファイルだけを同じ版から補充する。
foreach ($directory in (Join-Path $projectRoot 'VendorModules'), $destination)
{
    if ((Test-Path -LiteralPath $directory) -and ((Get-Item -LiteralPath $directory -Force).Attributes -band [IO.FileAttributes]::ReparsePoint))
    {
        throw "Linked install directory: $directory"
    }
}
if (Test-Path -LiteralPath $versionFile)
{
    if (((Get-Item -LiteralPath $versionFile -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) -or [IO.File]::ReadAllText($versionFile).Trim() -ne $imguiTag)
    {
        throw 'VendorModules/ImGui already contains another installation. Preserve it before replacing it.'
    }
}
elseif (@($coreFiles + $backendFiles | Where-Object { Test-Path -LiteralPath (Join-Path $destination $_) }).Count)
{
    throw 'VendorModules/ImGui contains files without version information. Preserve them before installing ImGui.'
}
if (Test-Path -LiteralPath $versionFile)
{
    $missing = @($coreFiles + $backendFiles | Where-Object { -not (Test-Path -LiteralPath (Join-Path $destination $_)) })
    if ($missing.Count -eq 0)
    {
        Write-Host "Dear ImGui $imguiTag is already installed."
        exit 0
    }
}

. (Join-Path $PSScriptRoot '..\Intermediate.ps1')
$staging = New-FrameworkIntermediateWorkspace -Root $projectRoot -Name 'Fetch' -Prefix 'ImGui'
try
{
    $archive = Join-Path $staging 'imgui.zip'
    Invoke-WebRequest -Uri "https://github.com/ocornut/imgui/archive/refs/tags/$imguiTag.zip" -OutFile $archive -UseBasicParsing
    $actualHash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
    if ($archiveHash -eq '')
    {
        Write-Host "Archive SHA256: $actualHash"; throw 'archiveHash is empty. Verify the archive, then set it in this script.'
    }
    if ($actualHash -ne $archiveHash)
    {
        throw "ImGui archive checksum mismatch ($actualHash)."
    }

    Expand-Archive -LiteralPath $archive -DestinationPath (Join-Path $staging 'unpacked')
    $package = Get-ChildItem -LiteralPath (Join-Path $staging 'unpacked') -Directory | Select-Object -First 1
    if ($null -eq $package)
    {
        throw 'ImGui archive is empty.'
    }

    $sources = @{}
    foreach ($name in $coreFiles)
    {
        $sources[$name] = Join-Path $package.FullName $name
    }
    foreach ($name in $backendFiles)
    {
        $sources[$name] = Join-Path $package.FullName ('backends\' + $name)
    }
    foreach ($name in $sources.Keys)
    {
        if (-not (Test-Path -LiteralPath $sources[$name]))
        {
            throw "Missing in archive: $name"
        }
    }

    New-Item -ItemType Directory -Force -Path $destination | Out-Null
    foreach ($name in $sources.Keys)
    {
        $target = Join-Path $destination $name
        if (!(Test-Path -LiteralPath $target)) { [IO.File]::Copy($sources[$name], $target, $false) }
    }
    if (!(Test-Path -LiteralPath $versionFile)) { [IO.File]::WriteAllText($versionFile, $imguiTag + [Environment]::NewLine) }
    Write-Host "Installed Dear ImGui $imguiTag. Run GenerateProjectFiles.bat next."
}
finally
{
    Remove-FrameworkIntermediateWorkspace -Root $projectRoot -Name 'Fetch' -Prefix 'ImGui' -Path $staging
}
