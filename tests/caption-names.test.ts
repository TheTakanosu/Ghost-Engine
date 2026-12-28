import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { test } from "node:test";

const { find, keeping, ending } = createRequire(import.meta.url)("../mpv/captions/names.cjs");

const talk = [
    "We met Shadow and Falcon in Turkey on Monday.", "I saw Shadow with Falcon in Turkey on Monday.",
    "We watched the Game Awards.", "They won at the Game Awards.", "LET'S GO DUDE", "A bird sat there.",
];

test("a name is what has its capital inside sentences too", () => {
    const names = find(talk);
    for (const n of ["Shadow", "Falcon", "Awards"]) assert.ok(names.has(n), n);
    for (const n of ["Turkey", "Monday", "Dude", "Bird", "They"]) assert.ok(!names.has(n), n);
});

test("a word mostly written small is a word", () => {
    assert.ok(!find(["The Fox ran.", "See the Fox run.", "a fox and a fox", "one fox"]).has("Fox"));
});

// A translator that knows two words, and what it was given.
const fake = (asked: string[]) => (texts: string[]) => texts.map(t => {
    asked.push(t);
    return t.replace(/shadow/gi, "Gölge").replace(/Game Awards/g, "Oyun Ödülleri");
});

test("a changed name is put back, whole; the word is left alone", () => {
    const say = keeping(fake([]), find(talk), "tr");
    assert.deepEqual(say(["Shadow won the Game Awards.", "Hello Shadow.", "A shadow fell.", "SHADOW!"]),
        ["Shadow won the Game Awards.", "Hello Shadow.", "A Gölge fell.", "Shadow!"]);
});

test("only the sentences that lost a name are asked for again", () => {
    const asked: string[] = [];
    keeping(fake(asked), find(talk), "tr")(["Falcon is here.", "Shadow is here."]);
    assert.equal(asked.length, 3);
});

test("a code the translator lost leaves the sentence as it was", () => {
    const say = keeping((texts: string[]) => texts.map(t => t.replace(/Shadow/g, "Gölge").replace(/XQ7/g, "")), find(talk), "tr");
    assert.deepEqual(say(["Shadow is here."]), ["Gölge is here."]);
});

test("Turkish endings follow the name", () => {
    const cases = [["Shadow", "ye", "a"], ["Shadow", "nin", "un"], ["Shadow", "den", "dan"], ["Falcon", "yle", "la"], ["Danidev", "tir", "dir"],
        ["Steam", "de", "da"], ["Blender", "ye", "e"], ["Dani", "ye", "ye"], ["Dani", "nin", "nin"], ["Slayer", "xyz", "xyz"]];
    for (const [name, had, want] of cases) assert.equal(ending(name, had), want, `${name}'${had}`);
});
