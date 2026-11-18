# MagEngine

DirectX 12 と C++20 のゲーム制作環境です。

開発の到達点と着手順は [現在の制作目標](docs/MagEngine/Production_Goal.md) を参照してください。

Visual Studio で `MagEngine.sln` を開き、`Debug | x64` を選んで F5 を押すと制作画面が開きます。既定シーンは `resources/config/scenes/scene.json` です。Release は配布された既定シーンを制作UIなしで実行します。

- `engine/` はエンジン本体
- `application/` は起動処理とエディターの接続
- `resources/` は実行用資産と再利用できる素材
- `externals/` は ImGui、DirectXTex、Assimp などの依存ライブラリ

ビルドすると `../Generated/<構成>/MagEngine.exe` と実行用資産が作られます。中間ファイルは `../Generated/Intermediate/<プラットフォーム>/<構成>/` に出力されます。Debug は通常の出力構成なら直接起動でも制作元を使います。別の制作ルートは `--editor --project <制作ルートの絶対パス>`、別の実行シーンは `--scene <制作ルートからの相対パス>` で指定できます。

シーンを保存するか制作ルート内のシーンを開くと、専用の C++ ソースが `application/scene/generated/` に作られます。ファイルメニューの「シーンの C++ を開く」から `OnEnter` と `OnUpdate` を編集できます。再ビルド後はエディターの Play と通常実行が保存パスから対応するクラスを選びます。ファイルメニューの「このシーンを削除」は JSON と専用ソースを `.magengine/DeletedScenes/` に退避します。
