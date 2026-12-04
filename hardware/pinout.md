# Preliminary GPIO mapping / 暫定配線表

Derived from V0.11.5 source. Not a verified soldering diagram. Confirm segment order, resistors, current limits, isolation from original ACT/power circuitry and continuity before connecting. Do not connect original high-voltage rails to GPIO. Battery and charging wiring intentionally omitted.

| Signal | GPIO | Physical pin |
|---|---|---|
| Segment a (verify segment order) | GP0 | 1 |
| Segment b (verify segment order) | GP1 | 2 |
| Segment c (verify segment order) | GP2 | 4 |
| Segment d (verify segment order) | GP3 | 5 |
| Segment e (verify segment order) | GP4 | 6 |
| Segment f (verify segment order) | GP5 | 7 |
| Segment g (verify segment order) | GP6 | 9 |
| Segment h (verify segment order) | GP7 | 10 |
| Segment i (verify segment order) | GP8 | 11 |
| K1 | GP10 | 14 |
| K2 | GP11 | 15 |
| K3 | GP12 | 16 |
| K4 | GP13 | 17 |
| K5 | GP14 | 19 |
| K6 | GP15 | 20 |
| K7 | GP16 | 21 |
| K8 | GP17 | 22 |
| K9 | GP18 | 24 |
| K10 | GP19 | 25 |
| Column 1 | GP20 | 26 |
| Column 2 | GP21 | 27 |
| Column 3 | GP26 | 31 |
| Column 4 | GP27 | 32 |
| Column 5 | GP28 | 34 |
| Sign A- (470 Ω per source comment) | GP22 | 29 |

K1–K7 are shared keyboard scan rows. K8–K10 are display only. GP9 is spare.

| Row | C1 | C2 | C3 | C4 | C5 |
|---|---|---|---|---|---|
| K1 | — | / | 0 | . | % |
| K2 | — | * | 1 | 2 | 3 |
| K3 | — | + | 4 | 5 | 6 |
| K4 | — | - | 7 | 8 | 9 |
| K5 | — | ENTER | CHS | EEX | CLX |
| K6 | swap | R↓ | STO | RCL | f |
| K7 | sqrt | 1/x | y^x | exp | ln |
