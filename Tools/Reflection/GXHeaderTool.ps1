# SPDX-License-Identifier: MIT
# ヘッダーをコンパイルする前に型情報を収集する。ゲーム本体と DLL で同じ宣言を生成する。
function Invoke-GXHeaderTool([string] $Directory, $Inputs, [bool] $HostBuild) {
    if (!$Inputs.Count) { return }
    if (!('GXHeaderTool' -as [type])) {
        Add-Type -Path @((Join-Path $PSScriptRoot 'GXHeaderParser.cs'), (Join-Path $PSScriptRoot 'GXHeaderTool.cs')) -ErrorAction Stop
    }
    $tool = [GXHeaderTool]::new()
    foreach ($path in $Inputs.Keys) {
        $tool.Add($path, $Inputs[$path])
    }
    $tool.ResolveTypes()
    $tool.Generate($Directory, $HostBuild)
    if ($HostBuild) { $tool.Records() }
}

# 配置対象に含めていない親も、反射した型であればその項目を引き継ぐ。
function Add-GXClassProperties($Types, $Classes) {
    $byName = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    foreach ($type in $Types) { $byName.Add($type.Name, $type) }
    foreach ($entry in $Classes.Values) {
        if (!$byName.ContainsKey($entry.Name)) { continue }
        $type = $byName[$entry.Name]
        if ($type.Kind -cne 'Class' -or $entry.Parent -cne $type.Parent) {
            throw "GXCLASS $($type.Name) inherits $($type.Parent), but its registered parent is $($entry.Parent)."
        }
        $entry | Add-Member -NotePropertyName DisplayName -NotePropertyValue $type.DisplayName
        $entry | Add-Member -NotePropertyName ToolTip -NotePropertyValue $type.ToolTip
        $lineage = [Collections.Generic.Stack[object]]::new()
        while ($type) {
            $lineage.Push($type)
            $type = $byName[$type.Parent]
        }
        $entry.Properties = @(foreach ($ownerType in $lineage) { $ownerType.Properties })
    }
}
