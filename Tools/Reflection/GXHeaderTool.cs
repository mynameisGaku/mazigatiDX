// SPDX-License-Identifier: MIT
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

// ゲームの全ヘッダーを読んでから参照先を解決し、C++ と詳細欄を同じ情報から生成する。
public sealed class GXHeaderTool
{
    private static readonly CultureInfo Invariant = CultureInfo.InvariantCulture;
    private readonly SortedDictionary<string, GXTypeInfo> types = new SortedDictionary<string, GXTypeInfo>(StringComparer.Ordinal);
    private readonly Dictionary<string, string> outputs = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
    private readonly Dictionary<string, List<Member>> members = new Dictionary<string, List<Member>>(StringComparer.Ordinal);

    // 一つの宣言の型を解決した結果。出力する C++ 式は検証済みの値だけから作る。
    private sealed class Member
    {
        public GXMemberInfo Source;
        public string Kind, Type, Expression;
        public string AssetType; // テンプレート引数から決まる参照先の種類。
        public bool HardReference; // TSharedPtr は配置時に読み込んだ実体を保持する。
        public string DisplayName, Category, ToolTip;
        public bool ReadOnly, Hidden;
        public double Step, Min, Max;
        public object Default;
        public GXTypeInfo Nested;
    }

    // ビルドの診断を元ヘッダーの行へ戻す。
    private static Exception Error(GXTypeInfo type, string detail, int line = 0)
    {
        return new InvalidDataException(type.File + "(" + (line == 0 ? type.Line : line) + "): " + type.Name + ": " + detail);
    }

    private static string Get(Dictionary<string, string> data, string key, string fallback = "")
    {
        string value;
        return data.TryGetValue(key, out value) ? value : fallback;
    }

    private static bool Flag(Dictionary<string, string> data, string key)
    {
        bool result;
        if (!bool.TryParse(Get(data, key, "false"), out result)) throw new FormatException("Expected true or false for " + key);
        return result;
    }

    // スペルミスした指定を無視して編集可能な状態にしない。
    private static void CheckKeys(Dictionary<string, string> data, params string[] keys)
    {
        foreach (string key in data.Keys)
            if (!keys.Contains(key, StringComparer.OrdinalIgnoreCase)) throw new FormatException("Unknown GX specifier " + key);
    }

    private static string Quote(string value)
    {
        if (value.Any(c => char.IsControl(c) && c != '\n' && c != '\r' && c != '\t')) throw new FormatException("Invalid control character");
        return "\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("\n", "\\n").Replace("\r", "\\r").Replace("\t", "\\t") + "\"";
    }

    // あいまいな先頭ゼロや式を除き、C++ のフィールドと同じ幅に丸める。
    private static double Number(string token, bool integer)
    {
        token = token.Trim();
        int n;
        if (integer && Regex.IsMatch(token, @"^[+-]?(0|[1-9][0-9]*)$") && int.TryParse(token, NumberStyles.Integer, Invariant, out n)) return n;
        float f;
        if (!integer && Regex.IsMatch(token, @"^[+-]?(?:[0-9]+\.[0-9]*|\.[0-9]+|0|[1-9][0-9]*)(?:[eE][+-]?[0-9]+)?[fF]?$") &&
            float.TryParse(token.TrimEnd('F', 'f'), NumberStyles.Float, Invariant, out f) && !float.IsInfinity(f)) return f;
        throw new FormatException("Expected " + (integer ? "int32" : "float32") + " literal, got " + token);
    }

    private static string Numeric(double value)
    {
        return value.ToString("R", Invariant);
    }

    private static string FloatLiteral(double value)
    {
        return "static_cast<float32>( " + Numeric(value) + " )";
    }

    // 名前空間内を先に検索し、型名だけが同じ別の型には結びつけない。
    private string Resolve(string owner, string name)
    {
        if (name.StartsWith("::", StringComparison.Ordinal)) return name.Substring(2);
        int pos;
        while ((pos = owner.LastIndexOf("::", StringComparison.Ordinal)) >= 0)
        {
            owner = owner.Substring(0, pos);
            if (types.ContainsKey(owner + "::" + name)) return owner + "::" + name;
        }
        return name;
    }

