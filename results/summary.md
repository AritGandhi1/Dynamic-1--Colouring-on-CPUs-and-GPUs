# Benchmark summary (median of seeds; 1 CPU thread)

Source: `results/bench.csv`, 88 runs.

## Graphs and the static baseline

| graph | n | m | Delta | static greedy colours | CSR build (ms) | greedy (ms) |
|---|---|---|---|---|---|---|
| roadNet-CA | 1,965,206 | 2,766,607 | 12 | 5 | 101 | 60.50 |
| soc-Slashdot0902 | 82,168 | 504,230 | 2,552 | 38 | 9.40 | 6.10 |
| flickrEdges | 105,938 | 2,316,948 | 5,425 | 206 | 38.40 | 21.80 |
| cit-Patents | 3,774,768 | 16,518,947 | 793 | 19 | 868 | 362 |
| graph500-scale21-ef16 | 1,243,072 | 31,731,650 | 107,400 | 232 | 1,204 | 419 |

## Per-update cost

`upd us` = mean microseconds per update in the 200k-update phase. `load us` = per inserted edge while building the graph from empty. `break-even` = the batch size above which recolouring from scratch (CSR build + greedy) becomes cheaper than applying the batch one update at a time.

| graph | algo | levels | load us | upd us | recolours/upd | load recolours/edge | colours | break-even batch | peak MB | check |
|---|---|---|---|---|---|---|---|---|---|---|
| roadNet-CA | naive | 1 | 0.43 | 0.53 | 0.1599 | 0.5817 | 6 | 305,293 | 303 | full_ok |
| roadNet-CA | g1 | 5 | 0.65 | 0.60 | 0.0336 | 0.0784 | 13 | 269,616 | 562 | full_ok |
| roadNet-CA | g1 (zero init) | 5 | 0.74 | 0.65 | 0.1095 | 0.5130 | 13 | 250,388 | 562 | full_ok |
| roadNet-CA | bchn b=2 | 1 | 0.91 | 1.16 | 0.0324 | 0.0772 | 13 | 139,465 | 590 | full_ok |
| roadNet-CA | bchn b=2 (zero init) | 1 | 1.02 | 1.16 | 0.1132 | 0.5243 | 13 | 138,865 | 592 | full_ok |
| roadNet-CA | bchn b=4 | 1 | 0.94 | 1.15 | 0.0324 | 0.0772 | 13 | 140,679 | 590 | full_ok |
| roadNet-CA | bchn b=25 | 1 | 0.85 | 1.20 | 0.0324 | 0.0772 | 13 | 134,136 | 590 | full_ok |
| soc-Slashdot0902 | naive | 1 | 0.15 | 0.19 | 0.0147 | 0.1388 | 56 | 82,888 | 53.00 | full_ok |
| soc-Slashdot0902 | g1 | 13 | 0.23 | 0.33 | 0.0001 | 0.0004 | 2,553 | 46,970 | 64.00 | full_ok |
| soc-Slashdot0902 | g1 (zero init) | 13 | 0.25 | 0.31 | 0.0058 | 0.0822 | 2,553 | 49,679 | 64.00 | full_ok |
| soc-Slashdot0902 | bchn b=2 | 9 | 0.75 | 1.19 | 0.0001 | 0.0004 | 2,553 | 13,003 | 81.00 | full_ok |
| soc-Slashdot0902 | bchn b=2 (zero init) | 9 | 0.77 | 0.92 | 0.0062 | 0.0875 | 2,553 | 16,885 | 81.00 | full_ok |
| soc-Slashdot0902 | bchn b=4 | 3 | 0.49 | 0.64 | 0.0001 | 0.0004 | 2,553 | 24,409 | 118 | full_ok |
| soc-Slashdot0902 | bchn b=25 | 1 | 0.34 | 0.46 | 0.0001 | 0.0004 | 2,553 | 33,769 | 117 | full_ok |
| flickrEdges | naive | 1 | 0.20 | 0.35 | 0.0198 | 0.0893 | 257 | 170,538 | 204 | full_ok |
| flickrEdges | g1 | 14 | 0.37 | 0.33 | 0.0001 | 0.0002 | 5,426 | 184,098 | 452 | full_ok |
| flickrEdges | g1 (zero init) | 14 | 0.40 | 0.34 | 0.0031 | 0.0401 | 5,426 | 177,581 | 452 | full_ok |
| flickrEdges | bchn b=2 | 10 | 1.25 | 1.60 | 0.0001 | 0.0002 | 5,426 | 37,719 | 306 | full_ok |
| flickrEdges | bchn b=2 (zero init) | 10 | 1.24 | 1.50 | 0.0028 | 0.0417 | 5,426 | 40,133 | 306 | full_ok |
| flickrEdges | bchn b=4 | 4 | 0.75 | 0.98 | 0.0001 | 0.0002 | 5,426 | 61,366 | 456 | full_ok |
| flickrEdges | bchn b=25 | 1 | 0.46 | 0.76 | 0.0001 | 0.0002 | 5,426 | 78,899 | 452 | full_ok |
| cit-Patents | naive | 1 | 0.48 | 0.45 | 0.0739 | 0.2873 | 25 | 2,758,072 | 1,651 | full_ok |
| cit-Patents | g1 | 11 | 0.64 | 1.02 | 0.0007 | 0.0014 | 794 | 1,209,538 | 2,025 | full_ok |
| cit-Patents | g1 (zero init) | 11 | 0.70 | 0.85 | 0.0248 | 0.1760 | 794 | 1,438,713 | 2,025 | full_ok |
| cit-Patents | bchn b=2 | 7 | 1.62 | 1.63 | 0.0006 | 0.0013 | 794 | 753,276 | 3,740 | full_ok |
| cit-Patents | bchn b=2 (zero init) | 7 | 1.76 | 1.76 | 0.0276 | 0.1901 | 794 | 698,920 | 3,740 | full_ok |
| cit-Patents | bchn b=4 | 2 | 1.10 | 1.20 | 0.0006 | 0.0013 | 794 | 1,022,527 | 3,668 | full_ok |
| cit-Patents | bchn b=25 | 1 | 1.01 | 1.04 | 0.0006 | 0.0013 | 794 | 1,182,788 | 3,654 | full_ok |
| graph500-scale21-ef16 | naive | 1 | 0.37 | 0.42 | 0.0078 | 0.0375 | 349 | 3,828,066 | 2,949 | full_ok |
| graph500-scale21-ef16 | g1 | 18 | 0.50 | 0.94 | 0.0000 | 0.0000 | 107,401 | 1,730,384 | 3,624 | full_ok |
| graph500-scale21-ef16 | g1 (zero init) | 18 | 0.48 | 0.79 | 0.0022 | 0.0176 | 106,406 | 2,044,207 | 3,624 | full_ok |
| graph500-scale21-ef16 | bchn b=2 | 14 | 2.57 | 2.71 | 0.0000 | 0.0000 | 107,401 | 598,930 | 4,575 | full_ok |
| graph500-scale21-ef16 | bchn b=2 (zero init) | 14 | 2.46 | 2.76 | 0.0023 | 0.0182 | 106,554 | 588,293 | 4,575 | full_ok |
| graph500-scale21-ef16 | bchn b=4 | 6 | 1.88 | 2.54 | 0.0000 | 0.0000 | 107,401 | 639,016 | 4,537 | full_ok |
| graph500-scale21-ef16 | bchn b=25 | 1 | 0.94 | 1.00 | 0.0000 | 0.0000 | 107,401 | 1,629,618 | 6,817 | full_ok |

