# HP-31E ROMデータ

`HP31E_ROM.txt` はスーパー31E V0.11.5用の変換済みROMです。利用者による変換は不要です。[コンパイル・導入手順](../docs/BUILD_JP.md)を参照してください。

2048ワード、10bit命令、8進数のアドレスと命令語の組（0000～3777）。ファームウェアと同じCRC計算で1024ワードごとに0170となることを確認済みです。

開発時のアーカイブに含まれる逆アセンブルソース `1820-2105.asm`、`31e.asm` には Copyright 2022 Eric Smith <spacewar@gmail.com>、SPDX-License-Identifier: GPL-3.0-only と記載されています。関連プロジェクト：https://github.com/brouhaha/nonpareil 。正確な取得時のリビジョンは未記録です。元のHP製マイクロコードおよび変換済みROMの再配布許諾は未確認です。エミュレータのGPL-2.0-onlyはROMの利用許諾を意味しません。
