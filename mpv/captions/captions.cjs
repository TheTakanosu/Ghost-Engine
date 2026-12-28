// YouTube's captions, laid out and translated for mpv. Run by
// scripts/captions.lua with node, one job a run:
//
//   node captions.cjs <job.json>
//   {"source": <timedtext address>, "from": "en", "to": "tr" or "",
//    "out": <file.vtt>, "at": <second to begin from>, "until": <seconds of it, 0: all>,
//    "raw": <file.json3>: the source as YouTube gave it, kept, "asked": true: picked by hand,
//    "local": true: may translate here, "fetch": true: may download a language for it}
//
// Lines: YouTube's own captions overlap in time (the line before stays while
// the next is said), which players draw as two captions jumping about. Here
// one caption is on at a time: the line before over the one being said.
//
// Translation: made on this computer by the engine and the models Firefox
// translates pages with (Mozilla, MPL 2.0), downloaded once per language and
// checked against Mozilla's own SHA-256. No text leaves the computer for it.
// YouTube's own is asked for only where that can't be; it mostly answers 429.
//
// Asked too much, YouTube refuses a connection every caption, on its own site
// too (Batin, 2026-12-25). So each text is asked for once and kept, and after
// a refusal nothing is asked for 15 minutes, then 30, 60, 120.
//
// Exit codes: 0 done, 6 YouTube refuses this connection (says for how many
// minutes more it is left alone), 3 the captions could not be had, 4 no way to translate,
// 5 a language has to be downloaded and may not be, 1 anything else.
"use strict";

const fs = require("fs");
const os = require("os");
const path = require("path");
const zlib = require("zlib");
const crypto = require("crypto");
const names = require("./names.cjs");
const spoken = require("./spoken.cjs");

const BASE = path.join(process.env.LOCALAPPDATA || os.tmpdir(), "TheTakanosu", "Ghost Engine", "translate");
const SETTINGS = "https://firefox.settings.services.mozilla.com/v1/buckets/main/collections/";
const FILES = "https://firefox-settings-attachments.cdn.mozilla.net/";
// The engine bergamot-translator.js beside this file was made for.
const WASM = "a3a89d9ad0a4ed8f27bf3e403701b23f5709816f6376438503f2fa5b0182c2dc";
const WASM_AT = "main-workspace/translations-wasm/05082c31-aee8-4249-9e01-c1865afd7520.wasm";
const BLOCKED = path.join(BASE, "youtube-blocked");
const LINE = 42;

class Stop extends Error {
  constructor(code, text) { super(text); this.code = code; }
}

const job = JSON.parse(fs.readFileSync(process.argv[2], "utf8"));
const say = text => { try { fs.writeFileSync(job.out + ".state", text); } catch { } };

// -- YouTube -------------------------------------------------------------------

// Left alone while it refuses: {since, times}. One picked by hand may ask
// again after five minutes.
function blocked() {
  try {
    const b = JSON.parse(fs.readFileSync(BLOCKED, "utf8"));
    const wait = Math.min(120, 15 * 2 ** (b.times - 1)) * 60000;
    return { times: b.times, left: b.since + wait - Date.now(), ago: Date.now() - b.since };
  } catch { return { times: 0, left: 0, ago: Infinity }; }
}

async function captions(address, to) {
  if (!to && job.raw && fs.existsSync(job.raw)) {
    try { return JSON.parse(fs.readFileSync(job.raw, "utf8")); } catch { }
  }
  const before = blocked();
  if (before.left > 0 && !(job.asked && before.ago > 5 * 60000)) throw new Stop(6, `blocked ${Math.ceil(before.left / 60000)}`);
  const url = new URL(address);
  url.searchParams.set("fmt", "json3");
  url.searchParams.delete("tlang");
  if (to) url.searchParams.set("tlang", to);
  const reply = await fetch(url, { signal: AbortSignal.timeout(15000) });
  // A translation is refused by itself, with the captions still given.
  if (reply.status === 429 && !to) {
    keep(BLOCKED, JSON.stringify({ since: Date.now(), times: before.times + 1 }));
    throw new Stop(6, `blocked ${Math.ceil(blocked().left / 60000)}`);
  }
  if (!reply.ok) throw new Stop(3, `HTTP ${reply.status}`);
  const text = await reply.text();
  if (!text.startsWith("{")) throw new Stop(3, "empty answer");
  const data = JSON.parse(text);
  if (!to) {
    fs.rmSync(BLOCKED, { force: true });
    if (job.raw) keep(job.raw, text);
  }
  return data;
}