    // 同一の生成ファイルを二つのヘッダーに割り当てない。
    public void Add(string path, string source)
    {
        foreach (var type in GXHeaderParser.Parse(path, source))
        {
            if (types.ContainsKey(type.Name)) throw Error(type, "Duplicate reflected type");
            string output = Path.GetFileNameWithoutExtension(path) + ".generated.h";
            string previous;
            if (outputs.TryGetValue(output, out previous) && previous != path) throw Error(type, "Generated header name conflicts with " + previous);
            if (type.Kind != "Enum" && type.BodyLine <= 0) throw Error(type, "Expected GXGENERATED_BODY() in class or struct");
            if (!Regex.IsMatch(source, "(?m)^[ \\t]*#[ \\t]*include[ \\t]*\"" + Regex.Escape(output) + "\""))
                throw Error(type, "Include \"" + output + "\" last in this header");
            outputs[output] = path;
            types.Add(type.Name, type);
        }
    }

    // 相対パスのリテラルだけを許し、既定値の誤りをヘッダーの行で報告する。
    private static void ParseAsset(Member member, string value)
    {
        int open = member.Type.IndexOf('<'); // 参照の中のクラス名から種類を決める。
        string native = member.Type.Substring(open + 1, member.Type.Length - open - 2);
        member.HardReference = member.Type.StartsWith("TSharedPtr<", StringComparison.Ordinal);
        if (member.HardReference && value == "nullptr") value = "";
        if (member.HardReference && value.Length != 0) throw new FormatException("TSharedPtr needs an empty default; use TAssetRef for an asset path");
        if (!string.IsNullOrEmpty(member.Source.Initializer) && value != "")
        {
            if (!Regex.IsMatch(value, "^\"[^\"\\\\]*\"$")) throw new FormatException("Expected a quoted asset path with forward slashes");
            value = value.Substring(1, value.Length - 2);
        }
        string extensions; // 既定値の拡張子はヘッダーの段階でも検査する。
        switch (native)
        {
            case "CModel": member.AssetType = "Model"; extensions = ".mv1 .fbx .obj .x .pmd .pmx .mqo .mqoz"; break;
            case "CTexture": member.AssetType = "Texture"; extensions = ".png .jpg .jpeg .bmp .tga .dds"; break;
            case "CSound": member.AssetType = "Sound"; extensions = ".wav .ogg .mp3 .wma .aac .m4a .flac .opus .mp4"; break;
            case "CWorldAsset": member.AssetType = "World"; extensions = ".gxworld"; break;
            case "CEffectAsset": member.AssetType = "Effect"; extensions = ".gxeffect"; break;
            case "CModelAnimationAsset": member.AssetType = "ModelAnimation"; extensions = ".gxmodelanim"; break;
            case "CSpriteSheet": member.AssetType = "SpriteSheet"; extensions = ".gxsprite"; break;
            case "CBlackboardAsset": member.AssetType = "Blackboard"; extensions = ".gxblackboard"; break;
            case "CStateMachineAsset": member.AssetType = "StateMachine"; extensions = ".gxstate"; break;
            case "CBehaviorTreeAsset": member.AssetType = "BehaviorTree"; extensions = ".gxbt"; break;
            default: throw new FormatException("Unsupported asset class " + native);
        }
        if (value != "")
        {
            string relative = value.StartsWith("Engine:/", StringComparison.OrdinalIgnoreCase) ? value.Substring(8) : value; // 組み込みの素材にも同じ制限を掛ける。
            foreach (string part in relative.Split('/'))
            {
                if (part.Length == 0 || part != part.Trim() || part.StartsWith(".") || part.EndsWith(".") || part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 ||
                    Regex.IsMatch(part, @"^(?:CON|AUX|PRN|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[0-9¹²³])\s*(?:\.|$)", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant))
                    throw new FormatException("Invalid asset path " + value);
            }
            if (!extensions.Split(' ').Contains(Path.GetExtension(relative), StringComparer.OrdinalIgnoreCase)) throw new FormatException("Expected a " + member.AssetType + " asset");
        }
        member.Kind = "Asset";
        member.Default = value;
        member.Expression = Quote(value);
    }

