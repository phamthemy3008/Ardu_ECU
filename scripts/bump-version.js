// Version bump used by CI (compile-firmware.yml). Rewrites ONLY these explicit markers:
//   version.json            "version" (+ "Version vX.Y" inside "description"), "updatedAt"
//   package.json            "version" (X.Y.0); package-lock.json root "version" (same value) if the file exists
//   ECU_ManualV1.ino        #define ECU_FW_VERSION "X.Y"  (required; legacy VER=X.Y / VERSION X.Y literals too if present)
//   Tools/index.html        "Web UI vX.Y"
//   Docs/CHANGELOG.md       new "## [vX.Y] - date" entry ("## [Unreleased]" becomes that entry if present)
//   README.md (root and PROJECT_CURRENT): "(Version X.Y)" in the H1 title, "**...**: Phiên bản vX.Y", "**Cập nhật**: date"
// Usage: node scripts/bump-version.js              X.Y -> X.(Y+1)
//        node scripts/bump-version.js --set 8.3    explicit version (format X.Y)
//        node scripts/bump-version.js --check      show the markers found, change nothing
//        add --dry-run to print the changes without writing any file
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const rootDir = path.resolve(__dirname, '..');

const versionJsonPath = path.join(rootDir, 'version.json');
const packageJsonPath = path.join(rootDir, 'package.json');
const packageLockPath = path.join(rootDir, 'package-lock.json');
const indexHtmlPath = path.join(rootDir, 'PROJECT_CURRENT', 'Tools', 'index.html');
const inoPath = path.join(rootDir, 'PROJECT_CURRENT', 'Firmware', 'ECU_ManualV1', 'ECU_ManualV1.ino');
const changelogPath = path.join(rootDir, 'PROJECT_CURRENT', 'Docs', 'CHANGELOG.md');
const readmePaths = [path.join(rootDir, 'README.md'), path.join(rootDir, 'PROJECT_CURRENT', 'README.md')];

const VERSION_RE = /^\d+\.\d$/;
const FW_DEFINE_RE = /^([ \t]*#[ \t]*define[ \t]+ECU_FW_VERSION[ \t]+")(\d+\.\d+)(")/gm;
const inGithubActions = process.env.GITHUB_ACTIONS === 'true';

const rel = (p) => path.relative(rootDir, p) || p;
const read = (p) => fs.readFileSync(p, 'utf8');
function fail(msg) {
  console.error(inGithubActions ? `::error::${msg}` : `ERROR: ${msg}`);
  process.exit(1);
}
function warn(msg) {
  console.warn(inGithubActions ? `::warning::${msg}` : `WARNING: ${msg}`);
}

// Replace `re` in `text`; returns { text, count }.
function replaceCount(text, re, replacement) {
  let count = 0;
  const out = text.replace(re, (...m) => {
    count++;
    return typeof replacement === 'function' ? replacement(...m) : replacement;
  });
  return { text: out, count };
}

// Short line diff for --dry-run output (long lines are cut around the first difference).
function clip(line, other) {
  if (line.length <= 160) return line;
  let i = 0;
  while (i < line.length && line[i] === other[i]) i++;
  const from = Math.max(0, i - 60);
  return `${from > 0 ? '…' : ''}${line.slice(from, from + 120)}${from + 120 < line.length ? '…' : ''}`;
}
function printDiff(file, before, after) {
  const a = before.split('\n');
  const b = after.split('\n');
  console.log(`--- ${file}`);
  if (a.length === b.length) {
    a.forEach((line, i) => {
      if (line !== b[i]) console.log(`  L${i + 1}\n  - ${clip(line, b[i])}\n  + ${clip(b[i], line)}`);
    });
    return;
  }
  let s = 0;
  while (s < a.length && s < b.length && a[s] === b[s]) s++;
  let ea = a.length - 1;
  let eb = b.length - 1;
  while (ea >= s && eb >= s && a[ea] === b[eb]) { ea--; eb--; }
  console.log(`  L${s + 1}`);
  for (let i = s; i <= ea; i++) console.log(`  - ${a[i]}`);
  for (let i = s; i <= eb; i++) console.log(`  + ${b[i]}`);
}

function parseArgs(argv) {
  const opts = { check: false, dryRun: false, set: null };
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--check') opts.check = true;
    else if (a === '--dry-run') opts.dryRun = true;
    else if (a === '--set') {
      opts.set = argv[++i];
      if (opts.set === undefined) fail('--set needs a version (format X.Y, e.g. 8.3)');
    } else fail(`unknown argument "${a}" (use --set X.Y, --check, --dry-run)`);
  }
  return opts;
}

