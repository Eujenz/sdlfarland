"""V18 scenario builder: FS1 equipment used as a battle item (the FS1 item list has no ITEM+0x30 filter, so swords / armour in the pack are listed).

  python v18equip.py <FS1 battle save SAVE30.DAT of a port run (FARLAND_STOP_AT_BATTLE=1, event 15)> <out prefix>
      -> <prefix>_SAVE30.DAT, <prefix>_steps.json   (same formats as v15scen.py; run with v15drive.py / v13port.py --game 1 / v15cmp.py)

One step per distinct effect type: weapon with no status (code 0) for each use animation 0..5, armour categories 1 / 2, the status weapons
(+0x34 = 2 poison, 3 sleep, 6 silence, 7 charm, 8 paralysis) on a target in that state / in another / dead, ranges 1..1, 1..2, 1..3, 1..5, 1..7 and
2..2 (a target at distance 1 is refused), an enemy next to the user (refused)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v15scen  # noqa: E402

# (item id, suffix, target kind, sets, target distance)
SPEC = [
    (10, 'party', 'party', [], 1), (10, 'hurt', 'party', ['T:hp=10', 'T:mp=10'], 1), (10, 'self', 'self', ['T:hp=10'], 1),
    (12, 'party', 'party', [], 1), (14, 'party', 'party', [], 1), (16, 'party', 'party', [], 1), (18, 'party', 'party', [], 1),
    (30, 'party', 'party', [], 1), (100, 'party', 'party', [], 1), (138, 'party', 'party', [], 1),
    (40, 'd2', 'party', [], 2), (41, 'd2', 'party', [], 2), (62, 'd3', 'party', [], 3), (81, 'd5', 'party', [], 5),
    (83, 'd7', 'party', [], 7), (190, 'd6', 'party', [], 6), (195, 'd1', 'party', [], 1), (195, 'd2', 'party', [], 2),
    (28, 'st3', 'party', ['T:hp=10', 'T:st=3'], 1), (28, 'st2', 'party', ['T:hp=10', 'T:st=2'], 1), (28, 'full', 'party', [], 1),
    (76, 'st2', 'party', ['T:hp=10', 'T:st=2'], 1), (76, 'dead', 'party', ['T:hp=0', 'T:st=1'], 1), (197, 'st2', 'party', ['T:hp=10', 'T:st=2'], 1),
    (87, 'st2', 'party', ['T:hp=10', 'T:st=2'], 3), (77, 'st3', 'party', ['T:hp=10', 'T:st=3'], 1), (77, 'st5', 'party', ['T:st=5'], 1),
    (94, 'st6', 'party', ['T:hp=10', 'T:st=6'], 1), (29, 'st6', 'party', ['T:hp=10', 'T:st=6'], 1), (68, 'st6', 'party', ['T:hp=10', 'T:st=6'], 2),
    (166, 'st7', 'party', ['T:hp=10', 'T:st=7'], 4), (199, 'st8', 'party', ['T:hp=10', 'T:st=8'], 1), (199, 'st3', 'party', ['T:hp=10', 'T:st=3'], 1),
    (76, 'dummy', 'dummy', ['T:hp=10'], 1),
]


def item_steps(game):
    out = []
    for it, suf, tk, sets, td in SPEC:
        out.append(dict(kind='i', id=1000 + it, item=it, name='e%d-%s' % (it, suf), tkind=tk, sets=sets, tdist=td))
    return out


if __name__ == '__main__':
    v15scen.ITEMS[1] = [1] + sorted({s[0] for s in SPEC})
    v15scen.item_steps = item_steps
    sys.argv = [sys.argv[0], '1', sys.argv[1], sys.argv[2], 'items']
    v15scen.main()
