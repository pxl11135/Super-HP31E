# スーパー31E V0.11.5 コンパイル・導入手順

## 1. Arduino IDEの準備

1. https://www.arduino.cc/en/software からArduino IDE 2.xをインストールします。
2. ファイル → 基本設定 → 追加のボードマネージャのURLに以下を追加します。

   `https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json`

3. ボードマネージャで `pico` を検索し、**Raspberry Pi Pico/RP2040/RP2350 by Earle F. Philhower, III** をインストールします。Arduino Mbed OS版ではありません。

## 2. コンパイル

GitHubの Code → Download ZIP で取得し、展開します。以下をArduino IDEで開きます。

`firmware/ACT_Emulator_V0_11_5/ACT_Emulator_V0_11_5.ino`

同じフォルダに `act_core.h` が必要です。LittleFS、Pico SDK、TinyUSBはボードパッケージの機能を使用します。

ツールメニューで以下を設定します（推奨初期設定。実際の開発時のボードパッケージ版は未記録）。

| 項目 | 設定 |
|---|---|
| Board | Raspberry Pi Pico（RP2040） |
| CPU Speed | 133 MHz（標準） |
| Flash Size | 2MB、FS領域256KB以上を確保（例：Sketch 1MB / FS 1MB） |
| USB Stack | Pico SDK（標準、TinyUSB APIを使用） |
| その他 | 初期値 |

Flash SizeでFSなしを選ばないでください。メニュー表記はコアのバージョンによって異なります。USB Stackでコンパイルエラーが出る場合はコアのバージョンと設定を確認してください。

左上のチェックマーク（検証）をクリックします。

## 3. Picoへの書き込み

初回はUSBを抜き、BOOTSELを押しながらUSBデータケーブルを接続します。RPI-RP2ドライブが表示されたらBOOTSELを離し、Arduino IDEの書き込みボタンを押します。必要に応じてツール → ポートでUF2 Boardまたは再接続後のCOMポートを選択します。以後は通常のCOMポートから書き込み可能です。書き込みできない場合は再度BOOTSELを使用します。

## 4. ROMの転送

Arduino IDEのシリアルモニタを閉じ、TeraTermでPicoのCOMポートに接続します。9600bps、8bit、パリティなし、1 stop bit、フロー制御なし。送信改行はCRまたはCRLF。ローカルエコーOFF。USB CDCのため9600bpsは設定上の値です。

初回は `help` で応答を確認します。`apo off` で転送中のスリープを防止します。

`load` を入力し、`Send HP31E_ROM.txt now` が表示されたら、TeraTermのファイル → ファイル送信で [HP31E_ROM.txt](../rom/HP31E_ROM.txt) を選びます。バイナリ送信ではなくテキスト送信を使用します。転送が失敗する場合は行間に数msの送信遅延を設定し、再度 `load` から実施します。

転送完了後、`romcheck` を入力します。期待値：

```
ROM 0000 CRC=0170 PASS
ROM 2000 CRC=0170 PASS
```

`save` を入力し `ROM SAVED` を確認します。`SAVE FAILED: FS unavailable or CRC invalid` の場合、まずCRCとFS領域設定を確認します。新品のPicoなどでFSが未初期化の場合のみ `fsformat YES` を実行し、再度 `save` を実行します。**fsformat YES は既存ROM・設定を含むファイルシステムを消去します。**

`boot` を入力し、`ROM CRC : PASS` と `ACT     : READY` を確認します。次回起動時は保存ROMが自動で読み込まれます。

## 5. 動作確認

`2`、`enter`、`3`、`+` を順に入力し、5が表示されることを確認します。実機キーでも同じ演算を確認してください。

`speed original` / `speed turbo`、`menu`、`game`、`apo 60`、`config save` などが使用できます。`help` で一覧を確認できます。APOを再設定してから設定を保存してください。

## 検証範囲

V0.11.5のソースでコマンドとROM形式を確認し、添付ROMのCRCを検証しました。本手順作成時にはArduino IDEによる再コンパイル・実機書き込みは行っていません。コアの厳密なバージョンは未記録です。ROMの再配布許諾については [ROMの注意事項](../rom/README_JP.md) を参照してください。
