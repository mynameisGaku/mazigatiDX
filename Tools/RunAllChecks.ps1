# すべての検査（ビルド・書式・自己確認・サンプル・テンプレート・掃除）を、順に実行して、結果をまとめる。
#   powershell -NoProfile -ExecutionPolicy Bypass -File Tools\RunAllChecks.ps1 [-Configurations Debug,Release] [-SkipBuild] [-Retries 3] [-Quick] [-Filter <手順名のワイルドカード>,...]
#   -Filter: 名前が合う手順だけを動かす（例: -Filter "deferred*","engine shader*","source format*"）。ビルドは -SkipBuild で別に決める。1 つも合わなければ失敗にする（打ち間違いを、通ったことにしない）。
#     触った所と、それに直接つながる所だけを確かめたいときに使う。共有の部分（Core・共通の見出し・プロジェクトの一覧・EngineContent のシェーダー・検査の実行手順）に触れたら、絞らずに全部を動かす（Docs/DEVELOPMENT.md の「どこまで動かすか」）。
#
#   先に、Tools\SetupSelfTests.ps1 で、検査のリポジトリ（framework-test）を、Source\SelfTest へ取り付けておく（DxLib は、Setup.bat DxLib で）。
#   順番:
#     1. ビルド（構成ごとに project.sln。警告・エラーが 0）。-SkipBuild で飛ばせる
#     2. バックエンド互換台帳の確認、書式の検査（CheckSourceFormat.ps1）と、その検査自身の確認、掃除（Clean.bat）の確認
#     3. 自己確認（RunSelfTests.ps1）: 構成ごとに ecs / assets / world
#     4. サンプル集の確認（RunSamplesTest.ps1）と、テンプレートの確認（RunTemplateTest.ps1）。どちらも、自分でビルドして動かす（時間がかかる）。-Quick で飛ばせる
#     5. 配布物の確認（RunPackageTest.ps1。Release のビルドを使う。-Quick・Release を含まない -Configurations では、飛ばす）
#   結果は、1 行ずつ出して、最後に PASS / FAIL をまとめる（失敗があれば、終了コード 1）。各ステップのログは Intermediate/Checks の実行別フォルダーに残す。
#   -Retries: 自己確認が失敗したとき、最大この回数まで、やり直す。環境によっては、グラフィックスドライバーのクラッシュで、まれに（assets で
#   2 回に 1 回ほど）失敗する（アプリのコードの問題ではない）。やり直しても通らなければ、失敗として数える。
#   実行中に、Intermediate/Binaries の下の Samples.exe などが動いていると、リンクできないので、先に閉じる（動いていれば、止まる）。
param(
    [string[]]$Configurations = @('Debug', 'Release'),
    [switch]$SkipBuild,
    [int]$Retries = 3,
    [switch]$Quick,
    [string[]]$Filter = @()
)

$Filter = @($Filter | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ }) # -File で渡すと、配列が 1 つの文字列（カンマ区切り）になるので、分ける
$ErrorActionPreference = 'Continue'
$frameworkRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$selfTest = Join-Path $frameworkRoot 'Source\SelfTest'
if (-not (Test-Path -LiteralPath (Join-Path $selfTest 'RunSelfTests.ps1')))
{
    throw 'Source\SelfTest is not mounted. Run Tools\SetupSelfTests.ps1 first.'
}

# 動いている実行ファイルが、ビルドの出力を、掴んでいないか
$running = @(Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith((Join-Path $frameworkRoot 'Intermediate\Binaries'), [StringComparison]::OrdinalIgnoreCase) })
if ($running.Count -gt 0)
{
    throw ("These programs are running from the build folder and would block the build (close them first): " + (($running | ForEach-Object { "$($_.Name) (pid $($_.ProcessId))" }) -join ', '))
}

. (Join-Path $PSScriptRoot 'Intermediate.ps1')
$logDirectory = New-FrameworkIntermediateWorkspace -Root $frameworkRoot -Name 'Checks' -Prefix ('Run_' + (Get-Date -Format 'yyyyMMdd_HHmmss'))
$results = New-Object System.Collections.Generic.List[object]

