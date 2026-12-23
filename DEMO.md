# Demo output (SIMULATED data — not real entropy)

Generated with: `python3 geiger_trng.py --simulate-cpm 300 --bits 512 --condition sha256 --seed 42`

```
intervals collected : 1026
mean interval       : 0.210 s  (~285.7 CPM)
std of intervals    : 0.217 s  (exponential ideal: std == mean)
min / max interval  : 0.1 ms / 1.9 s
raw bits            : 512  (ones=252, zeros=260, ones fraction=0.492)
approx. bit rate    : 142.8 bits/min

conditioned output  : 256 bits (SHA-256 of 512 raw bits)
hex                 : 19b6c6d74653ebb4da56d4c4d352057840290a83a75e662939b869712d17ec0e
base64              : GbbG10ZT67TaVtTE01IFeEApCoOnXmYpObhpcS0X7A4=
password (20 chars) : bQgzQdN4gwevcFJJtLV9
```

This demo only shows the pipeline works end to end. Real output requires
real Geiger pulses; simulated output must never be used as a secret.
