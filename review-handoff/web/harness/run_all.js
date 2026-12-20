// Runs every sNN_*.js scenario in order; prints their PASS/FAIL lines; exits non-zero if any check failed,
// any scenario crashed, or any scenario timed out.
const { spawnSync } = require('child_process');
const fs = require('fs');
const path = require('path');

const dir = __dirname;
const only = process.argv.slice(2);
const files = fs.readdirSync(dir).filter(f => /^s\d\d_.*\.js$/.test(f)).sort()
  .filter(f => !only.length || only.some(o => f.startsWith(o)));
let pass = 0, fail = 0;
const bad = [];
for (const f of files) {
  const t0 = Date.now();
  const r = spawnSync(process.execPath, [path.join(dir, f)], { cwd: dir, encoding: 'utf8', timeout: 300000 });
  const out = (r.stdout || '') + (r.stderr || '');
  process.stdout.write(out);
  const p = (out.match(/^PASS /gm) || []).length;
  const fl = (out.match(/^FAIL /gm) || []).length;
  pass += p; fail += fl;
  const crashed = r.status !== 0 || r.signal || !/^SUMMARY /m.test(out);
  if (fl || crashed) bad.push(`${f} (fail=${fl}, exit=${r.status}${r.signal ? ', signal=' + r.signal : ''})`);
  console.log(`--- ${f}: ${p} pass, ${fl} fail, ${((Date.now() - t0) / 1000).toFixed(1)} s`);
}
console.log(`\nTOTAL: ${pass} pass, ${fail} fail in ${files.length} scenarios`);
if (bad.length) { console.log('FAILED SCENARIOS:\n  ' + bad.join('\n  ')); process.exit(1); }
console.log('ALL PASS');