# 1 つのステップを、子の PowerShell で実行する。出力は、ログへ。終了コードが 0 なら、成功
function Invoke-Step([string]$Name, [string]$ScriptPath, [string[]]$Arguments = @(), [int]$MaxAttempts = 1) {
    if ($Filter.Count -gt 0 -and -not ($Filter | Where-Object { $Name -like $_ }))
    {
        return
    } # -Filter に合わない手順は、動かさず、数えない
    $safeName = ($Name -replace '[^A-Za-z0-9_.-]', '_')
    $started = Get-Date
    $attempt = 0
    $code = 1
    $log = Join-Path $logDirectory "$safeName.log"
    $failedAttemptLogs = @() # 失敗した試行のログ（やり直して通ったとき、原因を調べられるように、上書きせず残す）
    while ($attempt -lt $MaxAttempts -and $code -ne 0)
    {
        if ($attempt -gt 0)
        {
            $failedAttemptLog = Join-Path $logDirectory "$safeName.attempt$attempt.log"
            Move-Item -LiteralPath $log -Destination $failedAttemptLog -Force
            $failedAttemptLogs += $failedAttemptLog
        }
        ++$attempt
        & powershell -NoProfile -ExecutionPolicy Bypass -File $ScriptPath @Arguments *> $log
        $code = $LASTEXITCODE
    }
    $seconds = [int]((Get-Date) - $started).TotalSeconds
    $note = if ($attempt -gt 1)
    {
        " (attempt $attempt of $MaxAttempts)"
    }
    else
    {
        ''
    }
    if ($code -eq 0)
    {
        Write-Host ("  ok   {0}  {1} s{2}" -f $Name, $seconds, $note)
        if ($attempt -gt 1)
        {
            Write-Host ("       passed only after a retry; the failed attempt's log: {0}" -f ($failedAttemptLogs -join ', ')) -ForegroundColor Yellow
        }
    }
    else
    {
        Write-Host ("  FAIL {0}  {1} s{2}  (log: {3})" -f $Name, $seconds, $note, $log) -ForegroundColor Red
        Get-Content -LiteralPath $log -Tail 8 -ErrorAction SilentlyContinue | ForEach-Object { Write-Host ('       ' + $_) }
    }
    $results.Add([pscustomobject]@{ Name = $Name; Passed = ($code -eq 0); Attempts = $attempt; FailedAttemptLogs = $failedAttemptLogs })
}

$msbuild = if (!$SkipBuild) { & (Join-Path $PSScriptRoot 'FindMSBuild.ps1') }
if (-not $SkipBuild)
{
    Write-Host '== build'
    foreach ($configuration in $Configurations)
    {
        $log = Join-Path $logDirectory "build_$configuration.log"
        $arguments = @((Join-Path $frameworkRoot 'project.sln'), "/p:Configuration=$configuration", '/p:Platform=x64', '/nologo', '/v:minimal')
        & $msbuild @arguments '/m' *> $log
        $code = $LASTEXITCODE
        $buildAttempts = 1
        $firstBuildLog = $null
        if ($code -ne 0)
        {
            # リンクが、まれに、デバッグ情報の食い違い（LNK1103 / LNK1236）で失敗する（再試行で通る）。1 回だけ、順番に作り直す
            $firstBuildLog = Join-Path $logDirectory "build_$configuration.attempt1.log"
            Move-Item -LiteralPath $log -Destination $firstBuildLog -Force # 最初の失敗の出力を、上書きせず残す
            & $msbuild @arguments '/m:1' *> $log
            $code = $LASTEXITCODE
            $buildAttempts = 2
        }
        # MSB8029（一時フォルダーの下で作ると出る警告）は、確認用の clone でだけ出る既知のものなので、数えない
        $problems = @(Select-String -Path $log -Pattern 'error|warning' | ForEach-Object { $_.Line } | Where-Object { $_ -notmatch 'MSB8029' } | Sort-Object -Unique)
        $ok = $code -eq 0 -and $problems.Count -eq 0
        if ($ok)
        {
            Write-Host "  ok   build $configuration (0 warnings, 0 errors)"
        }
        else
        {
            Write-Host "  FAIL build $configuration (exit $code, $($problems.Count) warning/error line(s); log: $log)" -ForegroundColor Red
        }
        if ($ok -and $buildAttempts -gt 1)
        {
            Write-Host "       passed only after a retry (/m:1); the failed attempt's log: $firstBuildLog" -ForegroundColor Yellow
        }
        $results.Add([pscustomobject]@{ Name = "build $configuration"; Passed = $ok; Attempts = $buildAttempts; FailedAttemptLogs = @($firstBuildLog | Where-Object { $_ }) })
    }
}

