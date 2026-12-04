# HP-31E ROM

`HP31E_ROM.txt` is the converted ROM used with Super-HP31E V0.11.5. No conversion is required. See [build and installation guide](../docs/BUILD.md) / [日本語](../docs/BUILD_JP.md).

Format: 2048 sequential octal address / 10-bit word pairs, addresses 0000–3777. Both 1024-word blocks have CRC 0170, verified using the firmware algorithm.

## Origin and rights

The supplied development archive contains `1820-2105.asm` and `31e.asm`, disassembly sources bearing Copyright 2022 Eric Smith <spacewar@gmail.com>, SPDX-License-Identifier: GPL-3.0-only. Related project: https://github.com/brouhaha/nonpareil . The exact upstream revision is not recorded. The ROM has been converted into the text format accepted by Super-HP31E. The original HP microcode rights and permission to redistribute the generated ROM have not been independently established. The GPL-2.0-only emulator license does not establish a license for this ROM. This notice is not a grant of redistribution permission.