// The lines: {start, stop, text, words: [{at, text}]}, in ms.
function linesOf(data) {
  const lines = [];
  for (const e of data.events || []) {
    if (!e.segs || e.aAppend) continue;
    const words = e.segs.filter(s => s.utf8).map(s => ({ at: e.tStartMs + (s.tOffsetMs || 0), text: s.utf8 }));
    const text = words.map(w => w.text).join("").replace(/\u200b/g, "").trim();
    if (text) lines.push({ start: e.tStartMs, stop: e.tStartMs + (e.dDurationMs || 2000), text, words });
  }
  return lines.sort((a, b) => a.start - b.start);
}

const spokenOnly = address => /[?&]kind=asr/.test(address);

// Two lines, the one before over the newest, each time the same place.
function rolling(lines) {
  return lines.map((line, i) => {
    const before = lines[i - 1], next = lines[i + 1];
    return {
      start: line.start,
      stop: next ? Math.min(line.stop, next.start) : line.stop,
      text: before && before.stop > line.start ? before.text + "\n" + line.text : line.text,
    };
  });
}

// Captions written by a person: as they are, those on together as one.
function together(lines) {
  const edges = [...new Set(lines.flatMap(l => [l.start, l.stop]))].sort((a, b) => a - b);
  const cues = [];
  let first = 0;
  for (let i = 0; i + 1 < edges.length; ++i) {
    while (first < lines.length && lines[first].stop <= edges[i] && lines[first].start < edges[i]) ++first;
    const on = [];
    for (let k = first; k < lines.length && lines[k].start <= edges[i]; ++k)
      if (lines[k].stop > edges[i]) on.push(lines[k].text);
    if (!on.length) continue;
    const text = on.join("\n"), last = cues[cues.length - 1];
    if (last && last.stop === edges[i] && last.text === text) last.stop = edges[i + 1];
    else cues.push({ start: edges[i], stop: edges[i + 1], text });
  }
  return cues;
}

// -- sentences -----------------------------------------------------------------