    // 型に応じて既定値を一つだけ採用する。宣言にある初期値を上書きしない。
    private Member ParseMember(GXTypeInfo type, GXMemberInfo field)
    {
        var data = field.Metadata;
        CheckKeys(data, "DisplayName", "Category", "ToolTip", "Default", "Min", "Max", "ClampMin", "ClampMax", "Step", "Delta", "EditAnywhere", "EditInstanceOnly", "VisibleAnywhere", "ReadOnly", "Hidden");
        bool visible = Flag(data, "VisibleAnywhere");
        bool edit = Flag(data, "EditAnywhere") | Flag(data, "EditInstanceOnly");
        var member = new Member {
            Source = field, Type = Resolve(type.Name, field.Type),
            DisplayName = Get(data, "DisplayName", field.Name), Category = Get(data, "Category"), ToolTip = Get(data, "ToolTip"),
            ReadOnly = Flag(data, "ReadOnly") || visible, Hidden = Flag(data, "Hidden")
        };
        if (edit && (member.Hidden || member.ReadOnly)) throw new FormatException("Conflicting edit and visibility flags");
        if (data.ContainsKey("Default") && !string.IsNullOrEmpty(field.Initializer)) throw new FormatException("Specify Default or an in-class initializer only once");
        if ((data.ContainsKey("Min") && data.ContainsKey("ClampMin")) || (data.ContainsKey("Max") && data.ContainsKey("ClampMax")) || (data.ContainsKey("Step") && data.ContainsKey("Delta"))) throw new FormatException("Duplicate range or step");
        string value = Get(data, "Default", field.Initializer ?? "").Trim();
        if (value == "{}") value = "";
        if (value.StartsWith("{") && value.EndsWith("}")) value = value.Substring(1, value.Length - 2).Trim();
        string min = Get(data, "Min", Get(data, "ClampMin", null)), max = Get(data, "Max", Get(data, "ClampMax", null));
        string step = Get(data, "Step", Get(data, "Delta", null));
        bool integer = member.Type == "int32" || member.Type == "int";
        bool scalar = integer || member.Type == "float" || member.Type == "float32";
        if (!scalar && (min != null || max != null)) throw new FormatException("Min/Max need a scalar");
        if (step != null)
        {
            member.Step = Number(step, false);
            if (!(member.Step > 0) || (!scalar && member.Type != "FVector3")) throw new FormatException("Step needs a positive number and a numeric field");
        }
        if (member.Type.StartsWith("TAssetRef<", StringComparison.Ordinal) || member.Type.StartsWith("TSharedPtr<", StringComparison.Ordinal))
        {
            ParseAsset(member, value);
        }
        else if (scalar)
        {
            member.Kind = integer ? "Int" : "Float";
            member.Min = min != null ? Number(min, integer) : (integer ? (double)int.MinValue : -float.MaxValue);
            member.Max = max != null ? Number(max, integer) : (integer ? (double)int.MaxValue : float.MaxValue);
            double initial = Number(value.Length == 0 ? "0" : value, integer);
            if (initial < member.Min || initial > member.Max) throw new FormatException("Default outside range");
            member.Default = integer ? (object)(int)initial : initial;
            // float だけを使うヘッダーではフレームワークの型別名を要求しない。
            member.Expression = integer ? Numeric(initial) : "static_cast<" + member.Type + ">( " + Numeric(initial) + " )";
        }
        else if (member.Type == "bool")
        {
            if (value != "" && value != "true" && value != "false") throw new FormatException("Expected boolean literal");
            member.Kind = "Bool";
            member.Default = value == "true";
            member.Expression = value == "true" ? "true" : "false";
        }
        else if (member.Type == "FVector3")
        {
            value = Regex.Replace(value, "^FVector3", "").Trim();
            if ((value.StartsWith("(") && value.EndsWith(")")) || (value.StartsWith("{") && value.EndsWith("}"))) value = value.Substring(1, value.Length - 2);
            var axes = (value == "" ? "0,0,0" : value).Split(',').Select(axis => Number(axis, false)).ToArray();
            if (axes.Length != 3) throw new FormatException("Expected three vector components");
            member.Kind = "Vector3";
            member.Default = axes;
            member.Expression = "FVector3( " + string.Join(", ", axes.Select(FloatLiteral)) + " )";
        }
        else
        {
            GXTypeInfo nested;
            if (!types.TryGetValue(member.Type, out nested) || nested.Kind == "Class") throw new FormatException("Unsupported property type " + field.Type);
            member.Nested = nested;
            if (nested.Kind == "Struct")
            {
                if (value != "") throw new FormatException("Specify defaults on the struct members");
                member.Kind = "Struct";
                member.Expression = "";
            }
            else
            {
                int scope = value.LastIndexOf("::", StringComparison.Ordinal);
                if (scope >= 0 && Resolve(type.Name, value.Substring(0, scope)) != member.Type) throw new FormatException("Wrong enum type");
                string name = scope < 0 ? value : value.Substring(scope + 2);
                var option = nested.Values.FirstOrDefault(v => v.Name == name || v.Value.ToString(Invariant) == name || value == "");
                if (option == null) throw new FormatException("Unknown enum default " + value);
                member.Kind = "Int";
                member.Default = option.Value;
                member.Expression = "::" + member.Type + "::" + option.Name;
                member.Min = nested.Values.Min(v => v.Value);
                member.Max = nested.Values.Max(v => v.Value);
            }
        }
        return member;
    }

