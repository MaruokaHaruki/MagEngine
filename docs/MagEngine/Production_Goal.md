---
tags: [MagEngine, 制作目標]
---

# MagEngine 現在の制作目標

**C++でゲームを書き、エディターでシーンを組み、Playで調整して、別のPCで配布版を動かせるようにする。**

最初の到達点は、3Dモデルを置いた小さなシーンを、配置から配布まで通して作れること。Windows・C++20・DirectX 12の単一実行プロジェクトで、ゲーム固有の処理はSceneとComponentに書く。

## 次にやること

**制作フローと配布の受け入れ確認。** 実画面で下の制作フローを通し、新規取得から Debug／Release をビルドできることと、配布版が別の PC で起動することを確認する。実画面の操作と別 PC での受け入れはそれぞれ記録する。

テクスチャ読込、生成と座標、固定更新と動体判定の実装記録は[実装済み改修の記録](archive/Implemented_Changes.md)を参照。実機 D3D12 と、保存・再読込・C++ 処理・選択反映・Undo の API 回帰は下の手順で再実行できる。

## 到達点の確認

1. Debugでモデルを配置し、シーンを保存する。
2. 再起動して開き直し、専用C++の `OnEnter` と `OnUpdate` を編集して再ビルドする。
3. Playで挙動を確認し、停止後に選んだ設定だけ反映する。Undoと保存も確認する。
4. Releaseの配布物を別のPCで起動し、同じシーン処理が動くことを確認する。

### 再現手順

- Visual Studio の開発用 PowerShell で `./tools/Run-ProductionRegression.ps1` を実行する。Windows PowerShell 5.1 と PowerShell 7 で同じコマンドを使う。Debug／Release の回帰 EXE は製品と同じソリューションでビルドし、画像・保存の検証データは `Generated` 内の隔離フォルダーに作る。
- Debugの編集画面で `resources/config/scenes/production_preview.json` を開く。Playで弾モデルがY軸回転する。専用C++で `OnEnter` と `OnUpdate` の回転速度などを変更し、再ビルド後も同じシーンの処理が使われることを確認する。
- Windows x64の別PCで配布ZIPを展開し、展開先で `MagEngine.exe --scene resources/config/scenes/production_preview.json` を実行する。DirectX 12が利用できる環境で、モデルの表示・連続回転・正常終了を確認する。

この到達点の後は、小さな作品で映像表現と外部入力を試し、制作に必要な機能から足す。描画や資源管理の性能改善は、代表シーンでCPU／GPU時間と使用量を測って決める。

## 制作中に参照する資料

- [起動とビルド](../../README.md)
- [エディター操作](MagEngine_07_エディター操作ガイド.md)
- [実装の契約](MagEngine_03_改修仕様.md)
- [問題別の改修指示書と判定手順](issues/README.md)
