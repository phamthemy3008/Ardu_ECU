# X-v6-lead-measure - the lead's map for the check of his own measurements (a map, not a proof)

Files: `SCR/lead_noise/` - `estn.cpp` (new module, modes and arguments in the comment at its top), `estold.cpp`
(port of the original algorithm; `FILT` = the original's `rpmfilter` setting), `summary.txt` (sections 1..9, build
line at the top), the raw outputs `out_*.txt`, `outq_*.txt`, `outthru_*.txt`, `dens_*.txt`, `pairq_*.txt`, the
scripts `cmp_old_new*.sh` with their `.out` files, `summ.py` / `summ2.py` (how the tables were condensed), `bin/`
(the lead's binaries - rebuild your own), `RpmV2.h` (the header the tool was built against: commit `bcb1068`,
code identical to `85a7fe9` and to the tip). The original sketch: `SCR/old_main.ino`.

The table below is the map written for the text check; the rows "RPM at ppr 1" and "Old versus new" name the
outputs behind each quoted number.

## RPM at ppr 1

| Claim (README sub-bullet / report section 4) | Evidence |
|---|---|
| Idle noise ending in a regular extra pulse: E07 in 0 / 960 (before 627 and 601 / 960); valid again within 0.8 s | row P18ah of `policy_tests`; `review-handoff/review2/reverify-r4-fw-rpm.md`; notes `X-r4-fw-rpm.md` |
| Cost of the near-doubling rule: 499 instead of 492 / 720; 122 instead of 114 / 180; later E06 in 18 / 5760 (10 by more than 100 ms) and 61 of 12,064 (6 earlier), none lost | `reverify-r4-fw-rpm.md` (60,000 differential runs), row P18ak, `docs-carry-forward.md` L.1 / L.2 |
| State after an established pair: what keeps it alive, what ends it; E06 at about half the limit | header comment of `RpmV2.h` ("Limit at ppr 1"), row P18ao, notes `X-r6-fw-rpm.md` (trace), `SCR/lead_noise/summary.txt` sections 3 and 7; at +20k RPM/s 32 of 32 early, at +50k RPM/s 14 of 32: `SCR/lead_noise/cmp_old_new2.out`, `pairq_q1.0_early.txt` |
| Pair + random pulse loss: 10 % at most 0.27 s; 20 % up to 1.3 s, none in 1; 30 % up to 2.0 s, none in 8; 40 % none in 23; no loss 38..40 ms (32 runs each) | `SCR/lead_noise/pairq_q1.0_early.txt`, summary section 1; header comment; row P18aj for "48 runs: 21 / 7 / 3" and "19 / 6 / 3 without the rule" (`docs-carry-forward.md` L.2) |
| Loss alone: at most 0.04 / 0.10 / 0.18 / 0.69 s at 10 / 20 / 30 / 40 % (96 runs each), none missing; noise that ended: the same, except 40 % loss with the rise within 0.1 s: one run 1.5 s, none in 2 / 192 | row P18an; summary sections 1 and 2 |
| Continuing noise, not qualified: 10 % at most 0.4 s; 20 % up to 1.3 s; 30 % none in 21; 50 % none in 32; 100 % none in 20 (+5 false early) | row P18al; summary section 5; header comment "Limit:" |
| Qualified engine: every run cut, at the latest about 1.5 s after the crossing (16 of 1280 later than 1 s); from 30 % most cuts by E07 before the crossing (181 / 250 / 256 of 256) | row P18am; notes `X-r6-fw-rpm.md` (wider grid: 35 of 2560, 1515 ms) |
| Rare: 3 / 96 runs read as valid at twice the true speed | row P18ai |
| Operator rule | follows from the rows above; `EV:W07` condition: `RpmV2.h` (W07_FUEL_MS, W07_GAP_MS) and `ECU_ManualV1.ino` (search `RPM_UNVERIFIED`) |

## Old versus new (report section 4 A table, SPEC A24 e)

`SCR/lead_noise/estold.cpp` (port of the original `rpmISR()` + `updateRpm()`, source `SCR/old_main.ino`),
`cmp_old_new.out` (+50k RPM/s), `cmp_old_new2.out` (+20k RPM/s, loss, pair + loss), `cmp_old_new3.out` (per limit),
summary section 9. The port and these tables are checked by the other verifier of this round
(`reverify-r6-fw-rpm.md`, when it exists).


## Things the lead is unsure about (look here first)

- The port models "starter off, pump on, no start transition" only; whether the original behaves differently in the
  compared scenarios when the starter is on or during a transition.
- Whether the 32-run cells (2 limits x 2 idle speeds x 8 offsets) are wide enough for the words "never" / "in every
  run" that the texts use.
- Whether "none within 2 s" hides a later E06 or an E07 that would have cut the fuel anyway.
- The reference time of the latency (the moment the TRUE speed crosses the limit) when the train carries extra
  pulses.