## BCHN level maintenance (update phase, per update)

| graph | beta | levels | moves up | moves down | neighbour entries touched by moves |
|---|---|---|---|---|---|
| roadNet-CA | 2 | 1 | 0.0000 | 0.0000 | 0.000 |
| roadNet-CA | 4 | 1 | 0.0000 | 0.0000 | 0.000 |
| roadNet-CA | 25 | 1 | 0.0000 | 0.0000 | 0.000 |
| soc-Slashdot0902 | 2 | 9 | 0.0024 | 0.0000 | 0.121 |
| soc-Slashdot0902 | 4 | 3 | 0.0001 | 0.0000 | 0.014 |
| soc-Slashdot0902 | 25 | 1 | 0.0000 | 0.0000 | 0.000 |
| flickrEdges | 2 | 10 | 0.0031 | 0.0000 | 0.281 |
| flickrEdges | 4 | 4 | 0.0002 | 0.0000 | 0.090 |
| flickrEdges | 25 | 1 | 0.0000 | 0.0000 | 0.000 |
| cit-Patents | 2 | 7 | 0.0165 | 0.0000 | 0.428 |
| cit-Patents | 4 | 2 | 0.0000 | 0.0000 | 0.003 |
| cit-Patents | 25 | 1 | 0.0000 | 0.0000 | 0.000 |
| graph500-scale21-ef16 | 2 | 14 | 0.0024 | 0.0000 | 0.286 |
| graph500-scale21-ef16 | 4 | 6 | 0.0004 | 0.0000 | 0.198 |
| graph500-scale21-ef16 | 25 | 1 | 0.0000 | 0.0000 | 0.000 |

