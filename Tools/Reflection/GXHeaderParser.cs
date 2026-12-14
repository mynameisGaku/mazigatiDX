// SPDX-License-Identifier: MIT
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

// ヘッダーで公開した型。生成するコードと詳細パネルが同じ情報を使う。
public sealed class GXTypeInfo
{
    public string Kind; // Class、Struct、Enum のいずれか。
    public string Name; // 名前空間を含めた宣言名。
    public string Parent = ""; // 最初の基底型。修飾は宣言どおりに残す。
    public string File; // ゲームからの相対パス。
    public int Line; // 公開指定の開始行。
    public int BodyLine; // 生成コードを差し込む行。指定なしは 0。
    public Dictionary<string, string> Metadata; // 型全体の指定。
    public List<GXMemberInfo> Members = new List<GXMemberInfo>(); // 型自身で公開した変数を宣言順に保持する。
    public List<GXEnumInfo> Values = new List<GXEnumInfo>(); // 列挙値を宣言順に保持する。
}

// ゲームの初期化と個体ごとの編集に使う変数の宣言。
public sealed class GXMemberInfo
{
    public string Name; // 保存時の識別子。
    public string Type; // ヘッダーに書いた型名。
    public string Initializer = ""; // 等号を除く初期値。波括弧は残す。
    public int Line; // GXPROPERTY の開始行。
    public Dictionary<string, string> Metadata; // 変数ごとの指定。
}

// 名前と整数値を分けて持ち、間隔の空いた列挙値にも対応する。
public sealed class GXEnumInfo
{
    public string Name; // 型の修飾を含まない列挙名。
    public int Value; // 省略時は直前の値に 1 を足す。
    public Dictionary<string, string> Metadata; // GXMETA の指定。
}

// 反射対象の宣言だけを読む。C++ の式の実行やプリプロセッサの展開は行わない。
public static class GXHeaderParser
{
    // 相対パスとヘッダー本文を渡す。解釈できない公開宣言にはファイルと行を付けて失敗する。
    public static GXTypeInfo[] Parse(string relative, string source)
    {
        return new Reader(relative, source).ReadTypes();
    }

    // 引用符内の区切りや改行を文法上の記号と混同しないための読み取り単位。
    private struct Token
    {
        public string Text; // C++ の表記を維持した文字列。
        public int Line; // 先頭を 1 とした物理行番号。
    }

    // ヘッダーごとに独立した位置と名前空間を持つ。
    private sealed class Reader
    {
        private readonly string file; // エラーを元のファイルに対応付ける。
        private readonly List<Token> tokens = new List<Token>(); // コメントと空白を除いた記号列。
        private int index; // 次に読む記号の位置。
        private string Current { get { return tokens[index].Text; } }
        private int Line { get { return tokens[index].Line; } }
        private static readonly Regex Identifier = new Regex(@"^[A-Za-z_][A-Za-z_0-9]*$"); // 登録名に使える範囲。

        // コメント、引用符、生文字列、マクロ定義を公開指定より先に判別する。
        public Reader(string relative, string source)
        {
            file = relative;
            string text = source.Replace("\r\n", "\n").Replace('\r', '\n'); // 行番号を OS に依存させない。
            int line = 1; // 読み取り中の行。
            int pos = 0; // 先頭からの文字数。
            while (pos < text.Length)
            {
                int start = pos; // 今の記号の開始位置。
                char c = text[pos++]; // 先頭の文字で種類を分ける。
                bool skip = false; // 読み捨てる範囲でも行数は加算する。
                if (Char.IsWhiteSpace(c) || c == '\uFEFF')
                {
                    skip = true;
                }
                else if (c == '#' || (c == '/' && pos < text.Length && text[pos] == '/'))
                {
                    skip = true;
                    while (pos < text.Length && (text[pos] != '\n' || text[pos - 1] == '\\'))
                    {
                        ++pos;
                    }
                }
                else if (c == '/' && pos < text.Length && text[pos] == '*')
                {
                    skip = true;
                    int end = text.IndexOf("*/", pos + 1, StringComparison.Ordinal); // ブロックコメントの終わり。
                    if (end < 0)
                    {
                        throw Error(line, "コメントの終端 */ が必要です");
                    }
                    pos = end + 2;
                }
                else if (c == '"' || c == '\'')
                {
                    while (pos < text.Length && text[pos] != c && text[pos] != '\n')
                    {
                        if (text[pos] == '\\')
                        {
                            ++pos;
                        }
                        ++pos;
                    }
                    if (pos >= text.Length || text[pos] != c)
                    {
                        throw Error(line, "引用符が閉じていません");
                    }
                    ++pos;
                }
                else if (Char.IsLetterOrDigit(c) || c == '_')
                {
                    while (pos < text.Length && (Char.IsLetterOrDigit(text[pos]) || text[pos] == '_' || (Char.IsDigit(c) && text[pos] == '\'')))
                    {
                        ++pos;
                    }
                    if (pos < text.Length && text[pos] == '"' && text[pos - 1] == 'R' && Regex.IsMatch(text.Substring(start, pos - start), @"^(?:u8|u|U|L)?R$"))
                    {
                        int open = text.IndexOf('(', pos + 1); // 生文字列の独自の区切りを取り出す。
                        if (open < 0 || open - pos > 17)
                        {
                            throw Error(line, "生文字列の開始が不正です");
                        }
                        string marker = ")" + text.Substring(pos + 1, open - pos - 1) + "\""; // 対応する終端だけを使う。
                        int end = text.IndexOf(marker, open + 1, StringComparison.Ordinal); // 本文中の引用符やコメントは無視する。
                        if (end < 0)
                        {
                            throw Error(line, "生文字列が閉じていません");
                        }
                        pos = end + marker.Length;
                    }
                }
                else if (c == ':' && pos < text.Length && text[pos] == ':')
                {
                    ++pos;
                }
                if (!skip)
                {
                    tokens.Add(new Token { Text = text.Substring(start, pos - start), Line = line });
                }
                for (int i = start; i < pos; ++i)
                {
                    if (text[i] == '\n')
                    {
                        ++line;
                    }
                }
            }
            tokens.Add(new Token { Text = "", Line = line });
        }