// Whole sentences translate far better than the pieces a caption line holds.
function sentences(lines) {
  const words = [];
  lines.forEach((line, i) => {
    const stop = Math.min(line.stop, lines[i + 1] ? lines[i + 1].start : line.stop);
    let parts = line.words;
    if (parts.length < 2) {   // no time for each word: shared out by length
      const all = line.text.replace(/\s+/g, " ").match(/\S+\s*/g) || [];
      const chars = line.text.length || 1;
      let done = 0;
      parts = all.map(text => {
        const at = line.start + (stop - line.start) * done / chars;
        done += text.length;
        return { at, text };
      });
    }
    parts.forEach((w, k) => {
      const text = w.text.replace(/\s+/g, " ");
      if (text.trim()) words.push({ at: w.at, stop: parts[k + 1] ? parts[k + 1].at : stop, text: k ? text : " " + text.trimStart() });
    });
  });
  const out = [];
  let now = null;
  words.forEach((w, i) => {
    if (!now) now = { start: w.at, stop: w.stop, text: "", count: 0 };
    now.text += w.text;
    now.stop = w.stop;
    ++now.count;
    const next = words[i + 1];
    const pause = next ? next.at - w.at : Infinity;
    const plain = now.text.trim();
    if (/[.?!…。？！]["'”’)\]]*$/.test(plain) || pause > 2500 || now.count >= 40 ||
        (now.count >= 24 && (/[,;:，、]$/.test(plain) || pause > 700))) {
      out.push({ start: now.start, stop: now.stop, text: plain.replace(/^(?:>>|-|\s)+/, "") });
      now = null;
    }
  });
  if (now) out.push({ start: now.start, stop: now.stop, text: now.text.trim().replace(/^(?:>>|-|\s)+/, "") });
  return out.filter(s => s.text);
}

const unspaced = text => !/\s/.test(text) && text.length > 12 && /[\u3040-\u30ff\u3400-\u9fff\u0e00-\u0e7f]/.test(text);

// Two lines of about the same length.
function balanced(text) {
  const wide = unspaced(text) ? 20 : LINE;
  if (text.length <= wide) return text;
  const middle = text.length / 2;
  if (unspaced(text)) return text.slice(0, Math.ceil(middle)) + "\n" + text.slice(Math.ceil(middle));
  let best = -1;
  for (let i = text.indexOf(" "); i >= 0; i = text.indexOf(" ", i + 1))
    if (best < 0 || Math.abs(i - middle) < Math.abs(best - middle)) best = i;
  return best < 0 ? text : text.slice(0, best) + "\n" + text.slice(best + 1);
}

// A translated sentence as captions of two lines, its time shared by length.
function shown(list) {
  const pieces = [];
  for (const s of list) {
    if (!s.said) continue;
    const loose = unspaced(s.said);
    const most = (loose ? 20 : LINE) * 2 - 4;
    const tokens = loose ? [...s.said] : s.said.split(/\s+/);
    const glue = loose ? "" : " ";
    const share = Math.ceil(s.said.length / most);
    const size = s.said.length / share;
    const parts = [];
    let part = "";
    for (const t of tokens) {
      const longer = part ? part + glue + t : t;
      if (part && (longer.length > most || (part.length >= size * 0.75 && /[,;:.?!]$/.test(part) && parts.length < share - 1) ||
                   (part.length >= size && parts.length < share - 1))) {
        parts.push(part);
        part = t;
      } else part = longer;
    }
    if (part) parts.push(part);
    const chars = parts.reduce((n, p) => n + p.length, 0);
    let done = 0;
    for (const p of parts) {
      const start = s.start + (s.stop - s.start) * done / chars;
      done += p.length;
      pieces.push({ start, stop: s.start + (s.stop - s.start) * done / chars, text: p, glue });
    }
  }
  // "No. What?" one after the other is gone before it is read.
  const cues = [];
  for (const p of pieces) {
    const last = cues[cues.length - 1];
    if (last && last.stop - last.start < 1300 && p.start - last.stop < 300 && (last.text + p.glue + p.text).length <= LINE * 2 - 4) {
      last.text += p.glue + p.text;
      last.stop = p.stop;
    } else cues.push({ ...p });
  }
  // Up a little longer where nothing follows.
  cues.forEach((c, i) => {
    const wanted = Math.max(c.stop + 400, c.start + Math.min(6000, 700 + c.text.length * 55));
    c.stop = Math.min(wanted, cues[i + 1] ? cues[i + 1].start : wanted);
    c.text = balanced(c.text);
  });
  return cues;
}

// -- the file ------------------------------------------------------------------

function clock(ms) {
  ms = Math.max(0, Math.round(ms));
  const two = n => String(n).padStart(2, "0");
  return `${two(Math.floor(ms / 3600000))}:${two(Math.floor(ms / 60000) % 60)}:${two(Math.floor(ms / 1000) % 60)}.${String(ms % 1000).padStart(3, "0")}`;
}

function write(cues, whole) {
  const safe = t => t.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/\n\s*\n/g, "\n");
  const text = "WEBVTT\n\n" + (whole ? "" : "NOTE ghost part\n\n") +
    cues.filter(c => c.stop - c.start >= 10).map(c => `${clock(c.start)} --> ${clock(c.stop)}\n${safe(c.text)}\n`).join("\n") +
    (cues.length ? "" : "99:00:00.000 --> 99:00:01.000\n \n");
  fs.writeFileSync(job.out + ".new", text);
  fs.renameSync(job.out + ".new", job.out);
}

// -- translating here ----------------------------------------------------------

const sha = data => crypto.createHash("sha256").update(data).digest("hex");
// YouTube's names of some languages, and the models' of the same.
const model = lang => ({ iw: "he", no: "nb", fil: "tl", in: "id", "zh-CN": "zh-Hans", "zh-TW": "zh-Hant", zh: "zh-Hans" }[lang] ||
                       (/^zh-/.test(lang) ? lang : lang.split("-")[0]));

async function download(at, hash) {
  const reply = await fetch(FILES + at, { signal: AbortSignal.timeout(180000) });
  if (!reply.ok) throw new Stop(4, `HTTP ${reply.status} for ${at}`);
  const data = Buffer.from(await reply.arrayBuffer());
  if (sha(data) !== hash) throw new Stop(4, `${at} is not what Mozilla published`);
  return data;
}

