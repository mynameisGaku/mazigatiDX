# SPDX-License-Identifier: MIT
# 公開前の変更だけを対象に、種別と日本語の説明が付いたコミットか確認する。
param(
    [Parameter(Mandatory = $true)][string]$Base,
    [string]$Head = 'HEAD',
    [string]$Repository = ''
)
$ErrorActionPreference = 'Stop'
$repositoryPath = if ($Repository)
{
    [IO.Path]::GetFullPath($Repository)
}
else
{
    [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
} # 比較する作業コピー。
$baseSha = & git -C $repositoryPath rev-parse --verify "$Base`^{commit}" # 名前を検証済みのコミット番号へ固定する。
if ($LASTEXITCODE -ne 0)
{
    throw 'Base commit was not found.'
}
$headSha = & git -C $repositoryPath rev-parse --verify "$Head`^{commit}" # 未公開の変更の終点。
if ($LASTEXITCODE -ne 0)
{
    throw 'Head commit was not found.'
}
& git -C $repositoryPath merge-base --is-ancestor $baseSha $headSha
if ($LASTEXITCODE -ne 0)
{
    throw 'Base is not an ancestor of Head.'
}
# 件名は、git にファイルへ書かせて UTF-8 で読む。標準出力で受けると、PowerShell 5.1 がコンソールのコードページ（日本語の Windows は CP932）で読み、
# 「す」「る」などで終わる件名のあとの改行が呑まれて、次の件名とつながる（後ろの件名の誤りを見逃し、件数も減る）
. (Join-Path $PSScriptRoot 'Intermediate.ps1')
$frameworkRoot = Split-Path -Parent $PSScriptRoot
$workspace = New-FrameworkIntermediateWorkspace -Root $frameworkRoot -Name 'Tools\CommitMessages' -Prefix 'Subjects'
$subjectFile = Join-Path $workspace 'subjects.txt' # git が件名を書く一時ファイル。
try
{
    & git -C $repositoryPath log '--format=%s' "--output=$subjectFile" "$baseSha..$headSha" # 既に公開済みの履歴は検査範囲へ含めない。
    if ($LASTEXITCODE -ne 0)
    {
        throw 'Cannot read commit messages.'
    }
    $subjects = @([IO.File]::ReadAllLines($subjectFile, (New-Object System.Text.UTF8Encoding($false)))) # 1 行に 1 つの件名。
}
finally
{
    Remove-FrameworkIntermediateWorkspace -Root $frameworkRoot -Name 'Tools\CommitMessages' -Prefix 'Subjects' -Path $workspace
}
$invalid = @($subjects | Where-Object { $_ -notmatch '^(feat|fix|refactor|other): .*[\p{IsHiragana}\p{IsKatakana}\p{IsCJKUnifiedIdeographs}].*[^\s]$' }) # 開発手順で定めた種別と日本語の説明。
if ($invalid.Count -gt 0)
{
    $invalid | ForEach-Object { Write-Output "Invalid commit subject: $_" }
    exit 1
}
Write-Output "COMMIT MESSAGES PASS ($($subjects.Count) commits)"
