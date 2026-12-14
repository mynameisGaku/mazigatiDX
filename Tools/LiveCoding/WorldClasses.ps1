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
