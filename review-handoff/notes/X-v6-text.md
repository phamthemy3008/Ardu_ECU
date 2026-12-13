# X-v6-text - the lead's map for the text check (which claim rests on which evidence; a map, not a proof)

Texts changed by the lead after the documentation check of 13/12 (`docs-check.md`): the `ppr 1` bullet of
`PROJECT_CURRENT/README.md` (rewritten as sub-bullets), the `NOISY` note in its protocol section, the RPM and
stop-button bullets of "Giới hạn đã biết", the test totals; the `RNOISE` / `W07` lines of the assistant prompt in
`server.js`; the final report (scratch file, not in the repository). `SCR/` = the working directory.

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

## Stop button

`review-handoff/review2/reverify-r5-fw-main.md` (verification of `eab9704`; the new low finding "second report in a
release bounce"), `reverify-r3-fw-main.md`, `reverify-r4-lead.md`, SPEC A16..A19, A24 g.

## Numbers of the check suites

`SCR/final_suites.out` + `SCR/final_*.log` (complete run in a clean clone; the report names the commit), the lead's
check of round 6 `SCR/verify_r6rpm.out`, server check after the prompt change `SCR/server5_check.out`.

## Things the lead is unsure about (look here first)

- Whether every sentence about "the old firmware" in the report is covered by the port (it models "starter off,
  pump on" only).
- Whether the report's section 3 list (behaviour the operator will see) still matches the code after the last
  rounds (stop button, purge after E-STOP only, `set linktimeout 0`, boot banner).
- Whether the README sub-bullets and the report use the same denominators (32 / 96 / 192 / 256 / 1280 runs).
- The sentence "E07 after 1.5 s" for a qualified engine in the state after a pair.