    // 宣言順によらず型を解決する。既定値の矛盾は C++ コンパイル前に通知する。
    public void ResolveTypes()
    {
        foreach (var type in types.Values)
        {
            try
            {
                CheckKeys(type.Metadata, "DisplayName", "ToolTip");
                type.Parent = Resolve(type.Name, type.Parent);
                if (type.Kind == "Enum" && (type.Values.Count == 0 || type.Values.Select(v => v.Value).Distinct().Count() != type.Values.Count))
                    throw new FormatException("Enum needs unique values");
                foreach (var option in type.Values) CheckKeys(option.Metadata, "DisplayName");
                members.Add(type.Name, new List<Member>());
            }
            catch (FormatException e) { throw Error(type, e.Message); }
            foreach (var field in type.Members)
            {
                try { members[type.Name].Add(ParseMember(type, field)); }
                catch (FormatException e) { throw Error(type, field.Name + ": " + e.Message, field.Line); }
            }
        }
        foreach (var type in types.Values)
        {
            var fields = Flatten(type, new HashSet<string>(), "", "", false, false, true).ToList();
            var names = new HashSet<string>(StringComparer.Ordinal);
            foreach (var entry in fields)
                if (!names.Add((string)entry["Name"])) throw Error(type, "Duplicate inherited property " + entry["Name"]);
        }
    }

    // 数値に欠番があっても、一覧に表示する名前と保存する整数の対応は変えない。
    private static object[] Options(GXTypeInfo type)
    {
        return type.Values.Select(v => (object)new { Name = v.Name, Value = v.Value, DisplayName = Get(v.Metadata, "DisplayName", v.Name) }).ToArray();
    }

