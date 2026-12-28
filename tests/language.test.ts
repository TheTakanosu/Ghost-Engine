/*
 * The Turkish words fit the English ones they stand for: the same %1 and
 * links, the same spaces at the ends, and every one still in the code.
 *
 *   node --test tests/
 */
import { strict as assert } from "node:assert";
import { readFileSync, readdirSync } from "node:fs";
import { test } from "node:test";

const words: Record<string, string> = JSON.parse(readFileSync(new URL("../app/lang/tr.json", import.meta.url), "utf8"));
const marks = (text: string) => [...new Set(text.match(/%[1-9](?!\d)/g) ?? [])].sort().join();
const links = (text: string) => (text.match(/href=/g) ?? []).length;

test("placeholders and links are kept", () => {
    for (const [en, tr] of Object.entries(words)) {
        assert.equal(marks(tr), marks(en), en);
        assert.equal(links(tr), links(en), en);
    }
});

test("spaces at the ends are kept", () => {
    for (const [en, tr] of Object.entries(words)) {
        if (!tr || tr.startsWith(",")) continue;
        assert.equal(tr.startsWith(" "), en.startsWith(" "), en);
        assert.equal(tr.endsWith(" "), en.endsWith(" "), en);
    }
});

test("what is written with T() has its Turkish", () => {
    const dir = new URL("../app/src/", import.meta.url);
    const missing: string[] = [];
    for (const file of readdirSync(dir).filter(name => name.endsWith(".cpp"))) {
        const source = readFileSync(new URL(file, dir), "utf8");
        for (const [, first] of source.matchAll(/\bT\(\s*"((?:[^"\\\n]|\\.)*)"\s*\)/g)) {
            const text = first.replace(/\\u([0-9A-Fa-f]{4})/g, (_, hex) => String.fromCharCode(parseInt(hex, 16)))
                .replace(/\\(.)/g, (_, c) => (c === "n" ? "\n" : c === "t" ? "\t" : c));
            if (!(text in words)) missing.push(`${file}: ${text}`);
        }
    }
    assert.deepEqual(missing, []);
});
