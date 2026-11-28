# MicroPolis for EPS32
<img width="800" height="480" alt="image" src="https://github.com/user-attachments/assets/5216ac2a-2bb3-49e2-ae40-cb5a1e14b3ed" />

https://github.com/simhacker/micropolis
を参考にEPS32向けに作成しています。コードは基本AIです。
操作はタッチパネル、解像度の高いディスプレイがあれば
移植は可能と思いますが、現状CYD ESP32-8048S043のみターゲットです
画面周りはLovyanGFXです。オリジナルの動作をAIに解析可能な
かぎり再現しています。

# ビルド及びインストール
- コードを展開後、IDEで読み込み
- ボードを選択（ESP32-8048S043の場合はESP32S3 dev Moduke)
- OPIPSRAMを選択（ビットマップ展開するので必要です）
- SDカードのルートに二つのPNGファイルをコピー
- IDEからコンパイル＆転送

# 遊び方
simcityを遊んだ方には説明は不要と思いますが
- ツール群を選択し、予算内で都市を開発・運営する
- PNGボタンを押すとSDカードへスクリーンショット
- UNDOボタンでビルド操作を一度だけ戻します
- とりあえずEASYモードのみ
- LOADボタンから既存のctyファイル読めますが、ファイルによって不具合あり
- 怪獣等の災害も実装しています（動作検証あまりできていません）
- 不具合あれば教えてください。可能な範囲で治します
  