        // Visual Studio の出力から宣言位置へ移動できる形にする。
        private FormatException Error(int line, string message)
        {
            return new FormatException(file + "(" + line + "): " + message);
        }

        // 期待する記号だけを消費し、一致しない場合は読み取り位置を保つ。
        private bool Take(string text)
        {
            if (Current != text)
            {
                return false;
            }
            ++index;
            return true;
        }

        // 必須の区切りを検査し、宣言の途中で終わった場合も位置を示す。
        private void Expect(string text)
        {
            if (!Take(text))
            {
                throw Error(Line, "'" + text + "' が必要です");
            }
        }

        // 宣言名として安全に生成コードへ渡せる 1 語を読む。
        private string Name()
        {
            if (!Identifier.IsMatch(Current))
            {
                throw Error(Line, "識別子が必要です");
            }
            return tokens[index++].Text;
        }

        // C++ の名前空間区切りを保持する。
        private string TypeName()
        {
            string name = (Take("::") ? "::" : "") + Name(); // 最初の識別子。
            while (Take("::"))
            {
                name += "::" + Name();
            }
            return name;
        }

        // 公開指定と同名の関数・変数を区別するため、呼び出しの形だけを拾う。
        private bool IsMacro(string name)
        {
            return Current == name && tokens[index + 1].Text == "(";
        }

        // クラス、構造体、列挙型に対応するマクロ名を判定する。
        private bool IsType()
        {
            return IsMacro("GXCLASS") || IsMacro("GXSTRUCT") || IsMacro("GXENUM");
        }

        // 対象外の場所に書かれた公開指定を黙って捨てない。
        private void CheckPosition()
        {
            if (IsType() || IsMacro("GXPROPERTY") || IsMacro("GXGENERATED_BODY") || IsMacro("GXMETA"))
            {
                throw Error(Line, Current + " をこの位置に記述できません");
            }
        }

        // 引数や初期値の括弧を照合する。文字列内にある括弧は別の記号にならない。
        private string Expression(string end)
        {
            var value = new StringBuilder(); // 元の並びを保持し、空白とコメントを取り除く。
            var close = new Stack<string>(); // 内側にあるコンマは値の一部。
            while (Current != "" && (close.Count != 0 || (Current != end && Current != ",")))
            {
                if (Current == "(")
                {
                    close.Push(")");
                }
                else if (Current == "{")
                {
                    close.Push("}");
                }
                else if (Current == "[")
                {
                    close.Push("]");
                }
                else if (Current == ")" || Current == "}" || Current == "]")
                {
                    if (close.Count == 0 || close.Pop() != Current)
                    {
                        throw Error(Line, "括弧が対応していません");
                    }
                }
                else if (Current == ";" || Current == "=")
                {
                    throw Error(Line, "値または区切りが不正です");
                }
                if (value.Length > 0 && (Char.IsLetterOrDigit(Current[0]) || Current[0] == '_') && (Char.IsLetterOrDigit(value[value.Length - 1]) || value[value.Length - 1] == '_'))
                {
                    throw Error(Line, "値の間に区切りが必要です");
                }
                value.Append(tokens[index++].Text);
            }
            if (value.Length == 0 || close.Count != 0)
            {
                throw Error(Line, "値が空か、括弧が閉じていません");
            }
            return value.ToString();
        }

