# Clean.ps1 - deletes temporary files and (if asked) build outputs. Normally started through Clean.bat.
#
#   -Level temp         temporary files: logs, crash reports, profiler traces, the console history, Temp, __pycache__,
#                       and the temporary folders that the self tests leave in the OS temp folder (AssetSelfTest_*)   (default)
#   -Level build        build outputs: x64, project, mazigatiDX, Samples\x64, Editor\x64 and .vs (close Visual Studio first)
#   -Level checks       known verification output folders only, under the main Saved directory
#   -Level all          both
#   -Screenshots        also Saved\Screenshots (pictures that were taken with F9 and so on)
#   -SaveGames          also Saved\SaveGames (the save data of the game: it cannot be restored!)
#   -DryRun             only lists what would be deleted
#   -Yes                does not ask before deleting
#
# What is never touched: source files, Assets, Config, imgui.ini (the window layout), Source\SelfTest (a junction to another repository).
# PowerShell 5.1 reads Japanese comments as UTF-8 with a BOM.
param(
    [ValidateSet('temp', 'build', 'checks', 'all')][string]$Level = 'temp',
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

# Saved の親にリンクがあれば、検査用に見える別プロジェクトでも操作しない。
function Assert-CheckRoot {
    $folder = [IO.DirectoryInfo]::new($Root) # ドライブの直下から順に検査する。
    $parents = [Collections.Generic.Stack[IO.DirectoryInfo]]::new()
    while ($folder)
    {
        $parents.Push($folder)
        $folder = $folder.Parent
    }
    foreach ($parent in $parents)
    {
        if ($parent.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked parent: $parent" }
    }
    $saved = Join-Path $Root 'Saved'
    if ((Test-Path -LiteralPath $saved) -and ((Get-Item -LiteralPath $saved -Force).Attributes -band [IO.FileAttributes]::ReparsePoint))
    {
        throw "Linked output directory: $saved"
    }
}
if ($Level -eq 'checks')
{
    if ($Screenshots -or $SaveGames)
    {
        Write-Host 'The checks level cannot be combined with --screenshots or --savegames.'
        exit 2
    }
    try { Assert-CheckRoot }
    catch { Write-Host $_.Exception.Message; exit 2 }
}
if (-not (Test-Path -LiteralPath (Join-Path $Root 'Library')) -or -not (Test-Path -LiteralPath (Join-Path $Root 'project.sln')))
{
    Write-Host "This does not look like the framework folder (no Library folder or project.sln): $Root"
    exit 2
}

# The folders that hold the files the apps write at run time (the framework folder itself, and the sample / editor apps)
$appFolders = @('', 'Samples', 'Editor')
$targets = New-Object System.Collections.Generic.List[object]
function Add-Target([string]$Path, [string]$Kind, [string]$Why) {
    $targets.Add([pscustomobject]@{ Path = $Path; Kind = $Kind; Why = $Why })
}

if ($Level -eq 'checks')
{
    # Source/SelfTest の検査スクリプトとプロジェクトが出力先に使う名前だけを列挙する。
    # 末尾の Contract などでまとめて選ぶと、利用者の保存先まで消してしまう。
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
    foreach ($name in $checkFolders)
    {
        Add-Target (Join-Path 'Saved' $name) 'dir' 'verification output'
    }
}

if ($Level -eq 'temp' -or $Level -eq 'all')
{
    foreach ($app in $appFolders)
    {
        $saved = if ($app)
        {
            Join-Path $app 'Saved'
        }
        else
        {
            'Saved'
        }
        Add-Target (Join-Path $saved 'Logs') 'dir' 'logs'
        Add-Target (Join-Path $saved 'Crashes') 'dir' 'crash reports and dumps'
        Add-Target (Join-Path $saved 'Profiler') 'dir' 'profiler traces'
        Add-Target (Join-Path $saved 'ConsoleHistory.txt') 'file' 'console history'
    }
    Add-Target 'Temp' 'dir' 'Temp folder'
    foreach ($tool in @('Tools', 'Docs'))
    {
        $folder = Join-Path $Root $tool
        if (Test-Path -LiteralPath $folder)
        {
            Get-ChildItem -LiteralPath $folder -Recurse -Directory -Filter '__pycache__' -Force -ErrorAction SilentlyContinue | ForEach-Object {
                Add-Target ($_.FullName.Substring($Root.Length + 1)) 'dir' 'python cache'
            }
        }
    }
}
if ($Screenshots)
{
    foreach ($app in $appFolders)
    {
        $saved = if ($app)
        {
            Join-Path $app 'Saved'
        }
        else
        {
            'Saved'
        }
        Add-Target (Join-Path $saved 'Screenshots') 'dir' 'screenshots'
    }
}
if ($SaveGames)
{
    foreach ($app in $appFolders)
    {
        $saved = if ($app)
        {
            Join-Path $app 'Saved'
        }
        else
        {
            'Saved'
        }
        Add-Target (Join-Path $saved 'SaveGames') 'dir' 'SAVE DATA'
    }
}
if ($Level -eq 'build' -or $Level -eq 'all')
{
    foreach ($folder in @('x64', 'project', 'mazigatiDX', 'Samples\x64', 'Editor\x64', '.vs'))
    {
        Add-Target $folder 'dir' 'build output / Visual Studio cache'
    }
}

function Get-TreeSize([string]$Path, [switch]$RejectLinks) {
    $sum = 0
    try
    {
        # PowerShell 5.1 の再帰列挙でリンク先に入らないよう、一階層ずつ確認する。
        $pending = [Collections.Generic.Stack[IO.DirectoryInfo]]::new()
        $pending.Push([IO.DirectoryInfo]::new($Path))
        while ($pending.Count)
        {
            $directory = $pending.Pop()
            if ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint)
            {
                if ($RejectLinks) { throw "Linked directory: $directory" }
                continue
            }
            foreach ($child in $directory.EnumerateFileSystemInfos())
            {
                if ($child.Attributes -band [IO.FileAttributes]::ReparsePoint)
                {
                    if ($RejectLinks) { throw "Linked item: $($child.FullName)" }
                }
                elseif ($child -is [IO.DirectoryInfo]) { $pending.Push($child) }
                else { $sum += $child.Length }
            }
        }
    }
    catch
    {
        if ($RejectLinks) { throw }
    }
    return $sum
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

# What exists now (the absolute paths are kept inside the folders that are under the root, or in the OS temp folder)
$found = New-Object System.Collections.Generic.List[object]
foreach ($target in $targets)
{
    $full = if ([IO.Path]::IsPathRooted($target.Path))
    {
        $target.Path
    }
    else
    {
        Join-Path $Root $target.Path
    }
    if (-not (Test-Path -LiteralPath $full))
    {
        continue
    }
    $item = Get-Item -LiteralPath $full -Force
    $isLink = ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0
    if ($Level -eq 'checks')
    {
        if (!$item.PSIsContainer -or $isLink) { Write-Host "Skipped non-directory or link: $full"; continue }
        try { $size = Get-TreeSize $full -RejectLinks }
        catch { Write-Host "Skipped $full ($($_.Exception.Message))"; continue }
    }
    elseif ($target.Kind -eq 'file')
    {
        $size = $item.Length
    }
    elseif ($isLink)
    {
        $size = 0
    }
    else
    {
        $size = Get-TreeSize $full
    }
    $found.Add([pscustomobject]@{ Full = $full; Display = $target.Path; Kind = $target.Kind; Why = $target.Why; Size = $size; IsLink = $isLink })
}
# The temporary folders of the self tests (in the OS temp folder)
if ($Level -eq 'temp' -or $Level -eq 'all')
{
    Get-ChildItem -LiteralPath $env:TEMP -Directory -Filter 'AssetSelfTest_*' -Force -ErrorAction SilentlyContinue | ForEach-Object {
        $found.Add([pscustomobject]@{ Full = $_.FullName; Display = $_.FullName; Kind = 'dir'; Why = 'self test temporary folder'; Size = (Get-TreeSize $_.FullName); IsLink = [bool]($_.Attributes -band [IO.FileAttributes]::ReparsePoint) })
    }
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
    Write-Host ('  {0,10}  {1}  ({2}{3})' -f (Format-Size $entry.Size), $entry.Display, $entry.Why, $(if ($entry.IsLink)
    {
        ', a junction: only the link is removed'
    }
    else
    {
        ''
    }))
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

$failed = 0
$deleted = 0
foreach ($entry in $found)
{
    try
    {
        # 表示した対象と削除先が一致し、プロジェクトか検査専用の一時フォルダー内に収まることを確認する。
        $full = (Resolve-Path -LiteralPath $entry.Full).ProviderPath
        $insideRoot = $full.StartsWith($Root + '\', [StringComparison]::OrdinalIgnoreCase)
        $inTemp = [IO.Path]::GetFileName($full) -like 'AssetSelfTest_*' -and [IO.Path]::GetDirectoryName($full) -eq (Get-Item -LiteralPath $env:TEMP).FullName
        if ($full -ne $entry.Full -or !($insideRoot -or $inTemp)) { throw "Unexpected target: $full" }
        if ($entry.Kind -eq 'file')
        {
            Remove-Item -LiteralPath $entry.Full -Force
        }
        else
        {
            if ($Level -eq 'checks')
            {
                # 一覧の表示後にリンクを置かれていても、対象のフォルダーを丸ごと残す。
                Assert-CheckRoot
                if ([IO.Path]::GetDirectoryName($full) -ne (Join-Path $Root 'Saved') -or [IO.Path]::GetFileName($full) -notin $checkFolders) { throw "Unexpected check folder: $full" }
                $null = Get-TreeSize $entry.Full -RejectLinks
            }
            # 既定の掃除ではジャンクションそのものだけを外す。別のシェルにパスを渡さない。
            [IO.Directory]::Delete($entry.Full, !$entry.IsLink)
            if (Test-Path -LiteralPath $entry.Full)
            {
                throw 'some files are still there (in use?)'
            }
        }
        $deleted += $entry.Size
    }
    catch
    {
        $failed++
        Write-Host "  could not delete: $($entry.Display) ($($_.Exception.Message))"
    }
}
Write-Host ('Deleted {0}.{1}' -f (Format-Size $deleted), $(if ($failed -gt 0)
{
    " $failed place(s) could not be deleted (close the program that uses them)."
}
else
{
    ''
}))
if ($failed -gt 0)
{
    exit 1
}
exit 0