    // 構造体は詳細欄に展開する。クラスの継承順は配置候補を作るときに確定する。
    private IEnumerable<Dictionary<string, object>> Flatten(GXTypeInfo type, HashSet<string> path, string prefix, string group, bool locked, bool hidden, bool parents)
    {
        if (!path.Add(type.Name) || path.Count > 32) throw Error(type, "Cyclic or too deeply nested type");
        if (parents && types.ContainsKey(type.Parent))
            foreach (var inherited in Flatten(types[type.Parent], path, prefix, group, locked, hidden, true)) yield return inherited;
        foreach (var field in members[type.Name])
        {
            string name = prefix + field.Source.Name;
            string category = string.Join("|", new[] { group, field.Category }.Where(s => s.Length > 0));
            if (field.Kind == "Struct")
            {
                string section = category.Length == 0 ? field.DisplayName : category + "|" + field.DisplayName;
                foreach (var child in Flatten(field.Nested, path, name + ".", section, locked || field.ReadOnly, hidden || field.Hidden, true))
                    yield return child;
                continue;
            }
            var item = new Dictionary<string, object> {
                { "Name", name }, { "Type", field.Kind }, { "NativeType", field.Type }, { "Default", field.Default },
                { "DisplayName", field.DisplayName }, { "Category", category }, { "ToolTip", field.ToolTip },
                { "ReadOnly", locked || field.ReadOnly }, { "Hidden", hidden || field.Hidden }
            };
            if (field.Kind == "Int") { item.Add("Min", (int)field.Min); item.Add("Max", (int)field.Max); }
            if (field.Kind == "Float") { item.Add("Min", field.Min); item.Add("Max", field.Max); }
            if (field.Kind == "Asset") item.Add("AssetType", field.AssetType);
            // 展開後も構造体の型を残す。同じ名前のメンバーを持つ別の部品と取り違えない。
            if (type.Kind == "Struct") item.Add("DeclaringStruct", type.Name);
            if (field.Step > 0) item.Add("Step", field.Step);
            if (field.Nested != null) item.Add("EnumValues", Options(field.Nested));
            yield return item;
        }
        path.Remove(type.Name);
    }

    // 構造体を展開した葉にも、その構造体をメンバーに持つクラスの完全修飾名を残す。
    private Dictionary<string, object>[] RecordProperties(GXTypeInfo type)
    {
        var properties = Flatten(type, new HashSet<string>(), "", "", false, false, false).ToArray(); // クラスの継承を合成する前の宣言だけを扱う。
        if (type.Kind == "Class")
        {
            foreach (var property in properties)
            {
                property.Add("DeclaringClass", type.Name);
            }
        }
        return properties;
    }

    // クラス自身で公開した項目を渡す。構造体内の継承項目も含める。
    public object[] Records()
    {
        return types.Values.Select(t => (object)new {
            Name = t.Name, Parent = t.Parent, Kind = t.Kind, DisplayName = Get(t.Metadata, "DisplayName", t.Name),
            ToolTip = Get(t.Metadata, "ToolTip"), Properties = RecordProperties(t),
            EnumValues = Options(t)
        }).ToArray();
    }

    // 宣言元のクラスだけが生成処理に非公開メンバーへのアクセスを許す。
    private string Body(GXTypeInfo type)
    {
        var initializers = members[type.Name].Where(m => string.IsNullOrEmpty(m.Source.Initializer) && m.Kind != "Struct" && !m.HardReference)
            .Select(m => m.Source.Name + "( " + m.Expression + " )").ToList();
        string result = "friend struct ::FGXGeneratedAccess;";
        if (initializers.Count > 0)
        {
            string local = type.Name.Split(':').Last();
            result += " public: " + local + "() : " + string.Join(", ", initializers) + " {}";
            if (type.Kind == "Class") result += " private:";
        }
        return result;
    }

    // 列挙型の初期値を整数で保持し、書き込み先の型はメンバーへのポインターから得る。
    private static string Property(GXTypeInfo type, Member m)
    {
        string arguments = Quote(m.Source.Name) + ", " + Quote(m.Type) + ", ";
        if (m.Kind != "Struct")
        {
            string initial = m.Nested != null ? Numeric((int)m.Default) : m.Expression;
            arguments += "FWorldProp::Make" + m.Kind + "( " + Quote(m.Source.Name) + ", " + initial + " ), " + Numeric(m.Min) + ", " + Numeric(m.Max) + ", ";
        }
        arguments += Quote(m.DisplayName) + ", " + Quote(m.Category) + ", " + Quote(m.ToolTip) + ", ";
        if (m.Kind != "Struct") arguments += FloatLiteral(m.Step) + ", ";
        arguments += (m.ReadOnly ? "true" : "false") + ", " + (m.Hidden ? "true" : "false") + ", &::" + type.Name + "::" + m.Source.Name;
        if (m.Kind == "Asset") arguments += ", " + Quote(m.AssetType);
        return "Type." + (m.Kind == "Struct" ? "AddStruct" : "AddProperty") + "( " + arguments + " );";
    }

