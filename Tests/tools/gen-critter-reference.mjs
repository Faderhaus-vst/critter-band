// Erzeugt Tests/CritterJsReference.h aus der JS-Logik des Entwurfs (Bee.dc.html, HANDOFF §7):
//   node Tests/tools/gen-critter-reference.mjs "<Pfad>/design-quelle/Bee.dc.html"
// Die Funktionen (TY, SC, ident, CH, inScale, degOf, vox) werden wörtlich aus der Datei gelesen und ausgeführt.
import fs from 'node:fs';

const file = process.argv[2];
const src = fs.readFileSync(file, 'utf8');

// eine "const NAME=...;"-Anweisung bis zum Semikolon auf Klammertiefe 0 herauslösen
function statement(name) {
  const start = src.indexOf(`const ${name}=`);
  if (start < 0) throw new Error('nicht gefunden: ' + name);
  let depth = 0, quote = null;
  for (let i = start; i < src.length; i++) {
    const c = src[i];
    if (quote) { if (c === String.fromCharCode(92)) { i++; continue; } if (c === quote) quote = null; continue; }
    if (c === '"' || c === "'" || c === '`') { quote = c; continue; }
    if ('([{'.includes(c)) depth++;
    else if (')]}'.includes(c)) depth--;
    else if (c === ';' && depth === 0) return src.slice(start, i + 1);
  }
  throw new Error('kein Ende: ' + name);
}

const names = ['TY', 'TI', 'SC', 'K', 'inKey', 'deg', 'ident', 'ROM', 'CH', 'inScale', 'degOf', 'vox'];
const body = names.map(statement).join('\n');
const make = new Function('s', body + '\nreturn { TY, CH, inScale, degOf, vox, deg };');

// Index der Typen im Entwurf = Akkord-Art der App (0 Dur ... 11 Power)
const scaleOrder = ['major', 'minor', 'dorian', 'phrygian', 'lydian', 'mixolydian', 'harmonicMinor',
                    'majorPentatonic', 'minorPentatonic', 'chromatic'];
const rows = [];
for (let r = 0; r < 12; r++)
  for (let m = 0; m < 10; m++)
    for (const four of [false, true]) {
      const L = make({ lang: 'de', four, key: { r, m } });
      for (let n = 55; n <= 81; n++) {
        const mel = L.inScale(n);
        const c = L.CH[L.degOf(mel % 12)];
        const t = four ? c.t4 : c.t;
        const ti = L.TY.findIndex(x => x.id === t);
        const tones = L.vox({ r: c.r, t }, mel);
        rows.push(`{ ${r}, hb::scales::${scaleOrder[m]}, ${four ? 1 : 0}, ${n}, ${mel}, ${c.r}, ${ti}, { ${[...tones, -1, -1, -1].slice(0, 3).join(', ')} } }`);
      }
    }

const out = `// ERZEUGT von Tests/tools/gen-critter-reference.mjs aus dem Entwurf (Bee.dc.html) - nicht von Hand ändern.
// Je Zeile: Grundton, Tonleiter, 4 Töne?, gesungene Note, eingerastete Melodie, Akkord-Grundton, Typ, Akkordtöne (vox, -1 = keiner)
#pragma once
namespace critterjs
{
struct Row { int root, scale, four, sung, melody, chordRoot, type; int tones[3]; };
static const Row rows[] = {
${rows.join(',\n')}
};
}
`;
fs.writeFileSync(new URL('../CritterJsReference.h', import.meta.url), out);
console.log(rows.length + ' Zeilen');
