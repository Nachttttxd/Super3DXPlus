// Card names: as text (the game's characters), and whether one is to be looked at by a moderator.
import { NAMEDB } from "./namedb.js";

// "a,b,c,d,e" (or the numbers) as text, the blanks after it left off
export function nameText(name) {
  const n = typeof name === "string" ? name.split(",").map(Number) : name;
  let s = "";
  for (const v of n) if (v >= 0 && v < NAMEDB.length) s += NAMEDB[v];
  return s.replace(/[　 ]+$/, "");
}

// what is looked for, in a name folded to plain small letters (full-width letters and look-alike digits too). Five characters at most, so short
// words; mild swearing ("shit", "crap", "damn", "hell", "ass") is left alone on purpose.
const WORDS = ["fuck", "fuk", "fck", "cunt", "nigg", "nigr", "niga", "fag", "rape", "nazi", "hitlr", "hitle", "kike", "spic", "chink", "whore", "slut", "cock",
  "dick", "penis", "pussy", "porn", "retar", "tits", "anal", "cum", "jizz", "kkk", "1488", "sieg", "heil"];
const LOOK = { 0: "o", 1: "i", 3: "e", 4: "a", 5: "s", 7: "t", 8: "b", "@": "a", "$": "s", "!": "i" };

export function fold(text) {
  let s = "";
  for (const ch of text.normalize("NFKC").toLowerCase()) {
    if (/[a-z]/.test(ch)) s += ch;
    else if (ch in LOOK) s += LOOK[ch];
    else if (/[0-9]/.test(ch)) s += ch;
  }
  return s;
}

export function rude(text) {
  const f = fold(text),
    raw = text.normalize("NFKC").toLowerCase().replace(/[^a-z0-9]/g, "");
  return WORDS.some((w) => f.includes(w) || raw.includes(w));
}
