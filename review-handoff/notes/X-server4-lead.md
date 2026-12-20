# X-server4-lead — server wording fix by the lead (commit 918bbd8)

Source: the documentation check (docs-check, code-side mismatches 1 and 2) and SPEC A22.

Changes (scratch clone of 54583d1, then copied; `node --check` ok; `review-handoff/server/check.sh --slow`: 463 passed,
0 failed, 1 SKIP = the IPv6 dual-stack test on a machine without IPv6):

1. `server.js`, assistant prompt, RNOISE line: the AMBIG examples now say what `RpmV2.h` does (lines 777-778 of the
   header at 85a7fe9): a drop to 0.40..0.625 x the reference is ambiguous at any rate; a rise to 1.6..2.5 x only when
   it is faster than STEP2X_RPM_PS (about 20,000 RPM/s). The old sentence made both depend on the rate.
2. Same line, new sentence for ppr 1 (A22 a): a candidate at 1.8..2.2 x the last valid value is never taken as an
   acceleration; right after a noise burst or a gap a real step of that size is only believed when the old reference
   expires (RELOCK_MS = 2 s); invalid meanwhile (E07 possible), E06 up to about 1 s late with random pulse loss.
3. `server.js` comments (trust proxy, clientAddr) and `.env.example` (HOST): "reverse proxy / tunnel" instead of the
   product name. The functional header name `CF-Connecting-IP` stays.
4. `review-handoff/server/check.sh`: the AMBIG pin follows the new sentence; one `hasnt` for the old wording; one `has`
   for the ppr-1 sentence (461 -> 463 checks).

Not changed (reported by the documentation check, low): firmware HELP_TEXT does not list some aliases (cfg, set rpmcal,
scan wifi, check ota, set ota check|confirm|cancel|host, esccal off, set wifi disconnect) and omits two thermal
conditions of the purge decision; the dashboard loopback warning text; the `VER=8.0` literal in the docs.
