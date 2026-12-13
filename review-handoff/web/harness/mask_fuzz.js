// Console masking of "set wifi" (maskSecrets in index.html) against a JS port of the firmware's own parse
// (ECU_ManualV1.ino: handleCommand trims the line, matches "set wifi" + blank case-insensitively, "off" / "disconnect"
// switch Wi-Fi off, the name is a closed quoted run (an unterminated quote is refused), else the text up to the first
// blank; the password is the rest of the line after the name, leading blanks removed).
//
// Rule checked for every generated line:
//  - a line the page can send (printable ASCII, at most 250 characters, after normCmd): maskSecrets must return exactly
//    "<line up to the end of the name> ****" when the firmware sees a password (or an unterminated quote), and the
//    line unchanged otherwise ("set wifi off", "set wifi disconnect", a name without password, other commands);
//  - any other line (tab / non-ASCII, only shown in a "not sent" toast): no character after the name may be shown.
//
// Run:  node mask_fuzz.js            (reads PROJECT_CURRENT/Tools/index.html of this repository, or $ECU_REPO)
//       exit 0 = no line with a password character left and no difference from the firmware's parse.
// s35_adv_cmd.js runs the same lines through the page itself (fuzzLines / expectMask exported below).
const fs = require('fs');
const path = require('path');

// Port of handleCommand's "set wifi" branch. Returns null when the firmware does not take the line as "set wifi".
function fwSetWifi(line) {
  const ws = /^[ \t\n\v\f\r]+|[ \t\n\v\f\r]+$/g;         // Arduino String::trim (isspace)
  const s = line.replace(ws, '');
  const cmd = s.toLowerCase();
  if (!cmd.startsWith('set wifi')) return null;
  if (cmd.length > 8 && cmd[8] !== ' ') return null;      // cmdArg: keyword followed by a blank
  const a = cmd.slice(9).replace(ws, '');
  if (a === 'off' || a === 'disconnect') return { off: true };
  const tail = s.slice(9);
  const args = tail.replace(ws, '');
  const base = 9 + (args.length ? tail.indexOf(args) : tail.length);
  if (args[0] === '"') {
    const q = args.indexOf('"', 1);
    if (q < 0) return { unterminated: true, nameEnd: base + 1 };
    return { name: args.slice(1, q), pass: args.slice(q + 1).replace(/^ +/, ''), nameEnd: base + q + 1 };
  }
  const sp = args.indexOf(' ');
  return { name: sp < 0 ? args : args.slice(0, sp), pass: sp < 0 ? '' : args.slice(sp + 1).replace(/^ +/, ''), nameEnd: base + (sp < 0 ? args.length : sp) };
}

// What the console must show for line c (c as sent: the output of the page's normCmd).
function expectMask(c) {
  const p = fwSetWifi(c);
  if (p && (p.unterminated || (p.pass !== undefined && p.pass !== ''))) return c.slice(0, p.nameEnd) + ' ****';
  return c;
}

// true when masked shows a character that the firmware would store as password
function leaks(c, masked) {
  const p = fwSetWifi(c);
  if (!p || p.off || !(p.unterminated || p.pass)) return false;
  let shown;                                              // characters of c that masked shows
  if (masked === c) shown = c.length;
  else if (masked.endsWith(' ****') && c.startsWith(masked.slice(0, -5))) shown = masked.length - 5;
  else return true;                                       // anything else: treat as shown
  return /\S/.test(c.slice(p.nameEnd, shown));
}

// Deterministic line set: every sequence of up to 5 tokens behind several spellings of the keyword, plus random lines.
function fuzzLines(randomCount = 20000) {
  const PREFIX = ['set wifi ', 'SET WIFI ', 'Set Wifi   ', '  set  wifi ', 'set\twifi ', 'set wifi', 'set wifix ', 'set  wifi'];
  const TOK = ['a', 'Q', '"', ' ', 'off', 'DisConnect', '#7F', '|='];
  const out = new Set();
  const rec = (acc, depth) => {
    for (const p of PREFIX) out.add(p + acc);
    if (depth === 5) return;
    for (const t of TOK) rec(acc + t, depth + 1);
  };
  rec('', 0);
  let seed = 12345;
  const rnd = (n) => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed % n; };
  const CH = 'aZ9 " \'#|=\\x\tÄ  ';
  for (let i = 0; i < randomCount; i++) {
    let s = PREFIX[rnd(PREFIX.length)];
    const len = rnd(40);
    for (let k = 0; k < len; k++) s += CH[rnd(CH.length)];
    out.add(s);
  }
  for (const s of ['set wifi "Net"pw9secretA', 'set wifi "My Net"pw9secretB', 'set wifi Plain pw9secretC', 'set wifi off', 'set wifi disconnect',
    'set wifi ""', 'set wifi "" pw', 'set wifi ""pw', 'set wifi "Net pw9', 'set wifi "', 'set wifi Ne"t pw9', 'set wifi Ne"t"pw9',
    'set wifi "a"b"c', 'set wifi off pw9', 'SET WIFI Plain  pw 9', 'set wifi "My Net"', 'set wifi Plain', 'sdstatus'])
    out.add(s);
  return Array.from(out);
}

function pageFunctions(html) {
  const grab = (name) => {
    const i = html.indexOf('function ' + name + '(');
    if (i < 0) throw new Error('function ' + name + ' not found in index.html');
    let d = 0;
    for (let k = html.indexOf('{', i); k < html.length; k++) {
      if (html[k] === '{') d++;
      else if (html[k] === '}' && --d === 0) return html.slice(i, k + 1);
    }
    throw new Error('unbalanced ' + name);
  };
  return new Function(grab('normCmd') + '\n' + grab('maskSecrets') + '\nreturn { normCmd, maskSecrets };')();
}

// Compare masked results with the firmware rule. items: [{ c, masked }] with c = normCmd(raw line).
function judge(items) {
  const leaked = [], differ = [];
  for (const { c, masked } of items) {
    if (leaks(c, masked)) leaked.push({ c, masked });
    const sendable = /^[\x20-\x7e]+$/.test(c) && c.length <= 250;
    if (sendable && masked !== expectMask(c)) differ.push({ c, masked, want: expectMask(c) });
  }
  return { leaked, differ };
}

module.exports = { fwSetWifi, expectMask, leaks, fuzzLines, pageFunctions, judge };

if (require.main === module) {
  const repo = process.env.ECU_REPO || path.resolve(__dirname, '../../..');
  const html = fs.readFileSync(path.join(repo, 'PROJECT_CURRENT/Tools/index.html'), 'utf8');
  const { normCmd, maskSecrets } = pageFunctions(html);
  const items = fuzzLines().map(raw => normCmd(raw)).filter(Boolean).map(c => ({ c, masked: maskSecrets(c) }));
  const withPass = items.filter(({ c }) => { const p = fwSetWifi(c); return p && (p.unterminated || p.pass); }).length;
  const { leaked, differ } = judge(items);
  console.log(`lines: ${items.length}, with a password for the firmware: ${withPass}, password character shown: ${leaked.length}, different from the firmware parse: ${differ.length}`);
  for (const x of leaked.slice(0, 10)) console.log('LEAK', JSON.stringify(x));
  for (const x of differ.slice(0, 10)) console.log('DIFF', JSON.stringify(x));
  process.exit(leaked.length || differ.length ? 1 : 0);
}