    // 変更のない生成物の時刻を保ち、通常の関数編集でほかの翻訳単位を再コンパイルしない。
    private static void Save(string path, StringBuilder text)
    {
        string body = text.ToString();
        if (!File.Exists(path) || File.ReadAllText(path) != body) File.WriteAllText(path, body, new UTF8Encoding(true));
    }

    // DLL 側はクラス宣言だけを使う。型登録とデータへの参照は本体に置く。
    public void Generate(string directory, bool host)
    {
        Directory.CreateDirectory(directory);
        foreach (var file in outputs)
        {
            var header = new StringBuilder();
            header.AppendLine("// SPDX-License-Identifier: MIT").AppendLine("#pragma once");
            header.AppendLine("#include \"Library/Framework/Reflection/GXMacros.h\"");
            if (types.Values.Any(t => t.File == file.Value && members[t.Name].Any(m => m.Kind == "Asset")))
                header.AppendLine("#include \"Library/Framework/Asset/AssetRef.h\"");
            string scope = "GX_F" + BitConverter.ToString(Encoding.UTF8.GetBytes(file.Key)).Replace("-", "");
            header.AppendLine("#undef GX_CURRENT_FILE_ID").AppendLine("#define GX_CURRENT_FILE_ID " + scope);
            foreach (var type in types.Values.Where(t => t.File == file.Value && t.Kind != "Enum"))
                header.AppendLine("#define " + scope + "_" + type.BodyLine + "_BODY " + Body(type));
            Save(Path.Combine(directory, file.Key), header);
        }
        if (!host) return;
        var code = new StringBuilder();
        code.AppendLine("// SPDX-License-Identifier: MIT");
        if (types.Count > 0)
        {
            code.AppendLine("#include \"Library/Framework/Reflection/GXReflection.h\"");
            foreach (string file in outputs.Values.OrderBy(s => s, StringComparer.Ordinal)) code.AppendLine("#include \"" + file + "\"");
            code.AppendLine("struct FGXGeneratedAccess").AppendLine("{").AppendLine("\tstatic bool RegisterTypes()").AppendLine("\t{");
            foreach (var type in types.Values)
            {
                code.AppendLine("\t\t{");
                code.AppendLine("\t\t\tFGXType Type( EGXTypeKind::" + type.Kind + ", " + Quote(type.Name) + ", " + Quote(type.Parent) + ", " + Quote(Get(type.Metadata, "DisplayName", type.Name)) + ", " + Quote(Get(type.Metadata, "ToolTip")) + " );");
                foreach (var item in type.Values)
                {
                    code.AppendLine("\t\t\tstatic_assert( static_cast<int64>( ::" + type.Name + "::" + item.Name + " ) == " + item.Value + " );");
                    code.AppendLine("\t\t\tType.AddEnumValue( " + Quote(item.Name) + ", " + item.Value + ", " + Quote(Get(item.Metadata, "DisplayName", item.Name)) + " );");
                }
                foreach (var field in members[type.Name]) code.AppendLine("\t\t\t" + Property(type, field));
                string args = "::" + type.Name + (types.ContainsKey(type.Parent) ? ", ::" + type.Parent : "");
                code.AppendLine("\t\t\tNGXReflection::Register<" + args + ">( MoveTemp( Type ) );");
                code.AppendLine("\t\t}");
            }
            code.AppendLine("\t\treturn true;").AppendLine("\t}").AppendLine("};");
            code.AppendLine("static const bool GRegisteredGXTypes = FGXGeneratedAccess::RegisterTypes();");
        }
        Save(Path.Combine(directory, "GXReflection.generated.cpp"), code);
    }
}
