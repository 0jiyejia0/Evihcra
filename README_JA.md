<p align="center"><a href="README.md">简体中文</a> · <b>日本語</b> · <a href="README_KO.md">한국어</a> · <a href="README_EN.md">English</a> · <a href="README_FR.md">Français</a> · <a href="README_RU.md">Русский</a> · <a href="README_AR.md">العربية</a> · <a href="README_TR.md">Türkçe</a></p>

<p align="center"><img src="docs/images/icon.png" width="112" height="112" alt="Evihcra のアイコン" /></p>

<h1 align="center">不压缩包 · Evihcra</h1>

<p align="center"><b>ファイルを大きくしても、普通に展開できます。</b><br/>無意味な水増しなし。標準アーカイブ形式を使用し、処理はすべてローカル。ネイティブ Windows UI と CLI を備えています。</p>

## 📥 ダウンロード

- [GitHub Releases · v0.1.3](https://github.com/Henglie/Evihcra/releases/tag/v0.1.3)
- Windows x64 / x86 / ARM64、Linux x64 CLI、macOS Universal、Android テストパッケージ。完全パッケージは Evihcra 自身でエンコードし、前の 5 パッケージは約 **10 MiB**。3 ABI の Android APK 自体が 10 MiB を超えるため、Android 完全パッケージは約 **24 MiB**。`SHA256SUMS.txt` を添付。[macOS ビルド状況](https://github.com/Henglie/Evihcra/actions/workflows/macos.yml)。
- [Baidu Netdisk](https://pan.baidu.com/s/1EH207Hm-uszWzZke2Tq7gg?pwd=0000) · 抽出コード：`0000`
- [Quark Drive](https://pan.quark.cn/s/886145399d4d)

<p align="center"><img src="docs/images/main-en.png" width="96%" alt="目標比率 300% で ZIP を作成する Evihcra（英語 UI）" /></p>

## ✨ できること

- ファイルやフォルダーから**元データより大きなアーカイブ**を作成。通常の展開ソフトで元のファイルに戻せます。
- `300%` などの目標比率または `10 MiB` などの目標サイズを指定し、到達可能な結果を確認してから作成。
- 「最大化」で、現在のエンコードテンプレートの「非効率さ」を最大限に活用。DEFLATE は 1 バイトごとに 1 ブロック、各ブロックに RFC 1951 が許す最大幅の動的ヘッダーを使い、生ストリームで約 **28950%**（GZIP 複数 Member 連結で約 **31000%**）。XZ は 1 バイトごとに SHA-256 チェック付き 4 フィルター独立 Stream で約 **11200%**。7z LZMA2 は 1 バイトごとに LZMA 符号化チャンク 1 個で約 **1200%**。Bloatli レベル 11 は最大 **96250%**、BZip2 は 6 組のドミノ連鎖表で約 **522300%**（[圧縮率上下限の数学的証明（英語）](docs/BOUNDS_PROOF_EN.md)）。
- 読み書きと暗号化はストリーミング処理。入力・出力サイズ、メンバー数、ブロック数に既定の上限はなく、大きな ZIP は自動的に ZIP64 を使用。
- ZIP、7z、gzip、zlib、XZ、およびフォルダー用の TAR 組み合わせ形式を作成。
- ZIP AES-256、ZipCrypto、7z AES-256 によるパスワード保護。
- CLI でサイズ見積もり、作成、JSON 出力、厳密な比率許容誤差を指定。スクリプトや AI ツールからも利用可能。
- docx / xlsx / pptx の内部 ZIP を再エンコード。各パーツの内容を保ち、元の文書形式のまま開けます。
- UI と CLI は中国語・日本語・韓国語・英語・フランス語・ロシア語・アラビア語・トルコ語に対応。アラビア語は RTL レイアウト。

エンコードのオーバーヘッド研究、アーカイブのテストデータ作成、ハフマン符号の実験に。単にファイルを放り込んで、どこまで大きくなるか眺めるのもありです。増えた分のディスク容量は、本当に消費します。😂

## 🚀 使い方

1. **Evihcra.exe** を開きます。
2. ファイル／フォルダー追加ボタン、またはウィンドウへのドラッグ＆ドロップで入力を追加。
3. 右側で形式、目標（`%` 比率またはバイト単位サイズ）、パスワード保護方式を選択。
4. 下部で、まだ存在しない出力ファイル名を指定。
5. サイズ見積もりボタンで元サイズ、出力サイズ、実際の比率を確認。
6. 作成ボタンを押し、完了したら出力フォルダーを開いて通常のソフトで展開。

元ファイルは変更せず、既存の出力も上書きしません。キャンセルすると処理を停止し、完全に作成できたものだけを出力先に確定します。

## 📐 300% とは？

**比率 = 最終アーカイブのバイト数 ÷ 元ファイルの合計バイト数 × 100%**

`300%` は約 3 倍のサイズです。誤記ではありません。数字が大きいほど「逆圧縮」が進みます。コンテナーのディレクトリ、チェックサム、暗号化などの必須オーバーヘッドも含みます。空フォルダーは分母に加算せず、全ファイルが空の場合は比率を定義できません。

同梱している 0.1.0 のデモは、3 ファイル合計 **208,484 バイト**から **625,491 バイト**の ZIP を作成し、実際の比率は **300.019%**。0.1.1 では符号表の組み合わせと複数ファイル間の誤差配分を改善し、同じ入力で **625,452 バイト、ちょうど 300%** を達成します。どちらも同じ元データに展開できます。

![3 つの元ファイルと demo-300.zip のアーカイブ属性](docs/images/demo-result.png)

画像の圧縮サイズは圧縮データ部分の値です。ここでの比率はディレクトリなどを含む ZIP 全体で計算します。

符号長と有効データブロック数は離散的なので、すべての比率が正確に実現できるわけではありません。UI は実際の結果を表示します。CLI の `--tolerance` はパーセントポイント単位。`--tolerance 0.1` は ±0.1 ポイント以内を要求し、満たせなければファイル作成前に失敗します。

## 📦 対応形式

| 形式 | 入力 | 符号化 | パスワード保護 |
|---|---|---|---|
| ZIP | 複数ファイル、フォルダー、空ファイル／空フォルダー | DEFLATE | AES-256 AE-2 / ZipCrypto |
| 7z | 複数ファイル、フォルダー、空ファイル／空フォルダー | DEFLATE / LZMA2 | 7z AES-256 |
| gzip / zlib | 単一ファイル | DEFLATE | なし |
| XZ | 単一ファイル | LZMA2 | なし |
| br / tar.br | 単一ファイル / 複数ファイル・フォルダー | Bloatli（標準 Brotli、レベル 0–11） | なし |
| tar.gz / tar.zlib / tar.xz | 複数ファイル、フォルダー | TAR + 対応する符号化 | なし |
| docx / xlsx / pptx | 対応形式の既存 Office 文書 1 個 | 内部 ZIP パーツを再エンコード。外側の ZIP は追加しません | なし |

- Unicode ファイル名に対応。gzip / zlib / XZ でフォルダーを扱う場合は TAR 組み合わせ形式を選択。
- ZIP のパスワードは互換性のため印字可能 ASCII のみ。**日本語や中国語などのパスワードには 7z AES-256** を使用してください。
- ZipCrypto は旧式の弱い保護です。7z はファイルデータのみを暗号化し、ファイル名は表示されます。空エントリーだけの 7z ではデータ暗号化を使えません。
- RAR は独立したオープンソース研究の段階です。RAR 作成には未対応で、外部 WinRAR も呼び出しません。
- Office モードは XML、メディア、リレーションシップなど全パーツの元バイトを保持。比率の分母は入力文書のファイルサイズです。Word / Excel / PowerPoint 16.0 で実際に開く検証は通過、WPS は未検証。デジタル署名付き、または ZIP 暗号化された文書は対象外です。

## 🖼️ 画面プレビュー

| 7z とパスワード保護（英語 UI） | バージョン情報（英語 UI） |
|---|---|
| ![7z と AES-256 の設定](docs/images/encryption-en.png) | ![バージョン、作者、リポジトリ、支援ボタン](docs/images/about-en.png) |

<details>
<summary>ライトテーマと中国語 UI</summary>

![ライトテーマ](docs/images/main-light.png)

![中国語 UI](docs/images/main-dark.png)

</details>

設定メニューから言語、ライト／ダーク／システム連動、アクセントカラーを選べます。`Ctrl+A` で全選択、`Delete` で項目削除、`Tab` / `Shift+Tab` で移動、`Esc` で実行中のタスクをキャンセル。

## 🛠️ 実行とビルド

Windows 版はネイティブ C++ 製で、実行時に Python、Qt、WebView、7-Zip、外部暗号化 DLL は不要。**GUI と CLI は静的リンクされた 1 つの `Evihcra.exe` に統合**されています。ダブルクリックで GUI、コマンド付きで CLI を起動します。

ソースからのビルドには Visual Studio C++ ツール、Windows SDK、CMake、Ninja が必要です。

```powershell
./tools/build.ps1 -Arch x64
```

出力：`build/windows-x64-release/Evihcra.exe`。ほかの Windows アーキテクチャは `-Arch x86` / `-Arch arm64`。Linux は CLI に対応。手順は [開発ガイド](CONTRIBUTING.md)（中国語）を参照。

macOS 版はネイティブ AppKit `.app`。Intel / Apple Silicon 共用の Universal パッケージで、CLI は `Evihcra.app/Contents/MacOS/Evihcra`。Android 版は Compose Material 3 と同じ C++ コアを使用し、Android 7.0+、arm64-v8a / armeabi-v7a / x86_64 に対応。システムのファイル選択を使い、入力をプライベートキャッシュにストリーミングコピーして処理するため、入力と出力の両方の空き容量が必要です。現在の APK はデバッグ署名のテスト版。実機と正式署名の検証は未完了。HarmonyOS は延期されています。

## ⌨️ コマンドライン

プログラムのあるディレクトリで実行します。

```powershell
# 見積もりのみ
.\Evihcra.exe plan "documents" -o "documents.zip" --target 300 --json
# アーカイブ作成
.\Evihcra.exe create "documents" -o "documents.zip" --target 300
# 許容誤差 ±0.1 パーセントポイント
.\Evihcra.exe create "data.bin" -o "data.gz" --target 300 --tolerance 0.1
# パスワードを対話入力して 7z 暗号化
.\Evihcra.exe create "documents" -o "documents.7z" --encryption aes256 --ask-password
# 現在のテンプレート内で最大化
.\Evihcra.exe create "data.bin" -o "maximum.zip" --maximize
# 直接開ける DOCX のまま再エンコード
.\Evihcra.exe create "original.docx" -o "larger.docx" --target 300
```

`formats` で対応範囲を表示。`--lang zh|ja|ko|en|fr|ru|ar|tr` で言語を切り替え（日本語は `--lang ja`）、`--json` のフィールド名は翻訳しません。パスワード入力は `--ask-password` / `--password-stdin` を使用し、平文パスワードのコマンドライン引数はありません。全オプションは `--help`。対話型 `cmd.exe` で GUI サブシステムのプログラムの終了を待つには `start /wait "" Evihcra.exe ...`。スクリプトやパイプからは直接呼び出せます。

終了コード：`0` 成功、`2` 引数／制約エラー、`3` 実行時エラー、`130` キャンセル。

## 🧪 大きなファイルと同梱実験データ

入力と出力はブロック単位で処理し、ファイル全体をメモリーに読み込みません。試作時の 64 MiB / 256 MiB 制限は撤廃。既定では入力・出力サイズ、メンバー数、ブロック数の人為的な上限はありません。必要に応じて `--max-input-mib`、`--max-output-mib`、`--max-blocks` を指定でき、既定値 `0` は無制限です。

ZIP32 のサイズ、オフセット、項目数の範囲を超えると ZIP64 を自動使用。ディスク容量、ファイルシステム、形式の整数範囲による制約はあります。書き込み失敗やキャンセル時は一時出力を削除し、既存ファイルを上書きしません。

4 GiB 超の入力から約 7.5 GiB の ZIP64 を作成して独立したソフトで展開し、65,536 メンバーの ZIP64 も検証済み。データバッファーは固定サイズですが、名前やディレクトリのメタデータは項目数に応じて増えます。

記事の元ファイル `notes.txt`、`sample.bin`、`table.csv` と、実際に作成した [`demo-300.zip`](实验文件/demo-300.zip) は [`实验文件/`](实验文件/) に同梱。展開して比較するか、3 ファイルをプログラムに入れて試せます。

## 📋 現在の制約

- 最大化は現在のテンプレートと明示指定したタスク制限の範囲内で行い、数学的な大域最適性は主張しません。複数ファイルの比率計画も大域的な最近解を保証しません。
- **33100% は旧数学説明にある生 DEFLATE ストリームの粗い上界で、一般に到達できる最大化設定ではありません。** 最大化では各 DEFLATE ブロックに 1 バイトだけを格納します。286 個のリテラル/長さ符号長と 30 個の距離符号長をすべて 7 ビットの符号長符号で書き、ブロック終端符号とリテラルは各 15 ビット。1 バイトあたり 2316 ビットで、生ストリームの漸近値は 28950%。「各ブロックが少なくとも 1 バイトを運ぶ」という制約の下では、これが RFC 1951 動的ブロックの上限です。コンテナーは別計算で、小さなアーカイブ全体の比率はそれを超えます。ファイル名 `one.bin` の 1 バイト入力から 402 バイトの ZIP（40200%）を作成し、Python、Info-ZIP、7-Zip で展開済み。目標比率が旧テンプレートの到達範囲内なら出力は 0.1.1 とバイト単位で同一で、超えた場合にのみ最大幅のヘッダー、LZMA 符号化チャンク、複数 Block の XZ を使用します。複数 Block の XZ は SHA-256 チェックを使うため、CRC チェックにしか対応しないデコードライブラリ（Rust の lzma-rs 0.3 など）では読めません。XZ Index は 16 GiB を超えられないので、Block 数は約 86 億個で頭打ちになります。0.1.1 の極端なストリームは 1 / 7 / 97 / 65536 バイト分割の独立デコードを通過し、末尾を削った場合は未完了と判定。ミドルウェアは未消費入力を繰り返し処理し、ストリーム終端・チェックサム・実ファイル長を確認する必要があります。報告された元アーカイブとミドルウェア情報は未取得で、その障害の原因は未確定です。
- ファイルのバイト列、パス、空ディレクトリの保持を目的とし、元の時刻や ACL などは完全には保持しません。
- Windows x64 / x86 は実行検証済み。Windows GUI は主に x64 で検証。ARM64 はクロスビルドのみで実機未検証。Android は Android 13 x86_64 エミュレーターで JNI・独立デコード・Unicode を検証し、ARM 実機は未検証。macOS のリモートビルド・実行・パッケージ検証は Actions を参照。Linux ネイティブ GUI は未実装です。

## 💖 プライバシーと支援

ファイルとパスワードはローカルで処理し、アップロード・ネット接続・テレメトリーは行いません。保存する設定は言語、テーマ、アクセントカラーのみ。パスワードは保存しません。

この少し変な実験を気に入ったら、バージョン情報の支援ボタンから作者におやつをどうぞ。任意で、機能には影響しません。QR 画像は EXE 内蔵なので、EXE だけをコピーしてオフラインで開いても表示できます。

## 📝 更新内容

### 0.1.3

- **追加**：目標バイトサイズでの見積もり・作成（`--target-size` / `--size-tolerance` および各 GUI の単位切替、@bupt-lxc に感謝）。アーカイブ更新日時モード（`--mtime`：元ファイル／現在／カスタム／固定 `1980-01-01`）。
- **改善**：Bloatli レベル 11 の最大膨張上限を引き上げ（@maxinglo に感謝）。ダウンストリーム `evihcra-bern` の謝辞およびパッケージ検証時の Android APK バージョン照合を追加。
- **修正**：Windows の Office 拡張子重複、7z ディレクトリメタデータ、旧 Windows SDK の `NOMINMAX` ビルド、CLI 引数境界、Office 再符号化の Huffman/CRC 検証を修正。

完全な履歴は [CHANGELOG.md](CHANGELOG.md) を参照してください。


## 🌈 コミュニティ

- [Linux.Do](https://linux.do) — このプロジェクトは LinuxDo コミュニティを高く評価しています！
- ネイティブ macOS UI を提供した [@mitian233](https://github.com/mitian233) に感謝。[@xinaovo](https://github.com/xinaovo) の Linux GUI / AppImage 試作は [Issue #2](https://github.com/Henglie/Evihcra/issues/2) で別途進行中です。
- ダウンストリーム・謝辞：Rust 製宣言的ネイティブ UI フレームワーク [Bern](https://github.com/AimesSoft/Bern) を用い、FFI 経由で本プロジェクトの C/C++17 コアを再利用して macOS / Windows / Linux / Android / iOS の 5 プラットフォームへ移植したサードパーティ版 [evihcra-bern](https://github.com/MCDFsteve/evihcra-bern) を提供してくれた [@MCDFsteve](https://github.com/MCDFsteve) に感謝（[Issue #15](https://github.com/Henglie/Evihcra/issues/15)）。

## ⭐ Star の推移

[![Star History Chart](https://api.star-history.com/svg?repos=Henglie/Evihcra&type=Date)](https://www.star-history.com/#Henglie/Evihcra&Date)

## 📚 文書とライセンス

- [紹介記事（中国語）](介绍文章.md) · [開発ガイド（中国語）](CONTRIBUTING.md) · [圧縮率上下限の数学的証明（英語）](docs/BOUNDS_PROOF_EN.md)
- 公開リポジトリ：https://github.com/Henglie/Evihcra
- 作者：恒烈 / Henglie / EternalBlaze。
- [Apache License 2.0](LICENSE)。内蔵コンポーネントは [NOTICE](NOTICE) を参照。
- Copyright © 2026 Henglie.