function run() {
  const opts = parseArgs(process.argv.slice(2));

  if (!fs.existsSync(versionJsonPath)) fail(`${rel(versionJsonPath)} not found`);
  const versionData = JSON.parse(read(versionJsonPath));
  const currentVersionStr = String(versionData.version ?? '');
  if (!VERSION_RE.test(currentVersionStr)) {
    fail(`${rel(versionJsonPath)}: "version" must have the form X.Y (found "${currentVersionStr}")`);
  }

  // The firmware marker is mandatory: without it the binary would not carry the new version.
  if (!fs.existsSync(inoPath)) fail(`firmware source ${rel(inoPath)} not found`);
  const inoText = read(inoPath);
  const fwMatches = [...inoText.matchAll(FW_DEFINE_RE)];
  if (fwMatches.length !== 1) {
    fail(`${rel(inoPath)}: expected exactly one line '#define ECU_FW_VERSION "X.Y"' (found ${fwMatches.length}); ` +
      'the firmware version marker is required - nothing was changed');
  }
  const fwVersion = fwMatches[0][2];
  if (fwVersion !== currentVersionStr) {
    warn(`${rel(inoPath)} has ECU_FW_VERSION "${fwVersion}" but version.json has "${currentVersionStr}"`);
  }

  let newVersionStr = currentVersionStr;
  if (opts.set !== null) {
    if (!VERSION_RE.test(opts.set)) fail(`--set ${opts.set}: version must have the form X.Y (e.g. 8.3)`);
    newVersionStr = opts.set;
  } else if (!opts.check) {
    const [maj, min] = currentVersionStr.split('.').map(Number);
    newVersionStr = min === 9 ? `${maj + 1}.0` : `${maj}.${min + 1}`;
  }

  if (opts.check) {
    console.log(`Current version: v${currentVersionStr} (version.json)`);
    console.log(`  ${rel(inoPath)}: ECU_FW_VERSION "${fwVersion}"`);
    if (fs.existsSync(packageJsonPath)) console.log(`  package.json: ${JSON.parse(read(packageJsonPath)).version}`);
    if (fs.existsSync(indexHtmlPath)) {
      const m = read(indexHtmlPath).match(/Web UI v\d+\.\d+/g) || [];
      console.log(`  ${rel(indexHtmlPath)}: ${m.length ? m.join(', ') : 'no "Web UI vX.Y" marker'}`);
    }
    return;
  }

  console.log(`Version transition: ${currentVersionStr} -> ${newVersionStr}${opts.dryRun ? ' (dry run, nothing is written)' : ''}`);
  const nowIso = new Date().toISOString();
  const dateStr = nowIso.split('T')[0];
  const planned = []; // { file, before, after, note }
  const plan = (file, before, after, note) => planned.push({ file, before, after, note });

  // 1. version.json
  {
    const before = read(versionJsonPath);
    versionData.version = newVersionStr;
    versionData.updatedAt = nowIso;
    if (typeof versionData.description === 'string') {
      versionData.description = versionData.description.replace(/Version v\d+\.\d+/, `Version v${newVersionStr}`);
    }
    plan(versionJsonPath, before, JSON.stringify(versionData, null, 2) + '\n', `v${newVersionStr}`);
  }

  // 2. package.json + package-lock.json (root package version only)
  if (fs.existsSync(packageJsonPath)) {
    const before = read(packageJsonPath);
    const pkg = JSON.parse(before);
    pkg.version = `${newVersionStr}.0`;
    plan(packageJsonPath, before, JSON.stringify(pkg, null, 2) + '\n', pkg.version);
  }
  if (fs.existsSync(packageLockPath)) {
    const before = read(packageLockPath);
    const lock = JSON.parse(before);
    lock.version = `${newVersionStr}.0`;
    if (lock.packages && lock.packages['']) lock.packages[''].version = `${newVersionStr}.0`;
    plan(packageLockPath, before, JSON.stringify(lock, null, 2) + '\n', `root package ${lock.version}`);
  }

  // 3. index.html
  if (fs.existsSync(indexHtmlPath)) {
    const before = read(indexHtmlPath);
    const r = replaceCount(before, /Web UI v\d+\.\d+/g, `Web UI v${newVersionStr}`);
    if (r.count === 0) warn(`${rel(indexHtmlPath)}: no "Web UI vX.Y" marker found (unchanged)`);
    plan(indexHtmlPath, before, r.text, r.count ? `Web UI v${newVersionStr} (${r.count} marker(s))` : 'no marker (unchanged)');
  }

  // 4. Firmware: the define (checked above) + legacy literals if they still exist
  {
    let t = replaceCount(inoText, FW_DEFINE_RE, (m, pre, ver, post) => `${pre}${newVersionStr}${post}`).text;
    const legacyVer = replaceCount(t, /\bVER=\d+\.\d+/g, `VER=${newVersionStr}`);
    const legacyVersion = replaceCount(legacyVer.text, /\bVERSION \d+\.\d+/g, `VERSION ${newVersionStr}`);
    t = legacyVersion.text;
    const legacy = legacyVer.count + legacyVersion.count;
    plan(inoPath, inoText, t, `ECU_FW_VERSION "${newVersionStr}"${legacy ? ` + ${legacy} legacy literal(s)` : ''}`);
  }

  // 5. CHANGELOG.md
  if (fs.existsSync(changelogPath)) {
    const before = read(changelogPath);
    const autoLines = `- **CI/CD Auto Release**: Automatically incremented version to v${newVersionStr}.\n` +
      `- Synchronized Web UI v${newVersionStr} and Firmware ECU_ManualV1.ino (VER=${newVersionStr}).\n`;
    let after = before;
    let note;
    if (before.includes(`## [v${newVersionStr}]`)) {
      note = `section [v${newVersionStr}] already present (unchanged)`;
    } else if (/^## \[Unreleased\][^\n]*$/im.test(before)) {
      after = before.replace(/^## \[Unreleased\][^\n]*(?:\n|$)/im, `## [v${newVersionStr}] - ${dateStr}\n${autoLines}`);
      note = `[Unreleased] -> [v${newVersionStr}]`;
    } else {
      const entry = `## [v${newVersionStr}] - ${dateStr}\n${autoLines}\n`;
      const title = before.match(/^# [^\n]*\n+/);
      after = title ? title[0] + entry + before.slice(title[0].length) : entry + before;
      note = `added section [v${newVersionStr}]`;
    }
    plan(changelogPath, before, after, note);
  }

  // 6. READMEs: header markers only (never other version numbers in the text)
  for (const rPath of readmePaths) {
    if (!fs.existsSync(rPath)) continue;
    const before = read(rPath);
    const title = replaceCount(before, /^(# [^\n]*\(Version )\d+\.\d+(\))/m, (m, a, b) => `${a}${newVersionStr}${b}`);
    const status = replaceCount(title.text, /^(\*\*[^*\n]+\*\*:[ \t]*Phiên bản v)\d+\.\d+/m, (m, a) => `${a}${newVersionStr}`);
    const date = replaceCount(status.text, /^(\*\*Cập nhật\*\*:[ \t]*)\d{4}-\d{2}-\d{2}/m, (m, a) => `${a}${dateStr}`);
    const n = title.count + status.count + date.count;
    plan(rPath, before, date.text, n ? `${n} header marker(s)` : 'no header marker (unchanged)');
  }

  for (const p of planned) {
    const changed = p.before !== p.after;
    if (opts.dryRun) {
      if (changed) printDiff(rel(p.file), p.before, p.after);
      else console.log(`--- ${rel(p.file)}: unchanged (${p.note})`);
    } else if (changed) {
      fs.writeFileSync(p.file, p.after, 'utf8');
      console.log(`[✓] ${rel(p.file)}: ${p.note}`);
    } else {
      console.log(`[-] ${rel(p.file)}: ${p.note}`);
    }
  }
  console.log(opts.dryRun ? `Dry run done (v${newVersionStr}).` : `Successfully bumped project version to v${newVersionStr}`);
}

run();
