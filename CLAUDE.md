# Claude への案内

コードの書き方は [Docs/DEVELOPMENT.md](Docs/DEVELOPMENT.md) の「コードとコメント」が正本です。ここには、読んだだけでは分からない約束と、確かめ方だけを書きます。

## ブランチとコミット

- 作業もプッシュも `Dx12` に直接行います。新しいブランチは作りません。セッションが別の作業ブランチを指定していても、`Dx12` を使います。
- プルリクエストは、頼まれたときだけ作ります。履歴の強制的な書き換えはしません。
- 件名は `feat:`・`fix:`・`refactor:`・`other:` のどれかと、変化が分かる日本語 1 行です。変更のまとまりごとに分けます。
- プッシュの前に `pwsh -NoProfile -File Tools/CheckCommitMessages.ps1 -Base origin/Dx12` を通します。

## 変更したら確かめること

次の 4 つは Linux の `pwsh` でも動きます。

```powershell
pwsh -NoProfile -File Tools/CheckInterfaceDependencies.ps1
pwsh -NoProfile -File Tools/CheckGameRenderDependencies.ps1
pwsh -NoProfile -File Tools/CheckDX12Architecture.ps1
pwsh -NoProfile -File Tools/UpdateBackendCompatibility.ps1 -Check
```

- 最後の検査は、ソースの行番号がずれただけでも失敗します。`-Check` なしで実行して互換表を作り直し、差分を見てからコミットします。
- 画面を変えたら、エディターを実際に動かし、日本語の表示で確かめます。
- Linux の環境では、MSVC でのビルド、Windows の実機、DX12 の実 GPU は確かめられません。確かめていないことは、報告に必ず書きます。

## 見落としやすいこと

- 自作の h・cpp・inl・ps1 は UTF-8 BOM と CRLF です。`sed -i` などで崩さず、コミットの前に確かめます。
- ファイルを足したら `Build/mazigatiDX.vcxproj` と `.filters` の両方に登録します。Linux では `GenerateProjectFiles` を使わず、手で足します（余計な差分が大量に出ます）。
- エディターの文字は `NEditorCulture::Text( "日本語", "English" )` で書きます。ウィンドウやポップアップの名前には `###識別子` を付けます。保存するデータの名前は訳しません。
- `Library/Framework` の検証の文は、ログと自己確認が読むので変えず、日本語は `JapaneseMessage` に足します。
- 文章では「版」ではなく「バージョン」と書きます。
- 機能や操作を変えたら、`Docs` の該当する文書と `Docs/CHANGELOG.md` も直します。

## 進め方

- 報告は日本語で、できたこと・確かめたこと・確かめていないことを分けて書きます。
- 頼まれた範囲の外で直したいものを見つけたら、手を付けずに最後に知らせます。
