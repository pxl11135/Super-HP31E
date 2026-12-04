# スーパー31E

[English](README.md)

故障したHP-31EをRaspberry Pi Pico（RP2040）で復活させるプロジェクトです。オリジナルのLED表示器、キーボード、筐体を活用し、専用基板を製作せず直接配線する構成です。

![動作中の試作機](images/super31e_front.webp)

## 主な機能

- ACTマイクロコードエミュレーション（NP25 / Nonpareil由来）
- 10桁LED表示と符号表示
- 7×5キーマトリクス（実装30キー）
- オリジナル速度・高速モード、設定メニュー、ゲーム
- 自動電源オフと休眠・物理キー復帰
- USBシリアル診断、LittleFSによるROM・設定保存

## 使用方法

Arduino IDEとArduino-Picoボードパッケージを使用し、Raspberry Pi Picoを選択します。`firmware/ACT_Emulator_V0_11_5/ACT_Emulator_V0_11_5.ino` を開きます。今回のパッケージではビルド環境の版数確認・再コンパイルは未実施です。

USBシリアルを9600bpsで開き、`help` でコマンドを確認します。適法に入手したROMテキストが別途必要です。`load` の後、8進数アドレスと10ビットワードの組2048行を転送し、`romcheck`、`save`、`boot` を実行します。CRCは2ブロックともPASSを確認します。`fsformat YES` はファイルシステムを消去するため必要な場合のみ実行してください。

[GPIO配線表](hardware/pinout.md) はソースから抽出した暫定資料です。電池・充電回路は未確定です。

![内部配線](images/super31e_internal.webp)

## ライセンス

ファームウェアはソース表記に従いGPL-2.0-onlyです。既存の著作権表示を保持しています。ROM関連は再配布権確認まで同梱しません。HP等の公式製品ではありません。

現時点ではV0.11.5の開発版です。写真は試作段階のものです。