## Seed spread of `upd us` (min-max over seeds)

| graph | algo | min | max |
|---|---|---|---|
| roadNet-CA | naive | 0.52 | 0.56 |
| roadNet-CA | g1 | 0.53 | 0.62 |
| roadNet-CA | g1 (zero init) | 0.51 | 0.71 |
| roadNet-CA | bchn b=2 | 1.15 | 1.21 |
| roadNet-CA | bchn b=2 (zero init) | 1.16 | 1.31 |
| roadNet-CA | bchn b=4 | 1.14 | 1.17 |
| roadNet-CA | bchn b=25 | 1.19 | 1.21 |
| soc-Slashdot0902 | naive | 0.18 | 0.24 |
| soc-Slashdot0902 | g1 | 0.32 | 0.33 |
| soc-Slashdot0902 | g1 (zero init) | 0.31 | 0.34 |
| soc-Slashdot0902 | bchn b=2 | 1.00 | 1.19 |
| soc-Slashdot0902 | bchn b=2 (zero init) | 0.91 | 0.93 |
| soc-Slashdot0902 | bchn b=4 | 0.62 | 0.64 |
| soc-Slashdot0902 | bchn b=25 | 0.46 | 0.46 |
| flickrEdges | naive | 0.33 | 0.43 |
| flickrEdges | g1 | 0.31 | 0.35 |
| flickrEdges | g1 (zero init) | 0.32 | 0.34 |
| flickrEdges | bchn b=2 | 1.47 | 1.98 |
| flickrEdges | bchn b=2 (zero init) | 1.39 | 1.55 |
| flickrEdges | bchn b=4 | 0.95 | 1.07 |
| flickrEdges | bchn b=25 | 0.74 | 0.77 |
| cit-Patents | naive | 0.45 | 0.45 |
| cit-Patents | g1 | 1.02 | 1.02 |
| cit-Patents | g1 (zero init) | 0.85 | 0.85 |
| cit-Patents | bchn b=2 | 1.63 | 1.63 |
| cit-Patents | bchn b=2 (zero init) | 1.76 | 1.76 |
| cit-Patents | bchn b=4 | 1.20 | 1.20 |
| cit-Patents | bchn b=25 | 1.04 | 1.04 |
| graph500-scale21-ef16 | naive | 0.42 | 0.42 |
| graph500-scale21-ef16 | g1 | 0.94 | 0.94 |
| graph500-scale21-ef16 | g1 (zero init) | 0.79 | 0.79 |
| graph500-scale21-ef16 | bchn b=2 | 2.71 | 2.71 |
| graph500-scale21-ef16 | bchn b=2 (zero init) | 2.76 | 2.76 |
| graph500-scale21-ef16 | bchn b=4 | 2.54 | 2.54 |
| graph500-scale21-ef16 | bchn b=25 | 1.00 | 1.00 |
