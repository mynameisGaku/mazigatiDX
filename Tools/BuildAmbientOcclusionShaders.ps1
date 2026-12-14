# SPDX-License-Identifier: MIT
# 環境遮蔽（EngineContent/AmbientOcclusion）の、計算シェーダー（DXIL）と遮蔽の表を作る。
#   - 公式の参照実装（固定したコミット）の HLSL を、DXC で cs_6_7 の DXIL にする（OcclusionPrepass / OcclusionMain / OcclusionFilter）。
#   - 公式の 16 レイ用の表（24x24x16、R16_UINT）を、ハッシュを確かめて、OcclusionTable.bin として置く。
#   - 自分のシェーダー OcclusionExpand.hlsl を、cs_6_0 の DXIL にする。
# 参照実装は同梱しない（MIT。THIRD_PARTY_NOTICES.md を参照）。作ったファイルを、リポジトリへ入れる。
# 使い方:  powershell -ExecutionPolicy Bypass -File Tools\BuildAmbientOcclusionShaders.ps1 [-DxcPath <dxc.exe>] [-Check]
#   -Check: 作り直して、今の DXIL と、書かれている中身（入出力の名前）が同じか確かめる（バイト列は、DXC のバージョンで変わるので比べない）。
param(
    [string]$DxcPath,
    [string]$WorkDirectory = '',
    [switch]$Check
)
$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $projectRoot 'EngineContent/AmbientOcclusion'
$pin = '420b168d88dd6f9276077ba62f3711cac9d7b46c' # 公式 README が v1.0.3 と記すコミット。
$tableHash = 'D1796D1B1596F3681745D109940AD5F3D1B74D12EC2C8E81E0B3A077747E23B5' # 公式 16 レイ表の SHA256。

# DXC: 指定がなければ、Windows SDK の x64 のうち、番号が最も新しいもの。
if (!$DxcPath)
{
    $sdk = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Windows Kits/10/bin'
    $DxcPath = Get-ChildItem -LiteralPath $sdk -Directory | Where-Object Name -match '^\d+\.\d+\.\d+\.\d+$' |
        Sort-Object { [version]$_.Name } -Descending |
        ForEach-Object { Join-Path $_.FullName 'x64/dxc.exe' } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
        Select-Object -First 1
}
if (!$DxcPath)
{
    throw 'DXC was not found. Install the Windows SDK or pass -DxcPath.'
}
$DxcPath = (Resolve-Path -LiteralPath $DxcPath).ProviderPath
& $DxcPath --version | Out-Host
if ($LASTEXITCODE -ne 0)
{
    throw 'Cannot run DXC'
}

# 固定したコミットの HLSL と表だけを取る。
. (Join-Path $PSScriptRoot 'Intermediate.ps1')
$work = if ($WorkDirectory) { [IO.Path]::GetFullPath($WorkDirectory) } else { Get-FrameworkIntermediateDirectory -Root $projectRoot -Name 'Shaders\AmbientOcclusion' }
[void][IO.Directory]::CreateDirectory($work)
$upstream = Join-Path $work 'upstream'
if (!(Test-Path -LiteralPath $upstream))
{
    git clone --quiet --no-checkout --filter=blob:none https://github.com/theagentd/CORTAO.git $upstream
    if ($LASTEXITCODE -ne 0)
    {
        throw 'Cannot clone the reference implementation'
    }
    git -C $upstream sparse-checkout set src tables/occluder
    if ($LASTEXITCODE -ne 0)
    {
        throw 'Cannot select the reference files'
    }
    git -C $upstream -c advice.detachedHead=false checkout --quiet --detach $pin
    if ($LASTEXITCODE -ne 0)
    {
        throw 'Cannot check out the pinned revision'
    }
}
$head = git -C $upstream rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $head -ne $pin)
{
    throw "Use the pinned revision $pin"
}
git -C $upstream diff --quiet HEAD -- src tables/occluder
if ($LASTEXITCODE -ne 0)
{
    throw 'The reference files have local changes'
}
$table = Join-Path $upstream 'tables/occluder/24x24x16x16_R16_UINT.bin'
if ((Get-FileHash -LiteralPath $table).Hash -ne $tableHash)
{
    throw 'The occluder table does not match the expected version'
}

$headers = Join-Path $upstream 'src/shaders'
$reference = Join-Path $headers 'reference/hlsl'
$target = if ($Check)
{
    Join-Path $work 'check'
}
else
{
    $output
}
[void][IO.Directory]::CreateDirectory($target)
$jobs = @(
    @{ Name = 'OcclusionPrepass'; Source = (Join-Path $reference 'CORTAOPrepassReference.hlsl'); Profile = 'cs_6_7'; Options = @('-I', $headers, '-enable-16bit-types') },
    @{ Name = 'OcclusionMain'; Source = (Join-Path $reference 'CORTAOMainPassOcclusionReference.hlsl'); Profile = 'cs_6_7'; Options = @('-I', $headers, '-enable-16bit-types') },
    @{ Name = 'OcclusionFilter'; Source = (Join-Path $reference 'CORTAOFilterPassOcclusionReference.hlsl'); Profile = 'cs_6_7'; Options = @('-I', $headers, '-enable-16bit-types') },
    @{ Name = 'OcclusionExpand'; Source = (Join-Path $output 'OcclusionExpand.hlsl'); Profile = 'cs_6_0'; Options = @() }
)
foreach ($job in $jobs)
{
    $arguments = @('-T', $job.Profile, '-E', 'main') + $job.Options + @('-Fo', (Join-Path $target ($job.Name + '.dxil')), $job.Source)
    & $DxcPath @arguments
    if ($LASTEXITCODE -ne 0)
    {
        throw "DXC failed: $($job.Name)"
    }
}
Copy-Item -LiteralPath $table -Destination (Join-Path $target 'OcclusionTable.bin') -Force
if ($Check)
{
    foreach ($job in $jobs)
    {
        $fresh = Join-Path $target ($job.Name + '.dxil')
        $current = Join-Path $output ($job.Name + '.dxil')
        if (!(Test-Path -LiteralPath $current))
        {
            throw "Missing: $current"
        }
        # 入出力の名前（リソースの束縛）が同じことを、DXC の逆アセンブルで比べる。
        $a = (& $DxcPath -dumpbin $fresh | Select-String -Pattern 'Resource Bindings|^;\s+\w+.*(texture|cbuffer|sampler|UAV)' | ForEach-Object { $_.Line }) -join "`n"
        $b = (& $DxcPath -dumpbin $current | Select-String -Pattern 'Resource Bindings|^;\s+\w+.*(texture|cbuffer|sampler|UAV)' | ForEach-Object { $_.Line }) -join "`n"
        if ($a -ne $b)
        {
            throw "The committed $($job.Name).dxil binds different resources from a fresh build"
        }
    }
    if ((Get-FileHash -LiteralPath (Join-Path $target 'OcclusionTable.bin')).Hash -ne (Get-FileHash -LiteralPath (Join-Path $output 'OcclusionTable.bin')).Hash)
    {
        throw 'OcclusionTable.bin differs from the reference table'
    }
    Write-Host 'AMBIENT OCCLUSION SHADERS PASS'
}
else
{
    Write-Host "Wrote $($jobs.Count) DXIL files and the occluder table to $output"
}