// Whole or not at all: written beside and renamed.
function keep(file, data) {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file + "." + process.pid, data);
  fs.renameSync(file + "." + process.pid, file);
}

async function records() {
  // Packed smaller, and newer, where this node can open them (22.15).
  const packed = typeof zlib.zstdDecompressSync === "function";
  const reply = await fetch(SETTINGS + (packed ? "translations-models-v2" : "translations-models") + "/records",
                            { signal: AbortSignal.timeout(20000) });
  if (!reply.ok) throw new Stop(4, `Mozilla's list: HTTP ${reply.status}`);
  return (await reply.json()).data.filter(r => !r.filter_expression)
    .map(r => ({ ...r, from: r.sourceLanguage || r.fromLang, to: r.targetLanguage || r.toLang }));
}

const folder = (from, to) => path.join(BASE, `${from}-${to}`);
const installed = (from, to) => fs.existsSync(path.join(folder(from, to), "whole"));

async function install(pairs) {
  const wasm = path.join(BASE, "engine.wasm");
  const missing = pairs.filter(p => !installed(...p));
  const needsEngine = !fs.existsSync(wasm);
  if (!missing.length && !needsEngine) return wasm;
  if (!job.fetch) throw new Stop(5, "not downloaded");
  const all = missing.length ? await records() : [];
  const wanted = missing.map(([from, to]) => {
    const own = all.filter(r => r.from === from && r.to === to);
    if (!own.length) throw new Stop(4, `no model ${from}-${to}`);
    const kinds = [...new Set(own.map(r => r.architecture || ""))];
    const kind = kinds.includes("base-memory") ? "base-memory" : kinds[0];
    const newest = {};
    for (const r of own.filter(r => (r.architecture || "") === kind))
      if (!newest[r.fileType] || parseFloat(r.version) > parseFloat(newest[r.fileType].version)) newest[r.fileType] = r;
    return { from, to, files: Object.values(newest) };
  });
  const bytes = wanted.flatMap(w => w.files).reduce((n, f) => n + f.attachment.size, needsEngine ? 4960506 : 0);
  say("download " + Math.max(1, Math.round(bytes / 1e6)));
  await Promise.all([
    needsEngine ? download(WASM_AT, WASM).then(data => keep(wasm, data)) : null,
    ...wanted.flatMap(w => w.files.map(async f => {
      let data = await download(f.attachment.location, f.attachment.hash);
      if (/\.zst$/.test(f.attachment.filename)) data = zlib.zstdDecompressSync(data);
      if (f.decompressedHash && sha(data) !== f.decompressedHash) throw new Stop(4, `${f.name} did not unpack`);
      keep(path.join(folder(w.from, w.to), f.fileType), data);
    })),
  ]);
  for (const w of wanted) keep(path.join(folder(w.from, w.to), "whole"), w.files.map(f => f.name).join("\n"));
  return wasm;
}

