// Names kept as they are in a translation: a player called Shadow came out as
// Gölge, "shadow" (Batin, 2026-12-28).
//
// A name is written with a capital inside a sentence too, nearly always. Of
// the ones found, only those the translation changed are done again, with a
// code in their place the translator leaves alone. Words that are capitalised
// in English and do have a translation (Monday, Turkey, Christmas) are left
// to it. For English captions: there a capital says this much.
"use strict";

const CODES = ["XQ7", "ZK4", "QV9", "XJ3"];

const OTHERS = `god lord jesus christ christian christianity muslim islam islamic jew jewish hebrew bible quran
christmas easter halloween thanksgiving xmas santa ramadan new year
earth moon sun mars venus jupiter saturn mercury neptune uranus pluto
europe european africa african asia asian america american americans britain british england scotland scottish ireland wales
arab arabs mexican brazilian canadian australian indian egyptian austrian swiss belgian argentinian colombian cuban israeli
iranian iraqi syrian pakistani scandinavian latin roman greek viking vikings russian russians germans turks
london rome paris athens moscow venice florence milan naples vienna prague warsaw cairo jerusalem damascus baghdad mecca
geneva brussels copenhagen lisbon beijing istanbul cyprus crete mediterranean atlantic pacific arctic antarctica alps
mr mrs ms miss dr sir madam king queen prince princess president captain general doctor professor mom dad mommy daddy grandma
grandpa uncle aunt mister chef coach officer
internet ok okay oh yeah yes no hey hi hello wow whoa uh um ah aw oops damn bro dude guys man i im ill ive id
north south east west northern southern eastern western middle united states kingdom republic street avenue
turkey holland czech burma macedonia swaziland usa uk england persia
chapter part day round level episode season video game music applause laughter`;

// Countries, languages, months and days, from Node's own tables.
let known = null;
function translatable() {
  if (known) return known;
  known = new Set(OTHERS.split(/\s+/));
  const add = text => text && text.toLowerCase().split(/[^a-z]+/).forEach(w => w.length > 2 && known.add(w));
  const letters = [..."ABCDEFGHIJKLMNOPQRSTUVWXYZ"];
  for (const [type, small] of [["region", false], ["language", true]]) {
    let names;
    try { names = new Intl.DisplayNames(["en"], { type, fallback: "none" }); } catch { continue; }
    for (const a of letters) for (const b of letters) {
      try { add(names.of(small ? (a + b).toLowerCase() : a + b)); } catch { }
    }
  }
  for (let i = 0; i < 12; ++i) add(new Date(Date.UTC(2024, i, 1)).toLocaleString("en", { month: "long", timeZone: "UTC" }));
  for (let i = 1; i < 8; ++i) add(new Date(Date.UTC(2024, 0, i)).toLocaleString("en", { weekday: "long", timeZone: "UTC" }));
  return known;
}

