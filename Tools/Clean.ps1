# SPDX-License-Identifier: MIT
# Clean.bat から実行する。既定の all は temp、build、checks のすべて。
# build は .vs、Intermediate、旧ビルド出力と *.vcxproj.user を含む。IDE とアプリを閉じてから実行する。
# Saved 内の履歴、設定、保存データ、撮影画像は残す。保存データと画像には個別の削除オプションがある。
param(
    [ValidateSet('temp', 'build', 'checks', 'all')][string]$Level = 'all',
    [switch]$Screenshots,
    [switch]$SaveGames,
    [switch]$DryRun,
    [switch]$Yes,
    [string]$Root = ''
)
$ErrorActionPreference = 'Stop'
if (-not $Root)
{
    $Root = Split-Path -Parent $PSScriptRoot
}
$Root = (Resolve-Path -LiteralPath $Root).Path.TrimEnd('\')

# 削除対象までの各親を調べ、プロジェクト外を指すリンクには入らない。
function Assert-CleanPath([string]$Directory) {
    $folder = [IO.DirectoryInfo]::new($Directory)
    while ($folder)
    {
        if ($folder.Exists -and ($folder.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Linked parent: $folder" }
        $folder = $folder.Parent
    }
}
if ($Level -eq 'checks' -and ($Screenshots -or $SaveGames))
{
    Write-Host 'The checks level cannot be combined with --screenshots or --savegames.'
    exit 2
}
try
{
    Assert-CleanPath $Root
    foreach ($name in 'Intermediate', 'Saved')
    {
        Assert-CleanPath (Join-Path $Root $name)
    }
}
catch { Write-Host $_.Exception.Message; exit 2 }
if (!(Test-Path -LiteralPath (Join-Path $Root 'Library') -PathType Container) -or !(Test-Path -LiteralPath (Join-Path $Root 'project.sln') -PathType Leaf))
{
    Write-Host "This does not look like the framework folder (no Library folder or project.sln): $Root"
    exit 2
}

# PowerShell 5.1 の再帰列挙はリンクをたどる場合がある。自分で階層を下り、リンクを見つけたら -1 を返す。
function Get-CleanSize([IO.FileSystemInfo]$Item)
{
    if ($Item.Attributes -band [IO.FileAttributes]::ReparsePoint) { return -1 }
    if ($Item -is [IO.FileInfo]) { return $Item.Length }
    $sum = 0
    $pending = [Collections.Generic.Stack[IO.DirectoryInfo]]::new()
    $pending.Push($Item)
    while ($pending.Count)
    {
        $directory = $pending.Pop()
        if ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) { return -1 }
        foreach ($child in $directory.EnumerateFileSystemInfos())
        {
            if ($child.Attributes -band [IO.FileAttributes]::ReparsePoint) { return -1 }
            if ($child -is [IO.DirectoryInfo]) { $pending.Push($child) }
            else { $sum += $child.Length }
        }
    }
    return $sum
}

# 削除予定をルートからの相対パスで保持する。リンクのある階層は安全な兄弟だけを個別に選ぶ。
$found = [Collections.Generic.List[object]]::new()
function Add-Target([string]$Relative, [string]$Why, [switch]$File)
{
    $path = [IO.Path]::GetFullPath((Join-Path $Root $Relative))
    if (!$path.StartsWith($Root + '\', [StringComparison]::OrdinalIgnoreCase)) { throw "Unexpected path: $path" }
    try { Assert-CleanPath ([IO.Path]::GetDirectoryName($path)) }
    catch { Write-Host "Skipped $Relative ($($_.Exception.Message))"; return }
    $item = if ($File) { [IO.FileInfo]::new($path) } else { [IO.DirectoryInfo]::new($path) }
    if (!$item.Exists) { return }
    if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { Write-Host "Skipped link: $Relative"; return }
    $size = Get-CleanSize $item
    if ($size -lt 0)
    {
        foreach ($child in $item.EnumerateFileSystemInfos())
        {
            Add-Target (Join-Path $Relative $child.Name) $Why -File:($child -is [IO.FileInfo])
        }
        return
    }
    $found.Add([pscustomobject]@{ Full = $path; Display = $Relative; File = [bool]$File; Size = $size; Why = $Why })
}

# 名前で絞る出力も、親が別の場所を指していれば列挙しない。
function Get-LocalItems([string]$Relative)
{
    $path = Join-Path $Root $Relative
    try { Assert-CleanPath $path }
    catch { Write-Host "Skipped $Relative ($($_.Exception.Message))"; return }
    if (Test-Path -LiteralPath $path -PathType Container)
    {
        Get-ChildItem -LiteralPath $path -Force | Where-Object { !($_.Attributes -band [IO.FileAttributes]::ReparsePoint) }
    }
}

$temp = $Level -in 'temp', 'all'
$build = $Level -in 'build', 'all'
$checks = $Level -in 'checks', 'all'
foreach ($app in '', 'Editor\', 'Samples\')
{
    if ($temp)
    {
        foreach ($folder in 'Logs', 'Crashes', 'Profiler') { Add-Target ($app + 'Saved\' + $folder) 'runtime output' }
    }
    if ($Screenshots) { Add-Target ($app + 'Saved\Screenshots') 'screenshots' }
    if ($SaveGames) { Add-Target ($app + 'Saved\SaveGames') 'SAVE DATA' }
    if ($build)
    {
        foreach ($folder in '.vs', 'Intermediate', 'x64') { Add-Target ($app + $folder) 'build output' }
        foreach ($folder in 'LiveCoding', 'LiveClasses')
        {
            $legacy = $app + 'Saved\' + $folder
            foreach ($entry in Get-LocalItems $legacy)
            {
                if ($entry.PSIsContainer -and $entry.Name -match '^[0-9]+$') { Add-Target (Join-Path $legacy $entry.Name) 'legacy live generation' }
            }
        }
    }
    elseif ($temp)
    {
        # build が指定されたときは Intermediate 全体で一度だけ扱う。
        foreach ($folder in 'Pending', 'ModelImport')
        {
            $directory = $app + 'Intermediate\' + $folder
            $pattern = if ($folder -eq 'Pending') { '^\d{1,19}_[0-3]\.tmp$' } else { '^\d{1,19}_.+\.import\.tmp\.x$' }
            foreach ($entry in Get-LocalItems $directory)
            {
                if (!$entry.PSIsContainer -and $entry.Name -match $pattern) { Add-Target (Join-Path $directory $entry.Name) 'temporary file' -File }
            }
        }
    }
}

if ($temp) { Add-Target 'Temp' 'legacy temporary files' }
if ($Level -eq 'temp')
{
    foreach ($entry in Get-LocalItems 'Intermediate\SelfTest')
    {
        if ($entry.PSIsContainer -and $entry.Name -cmatch '^(AssetSelfTest_\d+|[AW][0-9a-f]{1,8}_[0-9a-f]{1,16})$')
        {
            Add-Target (Join-Path 'Intermediate\SelfTest' $entry.Name) 'test scratch'
        }
        elseif (!$entry.PSIsContainer -and $entry.Name -cmatch '^E[0-9a-f]{1,8}_[0-9a-f]{1,16}\.mqo$')
        {
            Add-Target (Join-Path 'Intermediate\SelfTest' $entry.Name) 'test scratch' -File
        }
    }
}
$legacyBuild = @('project', 'mazigatiDX', 'Editor\Editor', 'Samples\Samples', 'Saved\ClassViewerBuild')
if ($build)
{
    foreach ($directory in $legacyBuild) { Add-Target $directory 'legacy build output' }
}
if ($checks)
{
    if (!$build)
    {
        Add-Target 'Intermediate\Checks' 'verification logs'
        Add-Target 'Intermediate\SelfTest' 'verification outputs'
    }
    # 旧 Saved では検査が生成した既知のフォルダーだけを選ぶ。利用者の保存名にワイルドカードを適用しない。
    $checkFolders = @(
        'BufferGeometryContract', 'CaptureContract', 'CaptureTargetContract', 'CaptureTests',
        'ComputeBufferLayoutsContract', 'ComputeContract', 'ComputeTextureContract',
        'DeferredContract', 'DeferredMutation', 'DeviceLifecycle', 'DX12Capture', 'DX12DeviceIsolation',
        'DX12Windows', 'EngineShaderSourceTests', 'ForwardMeshContract', 'GeometryOcclusionContract',
        'GeometryPipelineContract', 'GraphicsPipelineContract', 'HdrTextureCopyContract', 'ImGuiFrameLifecycle',
        'LightCullingContract', 'LightCullingMutation', 'MaterialEffectContract', 'MathAuditContract',
        'ModelRigContract', 'NativeGameContract', 'NativeMathContract', 'PhotometryContract',
        'RenderArchitecture', 'RenderBufferContract', 'RenderTargetContract', 'RenderThreadContract',
        'SceneDrawOrderContract', 'SceneDrawOrderMutation', 'SceneDrawSnapshotContract',
        'SceneDrawSnapshotMutation', 'SceneShaderCommandMutation', 'ShaderMeshCacheContract',
        'TextureMipsContract', 'TextureMipsMutation', 'ThreadExecutionContract', 'TimestampContract',
        'UploadResizeContract', 'ViewportContract', 'WindowsInputContract'
    )
    foreach ($name in $checkFolders) { Add-Target (Join-Path 'Saved' $name) 'legacy verification output' }
}

# ソリューション配下で生成したユーザー設定と Python キャッシュを探す。別リポジトリや削除予定の出力には入らない。
if ($temp -or $build)
{
    $pending = [Collections.Generic.Stack[IO.DirectoryInfo]]::new()
    $pending.Push([IO.DirectoryInfo]::new($Root))
    while ($pending.Count)
    {
        $directory = $pending.Pop()
        if ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
        foreach ($entry in $directory.EnumerateFileSystemInfos())
        {
            if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
            $relative = $entry.FullName.Substring($Root.Length + 1)
            if ($entry -is [IO.DirectoryInfo])
            {
                if ($relative -eq 'Source\SelfTest' -or $relative -in $legacyBuild -or $entry.Name -in '.git', '.vs', 'Intermediate', 'Saved', 'Temp', 'x64', 'Assets', 'EngineContent', 'VendorModules', 'Packages') { continue }
                if ($entry.Name -eq '__pycache__')
                {
                    if ($temp) { Add-Target $relative 'Python cache' }
                }
                else { $pending.Push($entry) }
            }
            elseif ($build -and $entry.Name -like '*.vcxproj.user') { Add-Target $relative 'Visual Studio project settings' -File }
        }
    }
}

function Format-Size([double]$Bytes) {
    if ($Bytes -ge 1GB)
    {
        return ('{0:N2} GB' -f ($Bytes / 1GB))
    }
    if ($Bytes -ge 1MB)
    {
        return ('{0:N1} MB' -f ($Bytes / 1MB))
    }
    return ('{0:N0} KB' -f ($Bytes / 1KB))
}

Write-Host "Root: $Root"
Write-Host "Level: $Level$(if ($Screenshots) { ' + screenshots' })$(if ($SaveGames) { ' + SAVE GAMES' })$(if ($DryRun) { '  (dry run: nothing is deleted)' })"
if ($found.Count -eq 0)
{
    Write-Host 'Nothing to delete.'
    exit 0
}
$total = 0
foreach ($entry in $found)
{
    $total += $entry.Size
    Write-Host ('  {0,10}  {1}  ({2})' -f (Format-Size $entry.Size), $entry.Display, $entry.Why)
}
Write-Host ('Total: {0} in {1} place(s)' -f (Format-Size $total), $found.Count)
if ($DryRun)
{
    exit 0
}

if (-not $Yes)
{
    $answer = Read-Host 'Delete these? (y/N)'
    if ($answer -notmatch '^(y|yes)$')
    {
        Write-Host 'Canceled.'
        exit 1
    }
}


# 確認待ちにリンクへ差し替えられた場合も、リンクや参照先を消さない。読み取り専用の生成ファイルも対象に含める。
function Remove-CleanTree([IO.DirectoryInfo]$Directory)
{
    $Directory.Refresh()
    if ($Directory.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked directory: $Directory" }
    foreach ($child in $Directory.EnumerateFileSystemInfos())
    {
        if ($child.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked item: $child" }
        if ($child -is [IO.DirectoryInfo]) { Remove-CleanTree $child }
        elseif ($child.IsReadOnly) { Remove-Item -LiteralPath $child.FullName -Force }
        else { $child.Delete() }
    }
    $Directory.Delete()
}

$failed = 0
$deleted = 0
foreach ($entry in $found)
{
    try
    {
        Assert-CleanPath ([IO.Path]::GetDirectoryName($entry.Full))
        $item = Get-Item -LiteralPath $entry.Full -Force
        if ($item.FullName -ne $entry.Full -or !$item.FullName.StartsWith($Root + '\', [StringComparison]::OrdinalIgnoreCase) -or $entry.File -eq $item.PSIsContainer -or (Get-CleanSize $item) -lt 0)
        {
            throw "Target changed: $($entry.Full)"
        }
        if ($entry.File) { Remove-Item -LiteralPath $entry.Full -Force }
        else { Remove-CleanTree $item }
        $deleted += $entry.Size
    }
    catch
    {
        $failed++
        Write-Host "  could not delete: $($entry.Display) ($($_.Exception.Message))"
    }
}
Write-Host ('Deleted {0}.' -f (Format-Size $deleted))
if ($failed)
{
    Write-Host "$failed place(s) could not be deleted. Close the game, editor and build tools first."
    exit 1
}
exit 0