        // 文字列の引用符を外し、引用符や改行などを実際の表示文字に変換する。
        private string MetadataValue()
        {
            if (!Current.StartsWith("\"", StringComparison.Ordinal))
            {
                return Expression(")");
            }
            string quoted = tokens[index++].Text; // 先頭と末尾の引用符は字句解析で検査済み。
            try
            {
                return Regex.Unescape(quoted.Substring(1, quoted.Length - 2));
            }
            catch (ArgumentException)
            {
                throw Error(tokens[index - 1].Line, "文字列中のエスケープが不正です");
            }
        }

        // 単独のフラグは真、meta の中の指定は外側と同じ階層にまとめる。
        private Dictionary<string, string> Metadata(Dictionary<string, string> entries = null)
        {
            bool nested = entries != null; // meta の内側での再帰的な meta 指定は認めない。
            if (!nested)
            {
                entries = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            }
            Expect("(");
            while (!Take(")"))
            {
                int line = Line; // 同名の指定があれば 2 件目の位置を報告する。
                string key = Name(); // 設定名。
                bool assigned = Take("="); // 単独フラグと値指定を区別する。
                if (key.Equals("meta", StringComparison.OrdinalIgnoreCase))
                {
                    if (nested || !assigned)
                    {
                        throw Error(line, "meta=(...) の形式で指定してください");
                    }
                    Metadata(entries);
                }
                else
                {
                    if (entries.ContainsKey(key))
                    {
                        throw Error(line, "指定が重複しています: " + key);
                    }
                    entries.Add(key, assigned ? MetadataValue() : "true");
                }
                if (Current != ")")
                {
                    Expect(",");
                }
            }
            return entries;
        }

        // 公開する型をヘッダー内の宣言順で返す。通常の関数の中は探索しない。
        public GXTypeInfo[] ReadTypes()
        {
            var result = new List<GXTypeInfo>(); // 同じヘッダーの複数の型を保持する。
            var names = new HashSet<string>(StringComparer.Ordinal); // 名前空間を含めて比較する。
            var bodies = new HashSet<int>(); // 同じ行のマクロから同じ生成名を作らない。
            var scopes = new Stack<string>(); // 名前空間の外側へ戻るための修飾名。
            string prefix = ""; // 名前空間があれば末尾の :: を含める。
            while (Current != "")
            {
                if (Take("namespace"))
                {
                    string name = Identifier.IsMatch(Current) ? TypeName() : ""; // 別名宣言は名前空間を開かない。
                    if (Take("{"))
                    {
                        scopes.Push(prefix);
                        prefix = prefix == null || name == "" ? null : prefix + name + "::";
                    }
                }
                else if (Take("}"))
                {
                    if (scopes.Count == 0)
                    {
                        throw Error(tokens[index - 1].Line, "対応する名前空間がありません");
                    }
                    prefix = scopes.Pop();
                }
                else if (IsType())
                {
                    if (prefix == null)
                    {
                        throw Error(Line, "無名名前空間に公開型は置けません");
                    }
                    GXTypeInfo type = ReadType(prefix); // 完全修飾名で同じ型の再定義を検出する。
                    if (!names.Add(type.Name))
                    {
                        throw Error(type.Line, "型が重複しています: " + type.Name);
                    }
                    if (type.BodyLine != 0 && !bodies.Add(type.BodyLine))
                    {
                        throw Error(type.BodyLine, "GXGENERATED_BODY は別の行に記述してください");
                    }
                    result.Add(type);
                }
                else
                {
                    SkipOrdinary();
                }
            }
            if (scopes.Count != 0)
            {
                throw Error(Line, "名前空間が閉じていません");
            }
            return result.ToArray();
        }

        // 対象外の宣言と関数本体を読み飛ばす。内側の GX 指定は位置違いとして報告する。
        private void SkipOrdinary()
        {
            int depth = 0; // 波括弧の内側を一つのまとまりとして飛ばす。
            do
            {
                if (Current == "")
                {
                    throw Error(Line, "波括弧が閉じていません");
                }
                CheckPosition();
                if (Current == "{")
                {
                    ++depth;
                }
                if (Current == "}")
                {
                    --depth;
                }
                ++index;
            }
            while (depth > 0);
        }

