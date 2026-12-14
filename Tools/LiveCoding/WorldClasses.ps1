# SPDX-License-Identifier: MIT
# 本体と差し替え用 DLL が同じ条件で C++ の登録を拾う。コメントと文字列内の使用例は含めない。
function Get-LiveGameCode([string] $Path, [string] $Text = [IO.File]::ReadAllText($Path)) {
    return [regex]::Replace($Text, '(?s:/\*.*?\*/)|//[^\r\n]*|"(?:\\.|[^"\\])*"', ' ')
}

# REGISTER_WORLD_ACTOR または REGISTER_WORLD_SCRIPT は 1 行に 1 件。名前空間を含めて保存する。
function Get-LiveWorldClasses([string] $Code, [string] $Relative) {
    $identifier = '[A-Za-z_][A-Za-z0-9_]*(?:::[A-Za-z_][A-Za-z0-9_]*)*' # ワールドに保存できる C++ の型名。
    foreach ($entry in [regex]::Matches($Code, '(?m)^[ \t]*REGISTER_WORLD_(ACTOR|SCRIPT)\b([^\r\n]*)')) {
        $kind = if ($entry.Groups[1].Value -ceq 'ACTOR') { 'Actor' } else { 'Script' }
        if ($entry.Groups[2].Value -cnotmatch "^[ \t]*\([ \t]*($identifier)[ \t]*,[ \t]*($identifier)[ \t]*\)[ \t]*;?[ \t]*$") {
            throw "Expected REGISTER_WORLD_ACTOR( Type, Parent ) or REGISTER_WORLD_SCRIPT( Type, Parent ) on one line in $Relative"
        }
        [pscustomobject]@{ Name = $Matches[1]; Parent = $Matches[2]; Kind = $kind; Properties = @() }
    }
}

# ヘッダー全体の変更は既存の署名で調べる。実装ファイルでは宣言だけを順番も含めて照合する。
function Get-LiveWorldPropertyLines([string] $Code) {
    foreach ($line in [regex]::Matches($Code, '(?m)^[ \t]*WORLD_(?:FLOAT|INT|BOOL|VECTOR3)\b[^\r\n]*')) {
        $line.Value.Trim()
    }
}

# 宣言の並べ替えで C++ のメンバーの位置が変わるため、並べ替えずにハッシュを求める。
function Get-LiveWorldPropertyHash([string[]] $Lines) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($algorithm.ComputeHash([Text.Encoding]::UTF8.GetBytes($Lines -join [char]10))).Replace('-', '') }
    finally { $algorithm.Dispose() }
}

# 設定やソースの式を評価せず、ゲームと同じ幅の十進数として読めた場合だけ公開する。
function ConvertFrom-WorldNumber([string] $Token, [bool] $Integer, [string] $Relative) {
    if ($Integer) {
        $value = 0
        if ($Token -cmatch '^[+-]?(?:0|[1-9][0-9]*)$' -and [int]::TryParse($Token, [ref]$value)) { return $value }
    }
    elseif ($Token -cmatch '^[+-]?(?:(?:[0-9]+\.[0-9]*|\.[0-9]+)(?:[eE][+-]?[0-9]+)?[fF]?|[0-9]+[eE][+-]?[0-9]+[fF]?|0|[1-9][0-9]*)$') {
        $value = [single]0
        if ([single]::TryParse($Token.TrimEnd('f','F'), [Globalization.NumberStyles]::Float, [Globalization.CultureInfo]::InvariantCulture, [ref]$value) -and ![single]::IsInfinity($value)) {
            return [double]$value
        }
    }
    throw "Expected a decimal literal in the world property in $Relative. Found '$Token'."
}

# エディターに渡す型・初期値・範囲を型名ごとにまとめる。宣言は 1 行で書く。
function Add-LiveWorldProperties($Properties, [string[]] $Lines, [string] $Relative) {
    foreach ($line in $Lines) {
        if ($line -cnotmatch '^WORLD_(FLOAT|INT|BOOL|VECTOR3)\s*\(\s*([A-Za-z_][A-Za-z0-9_]*(?:::[A-Za-z_][A-Za-z0-9_]*)*)\s*,\s*([A-Za-z_][A-Za-z0-9_]*)\s*,\s*([^()]*)\)\s*;?$') {
            throw "Expected one world property declaration per line in $Relative. Found '$line'."
        }
        $kind, $ownerName, $name = $Matches[1], $Matches[2], $Matches[3]
        $values = @($Matches[4].Split(',') | ForEach-Object { $_.Trim() })
        if ($kind -ceq 'BOOL') {
            if ($values.Count -ne 1 -or $values[0] -cnotin 'true','false') { throw "Expected true or false for '$name' in $Relative" }
            $property = [pscustomobject]@{ Name = $name; Type = 'Bool'; Default = ($values[0] -ceq 'true') }
        }
        else {
            if ($values.Count -ne 3) { throw "Expected three numbers for '$name' in $Relative" }
            $numbers = @($values | ForEach-Object { ConvertFrom-WorldNumber $_ ($kind -ceq 'INT') $Relative })
            if ($kind -ceq 'VECTOR3') {
                $property = [pscustomobject]@{ Name = $name; Type = 'Vector3'; Default = $numbers }
            }
            else {
                if ($numbers[0] -lt $numbers[1] -or $numbers[0] -gt $numbers[2]) { throw "World property '$name' default outside range in $Relative" }
                $type = if ($kind -ceq 'INT') { 'Int' } else { 'Float' }
                $property = [pscustomobject]@{ Name = $name; Type = $type; Default = $numbers[0]; Min = $numbers[1]; Max = $numbers[2] }
            }
        }
        if (!$Properties.ContainsKey($ownerName)) { $Properties.Add($ownerName, [Collections.Generic.List[object]]::new()) }
        $Properties[$ownerName].Add($property)
    }
}

# 登録された親から子へ並べる。保存名を区別できない同名の項目や不正な継承は生成時に止める。
function Set-LiveWorldProperties($Classes, $Properties) {
    foreach ($entry in $Classes.Values) {
        $lineage = [Collections.Generic.Stack[string]]::new()
        $ownerName = $entry.Name
        while ($Classes.ContainsKey($ownerName)) {
            if ($lineage.Contains($ownerName) -or $Classes[$ownerName].Kind -cne $entry.Kind) { throw "Invalid world class hierarchy for '$($entry.Name)'." }
            $lineage.Push($ownerName)
            $ownerName = $Classes[$ownerName].Parent
        }
        $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        $entry.Properties = @(foreach ($ownerName in $lineage) {
            if (!$Properties.ContainsKey($ownerName)) { continue }
            foreach ($property in $Properties[$ownerName]) {
                if (!$names.Add($property.Name)) { throw "Duplicate world property '$($property.Name)' on '$($entry.Name)'." }
                $property
            }
        })
    }
}
