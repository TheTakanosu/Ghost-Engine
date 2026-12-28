// English as it is said, in words the translator knows. It learned from
// written text: shouted capitals came out as nonsense, "a new sub" as a
// submarine, "loot the chest" as somebody's chest (Batin, 2026-12-28). Each
// of these was tried in the engine before and after; what did not get better
// is not here.
"use strict";

// Slang of games means something else elsewhere (a clutch, a chest), so it
// is only for a video that talks about one.
const GAME = /\b(minecraft|fortnite|roblox|valorant|gta|steam|spawn\w*|respawn\w*|server|lobby|loot\w*|pvp|npc|fps|xp|mobs?|creepers?|enderman|emeralds?|totems?|biome|gameplay|gamers?|boss fight|speedrun\w*|hitbox|nerf\w*|noob|headshot|ranked|matchmaking|respawn|hotbar|tnt|console|playable|multiplayer|hp|dps)\b/gi;
const SELLING = /\b(steam|demo|wishlist\w*|early access|trailer)\b/i;

const ALWAYS = [
  // YouTube's bleep: a thing after "a", else the end of what was being said.
  [/\bwhat the \[\s*_+\s*\][?!.]*/gi, "what?"], [/\bholy \[\s*_+\s*\][?!.]*/gi, "wow!"], [/\b(of|a|the|my|your|his|this|that) \[\s*_+\s*\]/gi, "$1 thing"],
  [/([a-z]) \[\s*_+\s*\] (?=[A-Z])/g, "$1. "], [/\[\s*_+\s*\]/g, ""],
  [/^yo\b,?\s*/i, "hey, "], [/([,.!?] )yo\b,?\s*/gi, "$1hey, "],
  [/\b(?:uh|um|uhm|erm)\b,?\s*/gi, ""],
  [/\bliterally\s+/gi, ""], [/\b(?:kind|sort) of (?=\w+(?:ing|y|ed|ready|bad|good)\b)/gi, ""],
  [/\bgonna\b/gi, "going to"], [/\bwanna\b/gi, "want to"], [/\bgotta\b/gi, "have to"],
  [/\b(?:you've|you) got to be (?:joking|kidding)(?: me)?\b/gi, "you are joking"],
  [/\b(I|you|we|they)(?:'ve)? got to (?=\w)/gi, "$1 have to "],
  [/\bwhat(?:'s| is) up,? (?:guys|everybody|everyone)\b[?!.]*/gi, "hello everyone!"],
  [/\bwithout further ado,?\s*/gi, ""],
  [/^what the (?=wait|hell|heck|oh|no)\b/i, ""], [/\bmy bad\b/gi, "sorry"], [/(^|[.?!] )no way[!.]*$/i, "$1I can't believe it!"],
  [/\bfreaking\s+/gi, ""], [/^oh boy\b/i, "oh no"],
  [/\b(new|more|\d+) sub(s?)\b/gi, "$1 subscriber$2"], [/\b(?:the|your|my) subs\b/gi, "the subscribers"],
];
const IN_GAMES = [
  [/\bstrats\b/gi, "tactics"], [/\bstrat\b/gi, "tactic"], [/\bskins\b/gi, "costumes"], [/\bskin\b/gi, "costume"],
  [/\b(?:some )?logs\b/gi, "some wood"], [/\b(?:is|was) bait\b/gi, "is a trap"],
  [/\bspawning\b/gi, "appearing"], [/\bspawned\b/gi, "appeared"], [/\b(he|she|it) spawns\b/gi, "$1 appears"],
  [/\bchests\b/gi, "wooden boxes"], [/\bchest\b/gi, "wooden box"],
  [/\bnerfed\b/gi, "weakened"], [/\bbuffed\b/gi, "strengthened"],
  [/\bone[- ]shot(?:ted)? (him|her|them|me|it)\b/gi, "killed $1 with one shot"],
  [/\b(?:rage|raged) quit\b/gi, "got angry and left"], [/^gg\b/i, "good game"],
  [/\bI'm lagging\b/gi, "my game is freezing"], [/\bI'm afk\b/gi, "I'm away"],
  [/\b(is|was|'s) clutch\b/gi, "$1 a great save"], [/\b(he|she|I|you|they)('s|'m|'re) cracked\b/gi, "$1$2 very good"],
  [/\block in\b/gi, "focus"], [/\blet(?:'s| us) cook\b/gi, "let's get started"], [/\blet (?:me|him|her|them) cook\b/gi, "leave it to me"],
  [/\bthat'?s fire\b/gi, "that's great"], [/,? ?\bno cap\b/gi, ""],
];
const RELEASED = [
  [/\brelease\b(?= (?:the game|it|today|tomorrow|this|my|our|on|in|[A-Z]))/g, "publish"], [/\breleased\b/g, "published"],
  [/\bready for release\b/gi, "ready to publish"],
];

const SOUNDS = {
  tr: { music: "müzik", applause: "alkış", laughter: "gülüşmeler", laughs: "gülüyor", laughing: "gülüyor", cheering: "tezahürat",
        cheers: "tezahürat", screaming: "çığlık", screams: "çığlık", gasps: "şaşkınlık", gasp: "şaşkınlık",
        sighs: "iç çekiyor", snorts: "burnundan gülüyor", clears_throat: "boğazını temizliyor", singing: "şarkı söylüyor",
        crying: "ağlıyor", shouting: "bağırıyor", yelling: "bağırıyor", whispering: "fısıldıyor", groaning: "inliyor", foreign: "yabancı dil" },
};

// Said alone, a word or two gives the engine nothing to go by ("Wait." was
// "Beklek dur."), and these are half of what is said in a game.
const SHORT = {
  tr: { wait: "Bekle", "wait wait": "Bekle, bekle", "wait wait wait": "Bekle, bekle, bekle", "hold on": "Dur bir", stop: "Dur", nice: "Güzel",
        what: "Ne", "what the": "Ne", huh: "Ha", no: "Hayır", "no no": "Hayır, hayır", "no no no": "Hayır, hayır, hayır", nope: "Yok",
        yes: "Evet", yeah: "Evet", yep: "Evet", "yes sir": "Evet", okay: "Tamam", ok: "Tamam", "all right": "Pekâlâ", alright: "Pekâlâ",
        right: "Doğru", sure: "Tabii", hey: "Hey", hello: "Merhaba", hi: "Selam", oh: "Oh", bro: "Kardeşim", dude: "Dostum", man: "Dostum",
        guys: "Çocuklar", "guys guys": "Çocuklar, çocuklar", "guys guys guys": "Çocuklar, çocuklar, çocuklar", "let's go": "Hadi", "come on": "Hadi ama",
        go: "Git", "go go": "Koş, koş", "go go go": "Koş, koş, koş", run: "Kaç", help: "Yardım edin", sorry: "Özür dilerim", thanks: "Teşekkürler", "thank you": "Teşekkür ederim",
        please: "Lütfen", why: "Neden", where: "Nerede", who: "Kim", how: "Nasıl", really: "Gerçekten mi", "oh my god": "Aman Tanrım",
        "oh my gosh": "Aman Tanrım", "oh my lord": "Aman Tanrım", "oh no": "Olamaz", "i can't believe it": "İnanamıyorum", "good game": "İyi oyundu",
        perfect: "Mükemmel", exactly: "Aynen", "never mind": "Boş ver", nevermind: "Boş ver", "watch out": "Dikkat et", "i'm dead": "Öldüm",
        "leave it to me": "Bana bırak", "let's get started": "Başlayalım" },
};
function short(text, to) {
  const known = SHORT[to] && SHORT[to][text.toLowerCase().replace(/’/g, "'").replace(/[^a-z' ]/g, "").trim()];
  if (!known) return null;
  // "really" asks by itself; the others end as they were said.
  const end = (text.match(/[.?!…]+$/) || [""])[0];
  return known + (/ mi$/.test(known) ? "?" : end);
}

const letters = text => text.replace(/\[[^\]]*\]|[^A-Za-z]/g, "");
const shouted = text => { const l = letters(text); return l.length > 3 && l.replace(/[^A-Z]/g, "").length > l.length * 0.6; };
const capital = text => text.replace(/^((?:\[[^\]]*\]|[^A-Za-z[])*)([a-z])/, (_, a, b) => a + b.toUpperCase());

// `texts`: the whole video's, to know its subject and which capitals are a
// word's own (TNT) and which are shouting.
function plain(texts, names) {
  const small = new Set(), own = new Set();
  for (const t of texts) {
    const loud = shouted(t);
    for (const w of t.match(/[A-Za-z]+(?:'[a-z]+)?/g) || [])
      if (/^[a-z']+$/.test(w)) small.add(w);
      else if (!loud && w.length > 1 && w === w.toUpperCase()) own.add(w);
  }
  const all = texts.join(" ");
  const game = new Set((all.match(GAME) || []).map(w => w.toLowerCase())).size >= 3;
  const rules = [...ALWAYS, ...(game ? IN_GAMES : []), ...(game && SELLING.test(all) ? RELEASED : [])];

  return text => {
    const loud = shouted(text);
    let t = text.replace(/[A-Z]+(?:['’][A-Z]+)*/g, (w, at) => {
      if (w.length < 2 || /[a-z]/.test(text[at + w.length] || "")) return w === "I" || !loud ? w : w;
      const low = w.toLowerCase(), name = w[0] + low.slice(1);
      if (names.has(name)) return name;
      if (own.has(w) && !small.has(low)) return w;
      return loud || small.has(low) ? low.replace(/^i(?=['’]|$)/, "I") : w;
    });
    for (const [from, to] of rules) t = t.replace(from, to);
    // Said twice while thinking: "I'm I'm", "I don't I don't know". Not "no, no".
    t = t.replace(/\b([A-Za-z]+(?:['’][a-z]+)?(?: [A-Za-z]+(?:['’][a-z]+)?){0,4}) (?=\1\b)/gi,
                  (all, w) => /^(?:no|very|really|go|ha|so|bye|yeah|wait|that|had|guys|please)$/i.test(w) ? all : "");
    return capital(t.replace(/\s+([,.!?])/g, "$1").replace(/\s+/g, " ").replace(/^[,.\s]+/, "").trim());
  };
}

// `translate` (texts -> texts), given them as `plain` says them. Two people in
// one sentence are translated apart; sounds in brackets by a list.
function said(translate, texts, names, to) {
  const easier = plain(texts, names), sounds = SOUNDS[to];
  return some => {
    const asked = [], built = some.map(text => {
      const marks = [];
      let t = text;
      if (sounds) t = t.replace(/\[([A-Za-z ]+)\]/g, (all, what) => {
        const known = sounds[what.trim().toLowerCase().replace(/ /g, "_")];
        if (!known) return all;
        if (!marks.includes(`[${known}]`)) marks.push(`[${known}]`);
        return " ";
      });
      const parts = t.split(/\s*>>\s*/).map(easier).filter(p => /[\p{L}\p{N}]/u.test(p));
      if (!parts.length && !marks.length) parts.push(text);
      return { marks, parts: parts.map(p => ({ known: short(p, to), at: p })) };
    });
    for (const b of built) for (const p of b.parts) if (p.known === null) p.ask = asked.push(p.at) - 1;
    const answers = asked.length ? translate(asked) : [];
    // The engine puts a dash before some lines, as in a script.
    const answer = p => p.known !== null ? p.known : /^-/.test(p.at) ? answers[p.ask] : answers[p.ask].replace(/^-\s*/, "");
    return built.map(({ marks, parts }) =>
      [...marks, parts.map((p, i) => i < parts.length - 1 ? answer(p).replace(/,\s*$/, "") : answer(p)).join(" - ")].filter(Boolean).join(" "));
  };
}

module.exports = { plain, said };
