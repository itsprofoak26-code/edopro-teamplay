"""Writes tests/bin/cards_returns.txt: cards.txt with only the cards that return cards to a hand, Deck or
Extra Deck, or that let the opponent choose, in the Decks. For teamplay_fuzz.exe with FUZZ_ASKED set.
Run from the workspace root after tests/export_cards.py.

With "each" as argument: tests/bin/cards_each.txt, with only the cards whose script is changed so that
every opposing team takes part or counts (tests/check_scripts.lua lists them in tests/bin/each.txt)."""
import os
import re
import sys

SCRIPTS = "run/repositories/cardscripts/"
MOVES = re.compile(r"SendtoHand\(|SendtoDeck\(|SendtoExtra|SortDeck|Select\w*\(1-tp|MoveToDeck")
# Both players, written as 0 and 1
BOTH = re.compile(r"Count\(id,1,|(FlagEffect|Damage|IsPlayerAffectedByEffect|DiscardDeck)\(1,|GetBattleMonster\(0\)")
SHARED = re.compile(r"LOCATION_(GRAVE|REMOVED|ONFIELD|MZONE|SZONE)")

each = None
if sys.argv[1:] == ["each"]:
    with open("tests/bin/each.txt", encoding="utf-8") as names:
        each = set(names.read().split())
    with open("ocgcore/teams_script.inc", encoding="utf-8") as source:
        each |= set(re.findall(r'\["c(\d+)\.lua"\]', source.read()))

lines, kept = [], 0
with open("tests/bin/cards.txt", encoding="utf-8") as cards:
    for line in cards:
        card = line.split()
        if card[0] not in "TE":
            text = ""
            for folder in ("official/", "pre-release/"):
                path = f"{SCRIPTS}{folder}c{card[1]}.lua"
                if os.path.exists(path):
                    with open(path, encoding="utf-8", errors="ignore") as script:
                        text = script.read()
                    break
            if (card[1] in each or BOTH.search(text) if each else MOVES.search(text) and SHARED.search(text)):
                kept += 1
            else:
                card[0] = "T"  # known, but in no Deck
        lines.append(" ".join(card))
with open(f"tests/bin/cards_{'each' if each else 'returns'}.txt", "w", encoding="utf-8") as out:
    out.write("\n".join(lines) + "\n")
print(kept, "cards for the Main Decks")
