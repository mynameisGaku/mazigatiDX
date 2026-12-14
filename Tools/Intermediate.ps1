# SPDX-License-Identifier: MIT
# プロジェクト内でツールの出力先を統一する。途中のフォルダーがリンクなら外部へ書き込まない。
function Get-FrameworkIntermediateDirectory([string]$Root, [string]$Name)
{
    if ($Name -notmatch '^[a-z0-9_-]+(?:[\\/][a-z0-9_-]+)*$') { throw "Invalid intermediate directory: $Name" }
    $directory = Get-Item -LiteralPath $Root -Force -ErrorAction Stop
    if (!$directory.PSIsContainer -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Unexpected project directory: $Root" }
    foreach ($part in @('Intermediate') + ($Name -split '[\\/]'))
    {
        $path = Join-Path $directory.FullName $part
        $directory = [IO.Directory]::CreateDirectory($path)
        if ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked intermediate directory: $path" }
    }
    return $directory.FullName
}

# 並行して起動した同じツールでも、作業場所を共有しない。
function New-FrameworkIntermediateWorkspace([string]$Root, [string]$Name, [string]$Prefix)
{
    if ($Prefix -notmatch '^[a-z0-9_-]+$') { throw "Invalid workspace prefix: $Prefix" }
    $parent = Get-FrameworkIntermediateDirectory -Root $Root -Name $Name
    $leaf = $Prefix + '_' + $PID + '_' + [Guid]::NewGuid().ToString('N')
    return (New-Item -ItemType Directory -Path (Join-Path $parent $leaf) -ErrorAction Stop).FullName
}

# 削除予定のディレクトリーにリンクが含まれていれば、リンク先を列挙せずに中止する。
function Assert-FrameworkDirectoryTree([string]$Path)
{
    $folder = Get-Item -LiteralPath $Path -Force -ErrorAction Stop
    $pending = [Collections.Generic.Stack[IO.DirectoryInfo]]::new()
    $pending.Push($folder)
    while ($pending.Count)
    {
        $current = $pending.Pop()
        if ($current.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked directory: $current" }
        foreach ($child in $current.EnumerateFileSystemInfos())
        {
            if ($child.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Linked item: $child" }
            if ($child -is [IO.DirectoryInfo]) { $pending.Push($child) }
        }
    }
}

# 呼び出し元が作った作業場所だけを消す。深い階層にリンクが見つかった場合も残す。
function Remove-FrameworkIntermediateWorkspace([string]$Root, [string]$Name, [string]$Prefix, [string]$Path)
{
    $parent = Get-FrameworkIntermediateDirectory -Root $Root -Name $Name
    $folder = Get-Item -LiteralPath $Path -Force -ErrorAction Stop
    $pattern = '^' + [regex]::Escape($Prefix) + '_' + $PID + '_[0-9a-f]{32}$'
    if (!$folder.PSIsContainer -or $folder.Parent.FullName -ne $parent -or $folder.Name -notmatch $pattern) { throw "Unexpected workspace: $Path" }
    Assert-FrameworkDirectoryTree -Path $folder.FullName
    Remove-Item -LiteralPath $folder.FullName -Recurse -Force -ErrorAction Stop
}