        // 型の種類、最初の基底型と本体を順に読む。
        private GXTypeInfo ReadType(string prefix)
        {
            var type = new GXTypeInfo { File = file, Line = Line }; // 生成時のエラーも元の位置へ戻せる。
            type.Kind = Take("GXCLASS") ? "Class" : Take("GXSTRUCT") ? "Struct" : "Enum";
            if (type.Kind == "Enum")
            {
                Expect("GXENUM");
            }
            type.Metadata = Metadata();
            Expect(type.Kind.ToLowerInvariant());
            if (type.Kind == "Enum" && !Take("class"))
            {
                Take("struct");
            }
            if (Current.EndsWith("_API", StringComparison.Ordinal) && Identifier.IsMatch(tokens[index + 1].Text))
            {
                ++index;
            }
            type.Name = prefix + Name();
            if (type.Kind != "Enum")
            {
                Take("final");
            }
            if (Take(":"))
            {
                if (type.Kind == "Enum")
                {
                    TypeName();
                }
                else
                {
                    do
                    {
                        while (Current == "virtual" || Current == "public" || Current == "private" || Current == "protected")
                        {
                            ++index;
                        }
                        string parent = TypeName(); // 追加のインターフェースは生成クラスの継承元にしない。
                        if (type.Parent.Length == 0)
                        {
                            type.Parent = parent;
                        }
                    }
                    while (Take(","));
                }
            }
            Expect("{");
            if (type.Kind == "Enum")
            {
                ReadValues(type);
            }
            else
            {
                ReadMembers(type);
            }
            Expect(";");
            return type;
        }

        // 公開された単一の変数と生成指定を読む。メソッド、配列や複数宣言は受理しない。
        private void ReadMembers(GXTypeInfo type)
        {
            var names = new HashSet<string>(StringComparer.Ordinal); // 個体に保存するキーの重複を防ぐ。
            while (!Take("}"))
            {
                if (IsMacro("GXGENERATED_BODY"))
                {
                    if (type.BodyLine != 0)
                    {
                        throw Error(Line, "GXGENERATED_BODY が重複しています");
                    }
                    type.BodyLine = Line;
                    ++index;
                    Expect("(");
                    Expect(")");
                }
                else if (IsMacro("GXPROPERTY"))
                {
                    var member = new GXMemberInfo { Line = Line }; // メンバーを対象の型だけに所属させる。
                    ++index;
                    member.Metadata = Metadata();
                    member.Type = TypeName();
                    // アセット参照の実型を保持する。任意の式や複数のテンプレート引数は解釈しない。
                    if ((member.Type == "TAssetRef" || member.Type == "TSharedPtr") && Take("<"))
                    {
                        Take("class");
                        member.Type += "<" + TypeName() + ">";
                        Expect(">");
                    }
                    member.Name = Name();
                    if (!names.Add(member.Name))
                    {
                        throw Error(member.Line, "変数が重複しています: " + member.Name);
                    }
                    if (Take("=") || Current == "{")
                    {
                        member.Initializer = Expression(";");
                    }
                    Expect(";");
                    type.Members.Add(member);
                }
                else
                {
                    SkipOrdinary();
                }
            }
        }

        // 列挙値には符号付きの十進整数または十六進整数を使う。計算式はコンパイラーに渡す前に拒否する。
        private int Integer()
        {
            bool negative = Take("-"); // int の最小値も受け付けるため絶対値は広い整数で読む。
            if (!negative)
            {
                Take("+");
            }
            bool hex = Current.StartsWith("0x", StringComparison.OrdinalIgnoreCase); // 基数を明示した整数。
            string digits = hex ? Current.Substring(2) : Current; // 接頭辞を取り除いた数値。
            long value; // 変換後に 32 ビットの範囲を検証する。
            if ((!hex && digits.Length > 1 && digits[0] == '0') || !Int64.TryParse(digits, hex ? NumberStyles.HexNumber : NumberStyles.None, CultureInfo.InvariantCulture, out value) || value < 0 || value > (negative ? 2147483648L : Int32.MaxValue))
            {
                throw Error(Line, "列挙値には int32 の範囲の整数が必要です");
            }
            ++index;
            return (int)(negative ? -value : value);
        }

        // 整数値と GXMETA を各列挙名に結び付ける。
        private void ReadValues(GXTypeInfo type)
        {
            var names = new HashSet<string>(StringComparer.Ordinal); // 列挙型の中の名前。
            var values = new HashSet<int>(); // 詳細パネルで同じ数値になる選択肢を作らない。
            long next = 0; // 省略した場合に次に割り当てる整数値。
            while (!Take("}"))
            {
                int line = Line; // 列挙子を宣言した行。
                string name = Name(); // 画面の表示名とは独立した識別子。
                if (Take("="))
                {
                    next = Integer();
                }
                if (next > Int32.MaxValue || !names.Add(name) || !values.Add((int)next))
                {
                    throw Error(line, "列挙名または値が重複しているか範囲外です: " + name);
                }
                var data = Take("GXMETA") ? Metadata() : new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase); // 個別指定がない場合も空の一覧を渡す。
                type.Values.Add(new GXEnumInfo { Name = name, Value = (int)next++, Metadata = data });
                if (Current != "}")
                {
                    Expect(",");
                }
            }
        }
    }
}
