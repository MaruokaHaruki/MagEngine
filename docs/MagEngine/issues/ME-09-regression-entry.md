# ME-09 回帰テスト仕様の参照先が現行の入口と一致しない

**現在の状態**　仕様更新済み・新規取得環境での実行確認済み

## 現状と根拠

改修仕様は `tests/EngineTests.cpp` を挙げるが、現行ツリーの入口は `tests/ProductionRegression.cpp` と `tools/Run-ProductionRegression.ps1`。同一ソリューションで `MagEngineRegression` を切り替える。 [確認箇所](../../../tools/Run-ProductionRegression.ps1:12)・[既存の改修仕様](../MagEngine_03_改修仕様.md)

## 改修指示

ME-09 と制作目標の記載を現行入口に揃え、そこで実際に検証する項目と過去の検証記録を識別できるようにする。

## 改善を判定する手順

- [x] 新規取得した作業コピーで文書どおりに Debug／Release の対象回帰を実行できる。失敗時の非ゼロ終了も確認し、対象外の音声・実画面等の結果は個別に扱う。

## 結果

- [x] 改修仕様と制作目標の回帰入口を `tools/Run-ProductionRegression.ps1` に揃え、現行の検証範囲と過去の検証記録を明記した。
- [x] 現在の作業ツリーで Debug／Release x64 の回帰版をビルドし、D3D12 を使う回帰を両構成で実行した。PowerShell 7 が見つからなかったため、Windows PowerShell でスクリプトと同じ検証データを用意して回帰実行ファイルを起動し、両方の終了コードが 0 であることを確認した。
- [x] 検証用 BMP を Windows PowerShell 5.1 でも生成できるようにし、互換手順を挟まず `tools/Run-ProductionRegression.ps1` を実行した。Debug／Release x64 のビルドと制作回帰が両方とも合格した。
- [x] [ME-12](ME-12-clean-checkout.md) の新規取得環境でスクリプトを実行し、両構成が合格した。
- [x] ME-07 の修正前バイナリを回帰スクリプトで実行し、SRV 未登録を検出して終了コード 1 を返したことを確認した。
- PowerShell 7 での実行は未確認。
