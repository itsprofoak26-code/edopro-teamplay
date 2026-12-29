"""Writes the official cards with scripts from the card databases to a text file for teamplay_fuzz.cpp.
Usage: python export_cards.py <babelcdb folder> <cardscripts folder> <out.txt>"""
import glob, os, sqlite3, sys
cdb, scripts, out = sys.argv[1:4]
have = {int(os.path.basename(f)[1:-4]) for f in glob.glob(os.path.join(scripts, 'official', 'c*.lua')) if os.path.basename(f)[1:-4].isdigit()}
words = ('draw', 'discard', 'opponent', 'damage', 'destroy', 'special summon')
rows = {}
for f in sorted(glob.glob(os.path.join(cdb, 'cards*.cdb')) + glob.glob(os.path.join(cdb, 'release-*.cdb'))):
    con = sqlite3.connect('file:%s?mode=ro' % f.replace('\\', '/'), uri=True)
    try:
        for r in con.execute('select d.id,d.ot,d.alias,d.setcode,d.type,d.atk,d.def,d.level,d.race,d.attribute,t.desc from datas d join texts t on d.id=t.id'):
            rows[r[0]] = r
    except sqlite3.DatabaseError:
        pass
n = 0
with open(out, 'w') as o:
    for code, ot, alias, setcode, typ, atk, dfn, level, race, attr, desc in rows.values():
        link = dfn if typ & 0x4000000 else 0
        sets = [(setcode >> (16 * i)) & 0xffff for i in range(4)]
        extra = typ & (0x40 | 0x2000 | 0x800000 | 0x4000000)
        pool = 'T'
        if code in have and not alias and not typ & 0x4000 and ot & 3:
            pool = 'E' if extra else 'M'
            if pool == 'M' and typ & 6 and sum(w in (desc or '').lower() for w in words) >= 3:
                pool = 'S'
        n += pool != 'T'
        lv = level & 0xffffffff
        print(pool, code, alias, typ, lv & 0xff, attr, race & 0xffffffffffffffff, atk, 0 if link else dfn, lv >> 24 & 0xff, lv >> 16 & 0xff, link, *[s for s in sets if s], file=o)
print(n, 'usable cards of', len(rows))
