"""Writes tests/bin/cards_returns.txt: cards.txt with only the cards that return cards to a hand, Deck or
Extra Deck, or that let the opponent choose, in the Decks. For teamplay_fuzz.exe with FUZZ_ASKED set.
Run from the workspace root after tests/export_cards.py."""
import os
import re

SCRIPTS = "run/repositories/cardscripts/"
MOVES = re.compile(r"SendtoHand\(|SendtoDeck\(|SendtoExtra|SortDeck|Select\w*\(1-tp|MoveToDeck")
SHARED = re.compile(r"LOCATION_(GRAVE|REMOVED|ONFIELD|MZONE|SZONE)")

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
            if MOVES.search(text) and SHARED.search(text):
                kept += 1
            else:
                card[0] = "T"  # known, but in no Deck
        lines.append(" ".join(card))
with open("tests/bin/cards_returns.txt", "w", encoding="utf-8") as out:
    out.write("\n".join(lines) + "\n")
print(kept, "cards for the Main Decks")