async function engine(from, to) {
  // Every language goes to and from English; two others through it.
  const pairs = from === "en" || to === "en" ? [[from, to]] : [[from, "en"], ["en", to]];
  const wasm = await install(pairs);
  say("translate");
  const load = new Function("self", "location", fs.readFileSync(path.join(__dirname, "bergamot-translator.js"), "utf8") + "\nreturn loadBergamot;")(
    globalThis, { href: "" });
  const bergamot = await new Promise((resolve, reject) => {
    const made = load({
      INITIAL_MEMORY: 41943040, print() { }, printErr() { }, onAbort: () => reject(new Stop(4, "the engine did not start")),
      onRuntimeInitialized: () => Promise.resolve().then(() => resolve(made)), wasmBinary: fs.readFileSync(wasm),
    });
  });
  const models = pairs.map(([a, b]) => {
    const memory = (type, alignment) => {
      const file = path.join(folder(a, b), type);
      if (!fs.existsSync(file)) return null;
      const data = fs.readFileSync(file);
      const held = new bergamot.AlignedMemory(data.length, alignment);
      held.getByteArrayView().set(data);
      return held;
    };
    const vocabs = new bergamot.AlignedMemoryList();
    for (const type of ["vocab", "srcvocab", "trgvocab"]) {
      const held = memory(type, 64);
      if (held) vocabs.push_back(held);
    }
    const whole = fs.readFileSync(path.join(folder(a, b), "whole"), "utf8");
    // The settings Firefox gives it (translations-engine.worker.js).
    const config = Object.entries({
      "beam-size": "1", normalize: "1.0", "word-penalty": "0", "max-length-break": "128", "mini-batch-words": "1024",
      workspace: "128", "max-length-factor": "2.0", "skip-cost": "true", "cpu-threads": "0", quiet: "true", "quiet-translation": "true",
      "gemm-precision": /intgemm8\.bin/.test(whole) ? "int8shiftAll" : "int8shiftAlphaAll", alignment: "soft",
    }).map(([k, v]) => `${k}: ${v}`).join("\n") + "\n";
    return new bergamot.TranslationModel(a, b, config, memory("model", 256), memory("lex", 64), vocabs, null);
  });
  const service = new bergamot.BlockingService({ cacheSize: 0 });
  return texts => {
    const messages = new bergamot.VectorString(), options = new bergamot.VectorResponseOptions();
    for (const t of texts) {
      messages.push_back(t);
      options.push_back({ qualityScores: false, alignment: false, html: false });
    }
    const replies = models.length === 1 ? service.translate(models[0], messages, options)
                                        : service.translateViaPivoting(models[0], models[1], messages, options);
    const out = texts.map((_, i) => replies.get(i).getTranslatedText().trim());
    messages.delete();
    options.delete();
    replies.delete();
    return out;
  };
}

// -- the job -------------------------------------------------------------------

async function run() {
  const kept = job.out + ".json";   // what is translated so far, by sentence
  if (!job.to) {
    const lines = linesOf(await captions(job.source));
    write(spokenOnly(job.source) ? rolling(lines) : together(lines), true);
    return "own";
  }
  const youTubes = async () => {
    write(together(linesOf(await captions(job.source, job.to))), true);
    return "YouTube's";
  };
  if (!job.local) return youTubes();
  const from = model(job.from), to = model(job.to);
  let have = null;
  try { have = JSON.parse(fs.readFileSync(kept, "utf8")); } catch { }
  const list = have || sentences(linesOf(await captions(job.source)));
  if (from === to) throw new Stop(4, "the same language");
  // From where the video is to its end, then what came before.
  const at = (job.at || 0) * 1000 - 5000;
  const end = job.until ? at + 5000 + job.until * 1000 : Infinity;
  const order = [...list.filter(s => s.stop >= at && s.start < end), ...(job.until ? [] : list.filter(s => s.stop < at))].filter(s => s.said === undefined);
  if (order.length) {
    let translate;
    try { translate = await engine(from, to); }
    catch (e) {
      // No such language here: YouTube's, for one somebody asked for.
      if (e instanceof Stop && e.code === 4 && job.asked) return youTubes();
      throw e;
    }
    if (from === "en") {
      const texts = list.map(s => s.text), kept = names.find(texts);
      translate = spoken.said(names.keeping(translate, kept, to), texts, kept, to);
    }
    let wrote = Date.now();
    for (let i = 0; i < order.length;) {
      const some = order.slice(i, i + (i ? 32 : 12));
      translate(some.map(s => s.text)).forEach((t, k) => { some[k].said = t; });
      i += some.length;
      // The first few at once, so the words are there in a moment.
      if (i < order.length && (i === some.length || Date.now() - wrote > 15000)) {
        write(shown(list), false);
        wrote = Date.now();
      }
    }
  }
  const whole = list.every(s => s.said !== undefined);
  if (whole) fs.rmSync(kept, { force: true });
  else fs.writeFileSync(kept, JSON.stringify(list));
  write(shown(list), whole);
  return `here, ${order.length} sentences`;
}

try { os.setPriority(os.constants.priority.PRIORITY_BELOW_NORMAL); } catch { }
const began = Date.now();
run().then(how => {
  console.log(`${how} (${((Date.now() - began) / 1000).toFixed(1)} s)`);
  process.exitCode = 0;
}, e => {
  console.log(e.message);
  process.exitCode = e instanceof Stop ? e.code : 1;
}).finally(() => {
  fs.rmSync(job.out + ".state", { force: true });
  process.exit();
});