// The names in these sentences, from all of them together.
function find(texts) {
  const seen = new Map();
  for (const text of texts) {
    // Shouted ("LET'S GO"), capitals say nothing.
    const letters = text.replace(/[^A-Za-z]/g, "");
    if (letters.length > 3 && letters.replace(/[^A-Z]/g, "").length > letters.length * 0.6) continue;
    let first = true;
    for (const raw of text.split(/\s+/)) {
      if (!raw || /^(?:>>|-|\[.*\])$/.test(raw)) { if (raw === ">>" || raw === "-") first = true; continue; }
      const m = raw.match(/^["'“‘(]*([A-Za-z]{3,})(?:['’]s)?[^A-Za-z]*$/);
      if (m) {
        const key = m[1].toLowerCase();
        const s = seen.get(key) || { inside: 0, start: 0, small: 0 };
        if (/^[A-Z][a-z]+$/.test(m[1])) first ? ++s.start : ++s.inside;
        else if (/^[a-z]+$/.test(m[1])) ++s.small;
        seen.set(key, s);
      }
      first = /[.?!:…]["'”’)\]]*$/.test(raw);
    }
  }
  const names = new Set();
  for (const [key, s] of seen)
    if (s.inside >= 2 && s.small <= (s.inside + s.start) * 0.25 && !translatable().has(key))
      names.add(key[0].toUpperCase() + key.slice(1));
  // What stands beside a name inside a sentence ("the Game Awards"), so it is
  // known at the start of one as well.
  names.phrases = new Set();
  for (const text of texts) for (const run of runs(text))
    if (run.at > 0 && run.words.length > 1 && run.words.some(w => names.has(w))) names.phrases.add(run.words.join(" "));
  return names;
}

// Words with a capital one after the other, only spaces between: "Substance
// Painter" is one name, and half of it translated is worse than all.
function runs(text) {
  return [...text.matchAll(/(?<![A-Za-z'’])[A-Z][a-z]+(?: [A-Z][a-z]+)*(?![A-Za-z])/g)].map(m => ({ at: m.index, words: m[0].split(" ") }));
}

// The names in one sentence, whole, longest first.
function inText(text, names) {
  const found = new Set();
  for (const run of runs(text)) {
    let words = run.words;
    // The first word has its capital from the sentence: "Hello Shadow".
    if (words.length > 1 && !names.has(words[0]) && /(?:^|[.?!:…>]["'”’)]*\s*)$/.test(text.slice(0, run.at)) && !names.phrases.has(words.join(" ")))
      words = words.slice(1);
    if (words.some(w => names.has(w))) found.add(words.join(" "));
  }
  for (const m of text.matchAll(/(?<![A-Za-z])[A-Z]{3,}(?![A-Za-z])/g)) {   // shouted
    const name = m[0][0] + m[0].slice(1).toLowerCase();
    if (names.has(name)) found.add(name);
  }
  return [...found].sort((a, b) => b.length - a.length);
}
const word = name => new RegExp(`(?<![A-Za-z])(?:${name}|${name.toUpperCase()})(?![A-Za-z])`, "g");
const has = (text, name) => new RegExp(`(?<!\\p{L})${name}`, "iu").test(text);

// -- Turkish endings -----------------------------------------------------------

// The code is read with endings of its own ("yedi": XQ7'ye); the name takes
// its own (Shadow'a), by its last vowel and letter.
const FORMS = [
  [/^y?[ea]$/, v => v.open + v.low], [/^n?[ıiuü]n$/, v => (v.open && "n") + v.high + "n"], [/^y?[ıiuü]$/, v => v.open + v.high],
  [/^[dt][ea]$/, v => v.hard + v.low], [/^[dt][ea]n$/, v => v.hard + v.low + "n"], [/^y?l[ea]$/, v => v.open + "l" + v.low],
  [/^l[ea]r$/, v => "l" + v.low + "r"], [/^y?m[ıiuü]ş$/, v => v.open + "m" + v.high + "ş"], [/^[dt][ıiuü]r$/, v => v.hard + v.high + "r"],
  [/^y?[dt][ıiuü]$/, v => (v.open || "") + v.hard + v.high], [/^y?s[ea]$/, v => v.open + "s" + v.low],
];
function ending(name, suffix) {
  const vowel = (name.toLowerCase().match(/[aeiouy](?=[^aeiouy]*$)/) || ["e"])[0];
  const back = "aou".includes(vowel), last = name.slice(-1).toLowerCase();
  const v = {
    low: back ? "a" : "e", high: vowel === "a" ? "ı" : back ? "u" : "i",
    open: "aeiouy".includes(last) ? "y" : "", hard: "fstkchpqx".includes(last) ? "t" : "d",
  };
  const form = FORMS.find(([shape]) => shape.test(suffix));
  return form ? form[1](v) : suffix;
}

// -- the translation -----------------------------------------------------------

// `translate` (texts -> texts), keeping `names`.
function keeping(translate, names, to) {
  if (!names.size) return translate;
  return texts => {
    const said = translate(texts);
    const again = [];
    texts.forEach((text, i) => {
      const inside = inText(text, names);
      if (inside.length > CODES.length || inside.every(n => has(said[i], n))) return;
      again.push({ i, inside, text: inside.reduce((t, n, k) => t.replace(word(n), CODES[k]), text) });
    });
    if (!again.length) return said;
    translate(again.map(a => a.text)).forEach((t, k) => {
      const { i, inside } = again[k];
      if (!inside.every((_, c) => t.includes(CODES[c]))) return;   // lost: as it was
      inside.forEach((name, c) => {
        t = t.replace(new RegExp(`${CODES[c]}(?:(['’])(?:\\p{L}+['’])*(\\p{L}+))?`, "gu"),
                      (_, mark, suffix) => suffix ? name + mark + (to === "tr" ? ending(name, suffix) : suffix) : name);
      });
      said[i] = t;
    });
    return said;
  };
}

module.exports = { find, keeping, ending };
