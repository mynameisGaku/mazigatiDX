# SPDX-License-Identifier: MIT
# 利用者が差し替える窓口から、無関係な実装を間接的に読み込んでいないかを調べる。
param([string]$Root = (Join-Path $PSScriptRoot '..'))
$ErrorActionPreference = 'Stop'
$library = [IO.Path]::GetFullPath((Join-Path $Root 'Library')) + [IO.Path]::DirectorySeparatorChar # 検査する自作ソースの範囲。
$excludedBackends = '^(Library/)?Platform/|(^|/)(d3d\w*|dxgi\w*|windows|dxlib|imgui)\.h$|(^|/)(vulkan|Metal|MetalKit|Jolt|SDL3)/' # 共通の窓口で直接扱わない実装と SDK。
$rules = @(
    @{ Entry = 'Core/Interfaces/Platform/IFileLookup.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Platform/ILiveGameSession.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Platform/ILiveModule.h'; Exclude = $excludedBackends },
    @{ Entry = 'Framework/LiveCoding/LiveModuleHost.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Platform/IPlatformFileSystem.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Render/IRenderBufferResources.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Render/IComputeQueue.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Render/IComputePipelineResources.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Render/IGraphicsPipelineResources.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Render/IComputeShaderAssets.h'; Exclude = $excludedBackends },
    @{ Entry = 'Framework/Render/Graph/RenderGraphBuilder.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Audio/AudioBackend.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Input/IInput.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Platform/IWindowControl.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Video/MovieBackend.h'; Exclude = $excludedBackends },
    @{ Entry = 'Core/Interfaces/Asset/SoundBackend.h'; Exclude = 'Platform/|/Render/|/Model/|/AssetBackendTypes\.h$' },
    @{ Entry = 'Platform/Windows/Audio/WindowsSoundStoreSubsystem.cpp'; Exclude = '/Render/|/Model/|/AssetBackendTypes\.h$' },
    @{ Entry = 'Core/Interfaces/AI/AIAnimationControl.h'; Exclude = 'Platform/|Framework/(Animation|AI|Asset|Render)/' },
    @{ Entry = 'Core/Interfaces/Physics/IPhysicsQuery.h'; Exclude = 'Platform/|Framework/|(^|/)Jolt/' },
    @{ Entry = 'Framework/Effect/EffectBackend.h'; Exclude = 'Platform/|Framework/(Asset|Render)/' },
    @{ Entry = 'Framework/Render/Scene/SceneRenderPasses.h'; Exclude = 'Platform/|/Model/|/SceneRenderer\.h$' },
    @{ Entry = 'Framework/Console/BuiltinCommandHelpers.h'; Exclude = 'Platform/|Framework/(AI|Asset|Audio|Engine|Render|Scene)/' }
) # 各インターフェースや共通ヘッダーが実装を知らずに済む範囲。

foreach ($rule in $rules)
{
    $pending = New-Object 'System.Collections.Generic.Stack[string]' # まだ読み終えていない参照先。
    $visited = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase) # 循環と重複を除く。
    $pending.Push((Join-Path $library $rule.Entry))
    while ($pending.Count -gt 0)
    {
        $path = $pending.Pop() # 今回読み込むファイル。
        if (!$visited.Add($path))
        {
            continue
        }
        $line = 0 # 違反した include の位置。
        foreach ($text in [IO.File]::ReadAllLines($path))
        {
            ++$line
            if ($text -notmatch '^\s*#\s*include\s*[<"]([^>"]+)[>"]')
            {
                continue
            }
            $include = $Matches[1].Replace('\', '/') # 自作のヘッダーを相対指定でも追跡する。
            # SDK など Library の外にある実装も、直接 include した時点で検出する。
            if ($include -match $rule.Exclude)
            {
                throw "Forbidden interface dependency ($($rule.Entry)) in ${path}:$line -> $include"
            }
            $base = [IO.Path]::GetDirectoryName($path) # 相対指定の基準は読み込み元のフォルダー。
            if ($include -like 'Library/*')
            {
                $base = $Root
            }
            $next = [IO.Path]::GetFullPath([IO.Path]::Combine($base, $include)) # 親フォルダーを経由した指定も同じパスに直す。
            if (!$next.StartsWith($library, [StringComparison]::OrdinalIgnoreCase) -or ![IO.File]::Exists($next))
            {
                continue
            }
            $relative = $next.Substring($library.Length).Replace('\', '/') # 環境ごとの絶対パスを除く。
            if ($relative -match $rule.Exclude)
            {
                throw "Forbidden interface dependency ($($rule.Entry)) in ${path}:$line -> $relative"
            }
            $pending.Push($next)
        }
    }
    Write-Output "PASS $($rule.Entry) ($($visited.Count) files)"
}

# 既存の OS 機能を新しい描画 API でも選べるように、生成条件が描画 API の名前を参照していないことを確かめる。
$providers = Get-ChildItem -Path "$library/Platform/Windows", "$library/Platform/DxLib", "$library/Platform/Null" -Recurse -Filter '*Subsystem.cpp' | Where-Object { $_.FullName.Replace('\', '/') -match '/(Windows|DxLib)/(Audio|Input|Video|Window)/|/Null/Null(AudioBackend|PcmStreamBackend|MovieBackend|Input|WindowControl|DisplayInfo)Subsystem\.cpp$' }
foreach ($source in $providers)
{
    if (Select-String -LiteralPath $source.FullName -Pattern 'NBackendSelection::(GetRequested|IsNullRequested)\s*\(|EPlatformBackend::|#\s*include\s*["<]Library/Platform/DX12/' -Quiet)
    {
        throw "Host service depends on graphics backend in $($source.FullName)"
    }
}
Write-Output "PASS host service selection ($($providers.Count) files)"
if (Select-String -LiteralPath (Join-Path $library 'Framework/Render/AmbientOcclusion/AmbientOcclusion.cpp') -Pattern '\.(dxil|cso|spv|metallib)\b' -Quiet)
{
    throw 'Ambient occlusion must select compiled shaders through IComputeShaderAssets'
}
Write-Output 'PASS ambient occlusion shader selection'