# 公開機能の追加・削除を、互換台帳へ反映し忘れていないか。
Invoke-Step 'backend compatibility inventory' (Join-Path $frameworkRoot 'Tools\UpdateBackendCompatibility.ps1') @('-Check')

Invoke-Step 'interface dependencies' (Join-Path $frameworkRoot 'Tools\CheckInterfaceDependencies.ps1')
Invoke-Step 'DX12 architecture' (Join-Path $frameworkRoot 'Tools\CheckDX12Architecture.ps1')
Invoke-Step 'DX12 architecture check (self)' (Join-Path $selfTest 'RunDX12ArchitectureCheckTest.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'engine shader source files' (Join-Path $selfTest 'RunEngineShaderSourceTests.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'scene draw order mutations' (Join-Path $selfTest 'RunSceneDrawOrderMutationTests.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'scene draw snapshot mutations' (Join-Path $selfTest 'RunSceneDrawSnapshotMutationTests.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'scene shader validation mutations' (Join-Path $selfTest 'RunSceneShaderValidationMutationTests.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'deferred mutations' (Join-Path $selfTest 'RunDeferredMutationTests.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'light culling mutations' (Join-Path $selfTest 'RunLightCullingMutationTests.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'texture mips mutations' (Join-Path $selfTest 'RunTextureMipsMutationTests.ps1') @('-FrameworkRoot', $frameworkRoot)

Write-Host '== source format and clean'
Invoke-Step 'source format' (Join-Path $selfTest 'CheckSourceFormat.ps1') @('-CheckAllmanControlBraces')
Invoke-Step 'source format check (self)' (Join-Path $selfTest 'RunSourceFormatCheckTest.ps1')
Invoke-Step 'Clean.bat' (Join-Path $selfTest 'RunCleanTest.ps1') @('-Root', $frameworkRoot)
Invoke-Step 'project layout' (Join-Path $selfTest 'RunProjectLayoutTests.ps1') @('-FrameworkRoot', $frameworkRoot)

Write-Host '== self tests'
Invoke-Step 'GX header parser' (Join-Path $selfTest 'RunGXHeaderParserTests.ps1') @('-FrameworkRoot', $frameworkRoot)
Invoke-Step 'editor live module' (Join-Path $selfTest 'RunEditorLiveModuleTests.ps1') @('-FrameworkRoot', $frameworkRoot)
foreach ($configuration in $Configurations)
{
    foreach ($suite in 'ecs', 'assets', 'world')
    {
        Invoke-Step "self test $suite $configuration" (Join-Path $selfTest 'RunSelfTests.ps1') @('-Suite', $suite, '-Configuration', $configuration) $Retries
    }
    Invoke-Step "portable core contracts $configuration" (Join-Path $selfTest 'RunPortableCoreTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "graphics API selection $configuration" (Join-Path $selfTest 'RunGraphicsAPITests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "game live module $configuration" (Join-Path $selfTest 'RunGameLiveModuleTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "game class reload $configuration" (Join-Path $selfTest 'RunLiveGameClassTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "game component reload $configuration" (Join-Path $selfTest 'RunLiveGameComponentTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "editor viewport smoke $configuration" (Join-Path $selfTest 'RunEditorViewportSmokeTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "shared viewport $configuration" (Join-Path $selfTest 'RunSharedViewportTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "editor play $configuration" (Join-Path $selfTest 'RunEditorPlayTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "editor play live coding $configuration" (Join-Path $selfTest 'RunEditorPlayTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-LiveCoding')
    Invoke-Step "game scene reload $configuration" (Join-Path $selfTest 'RunLiveGameSceneTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "thread execution contracts $configuration" (Join-Path $selfTest 'RunThreadExecutionTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "render thread contracts $configuration" (Join-Path $selfTest 'RunRenderThreadTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "render buffer contracts $configuration" (Join-Path $selfTest 'RunRenderBufferTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "native math contracts $configuration" (Join-Path $selfTest 'RunNativeMathTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "geometry pipeline contracts $configuration" (Join-Path $selfTest 'RunGeometryPipelineTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "geometry occlusion contracts $configuration" (Join-Path $selfTest 'RunGeometryOcclusionTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "GPU buffer geometry $configuration" (Join-Path $selfTest 'RunBufferGeometryTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "draw dispatch contracts $configuration" (Join-Path $selfTest 'RunDrawDispatchTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-WorkDirectory', (Join-Path $frameworkRoot "Intermediate\SelfTest\DrawDispatchContract\$configuration"))
    Invoke-Step "compute buffer layouts $configuration" (Join-Path $selfTest 'RunComputeBufferLayoutsTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "compute texture contracts $configuration" (Join-Path $selfTest 'RunComputeTextureTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "render target contracts $configuration" (Join-Path $selfTest 'RunRenderTargetTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "graphics pipeline contracts $configuration" (Join-Path $selfTest 'RunGraphicsPipelineTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "compute contracts $configuration" (Join-Path $selfTest 'RunComputeTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "gpu timestamp contracts $configuration" (Join-Path $selfTest 'RunTimestampTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "upload resize contracts $configuration" (Join-Path $selfTest 'RunUploadResizeTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "hdr texture copy contracts $configuration" (Join-Path $selfTest 'RunHdrTextureCopyTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "DX12 window contracts $configuration" (Join-Path $selfTest 'RunDX12WindowTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "DX12 capture contracts $configuration" (Join-Path $selfTest 'RunCaptureTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "DX12 sample images $configuration" (Join-Path $selfTest 'RunDX12SampleImageTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "sample menu $configuration" (Join-Path $selfTest 'RunSampleBrowserTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "gpu pass timings $configuration" (Join-Path $selfTest 'RunGpuTimingsTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "Windows input contracts $configuration" (Join-Path $selfTest 'RunWindowsInputTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "model rig contracts $configuration" (Join-Path $selfTest 'RunModelRigTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "material effect contracts $configuration" (Join-Path $selfTest 'RunMaterialEffectTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "shader mesh cache contracts $configuration" (Join-Path $selfTest 'RunShaderMeshCacheTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "forward mesh contracts $configuration" (Join-Path $selfTest 'RunForwardMeshTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "scene draw order contracts $configuration" (Join-Path $selfTest 'RunSceneDrawOrderTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "scene draw snapshot contracts $configuration" (Join-Path $selfTest 'RunSceneDrawSnapshotTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "material surface snapshots $configuration" (Join-Path $selfTest 'RunMaterialSurfaceSnapshotTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "deferred contracts $configuration" (Join-Path $selfTest 'RunDeferredTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration, '-Platform')
    Invoke-Step "light culling contracts $configuration" (Join-Path $selfTest 'RunLightCullingTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "texture mips contracts $configuration" (Join-Path $selfTest 'RunTextureMipsTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "math audit contracts $configuration" (Join-Path $selfTest 'RunMathAuditTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
    Invoke-Step "photometry contracts $configuration" (Join-Path $selfTest 'RunPhotometryTests.ps1') @('-FrameworkRoot', $frameworkRoot, '-Configuration', $configuration)
}

if (-not $Quick)
{
    Write-Host '== samples and template (they build and run by themselves; this takes a while)'
    Invoke-Step 'samples' (Join-Path $selfTest 'RunSamplesTest.ps1')
    Invoke-Step 'template project' (Join-Path $selfTest 'RunTemplateTest.ps1')
    if ($Configurations -contains 'Release')
    {
        Write-Host '== package (Tools\PackageGame.ps1)'
        Invoke-Step 'package' (Join-Path $selfTest 'RunPackageTest.ps1')
    }
}

if ($Filter.Count -gt 0 -and $results.Count -eq 0)
{
    Write-Host ("NO STEP MATCHED the filter: " + ($Filter -join ", ")) -ForegroundColor Red
    exit 1
}
$failed = @($results | Where-Object { -not $_.Passed })
$retried = @($results | Where-Object { $_.Passed -and $_.Attempts -gt 1 }) # やり直して、やっと通った手順（まれな失敗が、隠れないように、最後に挙げる）
Write-Host ''
Write-Host "Logs: $logDirectory"
if ($retried.Count -gt 0)
{
    Write-Host "PASSED ONLY AFTER A RETRY ($($retried.Count) steps; look at the failed attempts' logs, they may be a real flaky failure):" -ForegroundColor Yellow
    foreach ($step in $retried)
    {
        Write-Host ("  {0}  (attempts: {1}; failed logs: {2})" -f $step.Name, $step.Attempts, ($step.FailedAttemptLogs -join ', ')) -ForegroundColor Yellow
    }
}
if ($failed.Count -eq 0)
{
    Write-Host "ALL CHECKS PASS ($($results.Count) steps)" -ForegroundColor Green
    exit 0
}
Write-Host "CHECKS FAIL ($($failed.Count) of $($results.Count) steps: $(($failed | ForEach-Object { $_.Name }) -join ', '))" -ForegroundColor Red
exit 1
