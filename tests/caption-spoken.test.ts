import assert from "node:assert/strict";
import { createRequire } from "node:module";
import { test } from "node:test";

const { plain, said } = createRequire(import.meta.url)("../mpv/captions/spoken.cjs");
const game = ["we play minecraft on a server", "look at the loot", "we are going, guys, what are you doing", "He has TNT."];
const none = new Set<string>();

test("shouting is said quietly; names and TNT keep their capitals", () => {
    const say = plain([...game, "I saw Shadow."], new Set(["Shadow"]));
    assert.equal(say("WHAT ARE YOU DOING?"), "What are you doing?");
    assert.equal(say("SHADOW HAS TNT, I'M DEAD!"), "Shadow has TNT, I'm dead!");
    assert.equal(say("He has TNT."), "He has TNT.");
});

test("said twice while thinking is said once, but no, no stays", () => {
    const say = plain(game, none);
    assert.equal(say("I'm I'm jumping."), "I'm jumping.");
    assert.equal(say("I don't I don't know where he is."), "I don't know where he is.");
    assert.equal(say("No no no, that that is very very good."), "No no no, that that is very very good.");
});

test("the slang of games only where a game is played", () => {
    assert.equal(plain(game, none)("Loot the chest, that was clutch."), "Loot the wooden box, that was a great save.");
    const car = ["Press the clutch.", "my chest hurts"];
    assert.equal(plain(car, none)("My chest hurts, that was clutch."), "My chest hurts, that was clutch.");
});

test("bleeps", () => {
    const say = plain(game, none);
    assert.equal(say("What the [ __ ] No way."), "What? I can't believe it!");
    assert.equal(say("This piece of [ __ ] Huh?"), "This piece of thing Huh?");
    assert.equal(say("Holy [ __ ] What is this?"), "Wow! What is this?");
    assert.equal(say("[ __ ] Nope."), "Nope.");
});

test("sounds from the list, two people apart, one word from the list", () => {
    const asked: string[] = [];
    const say = said((texts: string[]) => texts.map(t => { asked.push(t); return "- <" + t + ">"; }), game, none, "tr");
    assert.deepEqual(say(["[laughter] >> Come here, now.", "Run away, >> bro.", "WAIT!", "[music]", "[strange noise] Stay here."]),
        ["[gülüşmeler] <Come here, now.>", "<Run away> - Kardeşim.".replace("away>", "away,>"), "Bekle!", "[müzik]", "<[strange noise] Stay here.>"]);
    assert.ok(!asked.includes("Wait!"));
});

test("another language is not given Turkish", () => {
    const say = said((texts: string[]) => texts, game, none, "de");
    assert.deepEqual(say(["[laughter] WAIT!"]), ["[laughter] Wait!"]);
});
