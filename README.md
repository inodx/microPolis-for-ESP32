# MicroPolis for ESP32
CYD版
<img width="800" height="480" alt="image" src="https://github.com/user-attachments/assets/5216ac2a-2bb3-49e2-ae40-cb5a1e14b3ed" />
M5UnitPoeP4版
<img width="1920" height="1080" alt="image" src="https://github.com/user-attachments/assets/5db8fb99-fd40-46dd-ae65-627875755cef" />
https://github.com/simhacker/micropolis
を参考にESP32向けに作成しています。コードは基本AIです。
操作はタッチパネル、マウス（P4版）です。解像度の高いディスプレイがあれば
移植は可能と思いますが、現状CYD ESP32-8048S043とM5UnitPoeP4+display outターゲットです
画面周りはLovyanGFXです。オリジナルの動作をAIに解析可能なかぎり再現しています。

# ビルド及びインストール
- コードを展開後、IDEで読み込み
- ボードを選択 ESP32-8048S043の場合はESP32S3 dev Module
- - OPI PSRAMを選択（ビットマップ展開するので必要です
- M5UnitPoeP4+display outの場合はM5UnitPoeP4
-   micropolisesp32p4.cppをmicropolisesp32.inoリネーム
-   display outのUSB-Aへマウス接続
- SDカードのルートに二つのPNGファイルをコピー（ファイル読めなくても内蔵のプロシージャルタイルで表示あり）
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
