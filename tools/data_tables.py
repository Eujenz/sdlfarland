"""Reference tables for Farland Saga 1 and 2, as Markdown (docs/engine/data-tables.md). Read-only.

Prints every record of the data tables with the fields the engine reads (docs/formats/tables.md, docs/engine/battle.md):
character ids (the exe's name table), unit states, MAGIC.DAT (skills), ITEM.DAT (items and equipment) and
RACE.DAT (classes, monsters and NPC races).

Usage: python tools/data_tables.py [OUT.md]      (default: print to stdout)
Needs <base>/gamedata/FS and FS2 (DATA/*.DAT and FS.EXE); see tools/fsroot.py. Run with `python` (needs pefile).
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dump_tables import decode_str  # noqa: E402  (Big5 first, Shift-JIS pairs marked with «»)
import fsroot  # noqa: E402

DIR = {1: 'FS', 2: 'FS2'}
MAGIC_REC = {1: 54, 2: 64}
ITEM_REC = 56
RACE_REC = 86
NAME_TABLE = {1: 0x44e65c, 2: 0x45fb0c}  # face id -> name tables (src/exe.c exe_speaker_name, src/fs2.c fs2_speaker_name)
SIDE = {0: '敵', 1: '我', 2: '敵我'}
SHAPE = {0: '單體', 1: '範圍（隨等級）', 2: '前方直線', 3: '自身周圍', 4: '全地圖', 5: '自身所在行列'}
ELEM = [('火', '冰'), ('風雷', '地'), ('光', '闇')]
ITEM_CAT = {0: '武器', 1: '防具', 2: '飾品', 3: '消耗品'}
WEAPON_CLASS = {0: '單體', 1: '直線貫穿', 2: '前方三格', 3: '弓'}
# Party ids that the exe's name table leaves blank or as ？？？, identified from the Japanese fan guide らんの眼
# (https://rcktrncn.github.io/mysite/game/tgl/fs2/): id 9 learns ライトニング / バニッシュ and alone wears フェザーコート -> ソーン;
# id 8 alone wields 金槌 -> ジャン.
NAME_NOTE = {2: {8: '約翰（ジャン）', 9: '？？？（索恩，ソーン）'}}
# Japanese names of FS2 skills from the same guide (fs2-char1..3: party spells; fs2-crea*: abilities that enemies use),
# matched by MP cost and learn level.  The data's own leftover Japanese (in the name column) is not repeated here.
JP_MAGIC = {2: {1: 'フレイムバースト', 2: 'メルト', 3: 'ヒートブレード', 4: 'エクスプロージョン', 5: 'フラッシュ', 9: 'イフリート',
                10: 'ピュリファイ', 11: 'フリーズ', 12: '吹雪（敵）', 13: 'レストア', 14: 'マカブルダンス', 19: 'スノードラゴン',
                20: 'ライトニング', 21: 'ヘイスト', 22: 'エイド', 23: 'ミュート', 24: 'ララバイ', 25: 'チアリング', 26: 'サンダードラゴン',
                28: 'サイレンス', 29: 'バニッシュ', 30: 'ストーンエッジ', 31: 'オーダ', 32: 'アース', 33: 'プロテクション',
                34: 'ガスクラウド', 35: 'レビテート', 39: 'メテオ', 40: 'ヒーリング', 41: 'レザイクション', 44: 'マジックシールド',
                45: 'リカバリー', 50: 'ペトロクラウド', 51: 'ホールド', 52: 'パペット', 53: 'ダークフォース', 54: '滅神乱舞',
                55: 'ライフスティール', 63: 'デス・モーメント', 82: 'エンジェル召喚（敵）'}}
STATES = [(0, '正常'), (1, '絕息'), (2, '毒氣'), (3, '昏睡'), (4, '石化'), (5, '冷凍'), (6, '沉默'), (7, '出神'), (8, '痲痺'),
          (9, '（隱藏的預備單位，不顯示）'), (10, '（隱藏）'), (11, '浮空（只有 2 代，技能 35）')]


def s16(r, o):
    return struct.unpack_from('<h', r, o)[0]


def u16(r, o):
    return struct.unpack_from('<H', r, o)[0]


def cell(s):
    return str(s).replace('|', '/')


def name_of(r):
    return cell(decode_str(r[:0x14], 'cp950').strip())


def records(g, fname, size):
    data = open(os.path.join(ROOT, DIR[g], 'DATA', fname), 'rb').read()
    return [data[i * size:(i + 1) * size] for i in range(len(data) // size)]


def exe_names(g):
    """Names 1..29 from the exe's pointer table (same reader as exe_string_table in src/exe.c)."""
    import pefile
    pe = pefile.PE(os.path.join(ROOT, DIR[g], 'FS.EXE'), fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase

    def va(v, n):
        try:
            return pe.get_data(v - base, n)
        except Exception:
            return b''
    out = {}
    for i in range(1, 30):
        p = va(NAME_TABLE[g] + 4 * i, 4)
        s = struct.unpack('<I', p)[0] if len(p) == 4 else 0
        raw = va(s, 64) if s else b''
        if b'\0' in raw:
            t = raw.split(b'\0')[0].decode('cp950', 'replace').strip()
            if t:
                out[i] = cell(t)
    return out


def elem_list(r, off):
    out = []
    for k in range(3):
        v = s16(r, off + 2 * k)
        if v:
            out.append('%s%+d' % (ELEM[k][0] + '/' + ELEM[k][1], v))
    return ' '.join(out)


def power(r):
    for k in range(3):
        v = s16(r, 0x18 + 2 * k)
        if v:
            return '%d %s' % (abs(v), ELEM[k][0] if v > 0 else ELEM[k][1])
    return ''


def id_list(mask, names):
    return '、'.join(names.get(b + 1, '#%d' % (b + 1)) for b in range(16) if mask & (1 << b))


def table(head, rows):
    out = ['| ' + ' | '.join(head) + ' |', '|' + '---|' * len(head)]
    out += ['| ' + ' | '.join(str(c) for c in row) + ' |' for row in rows]
    return out


def sec_names():
    out = ['## 2. 角色編號（人名表）', '',
           '單位記錄的 `id`（存檔每個單位記錄的第一個字組）。編號 1-9 是我方隊伍，10 以上的單位用種族名稱或自己的名字。',
           '這張表是原版執行檔裡的人名表（劇情對話的說話者名字也用它），戰鬥中我方角色的名字也從這裡來。學習遮罩、裝備遮罩的「編號 k」就是這裡的 k。', '']
    n1, n2 = exe_names(1), exe_names(2)
    for g, n in ((1, n1), (2, n2)):
        n.update(NAME_NOTE.get(g, {}))
    rows = [(i, n1.get(i, ''), n2.get(i, '')) for i in range(1, 30) if i in n1 or i in n2]
    out += table(['編號', '1 代', '2 代'], rows)
    return out + [''], n1, n2


def sec_states():
    out = ['## 3. 異常狀態代碼', '', '單位記錄 `+0x10`（src/stage.h）。9、10 是引擎內部用的狀態，不會出現在狀態欄。', '']
    out += table(['代碼', '狀態'], STATES)
    return out + ['']


def sec_magic(g, names, no):
    rows = []
    mnames = {}
    for i, r in enumerate(records(g, 'MAGIC.DAT', MAGIC_REC[g])):
        cost = s16(r, 0x16)
        anim = r[0x22:0x2a].split(b'\0')[0].decode('ascii', 'replace')
        learn = s16(r, 0x14)
        mnames[i] = name_of(r)
        rows.append((i, '%02X' % i, mnames[i], learn if learn > 0 else '', '%d（技）' % -cost if cost < 0 else cost, power(r),
                     '%d-%d' % (s16(r, 0x1e), s16(r, 0x20)), SIDE.get(s16(r, 0x30), s16(r, 0x30)),
                     SHAPE.get(s16(r, 0x32), s16(r, 0x32)), id_list(u16(r, 0x34), names), '' if anim in ('', '0') else anim))
    head = ['編號', '十六進位', '名稱', '習得等級', 'MP', '威力 / 屬性', '距離', '對象', '範圍', '習得角色', '動畫']
    jp = JP_MAGIC.get(g)
    if jp:
        head.insert(3, '日文名（らんの眼）')
        rows = [r[:3] + (jp.get(r[0], ''),) + r[3:] for r in rows]
    out = ['### 4.%d %d 代（%d 筆）' % (g, g, len(rows)), '']
    out += table(head, rows)
    return out + [''], mnames


def sec_items(g, names):
    rows = []
    for i, r in enumerate(records(g, 'ITEM.DAT', ITEM_REC)):
        cat = u16(r, 0x2e)
        bon = []
        for off, lab in ((0x1a, '攻'), (0x1c, '防'), (0x1e, '智'), (0x20, '魔防'), (0x22, '敏')):
            v = s16(r, off)
            if v:
                bon.append('%s%+d' % (lab, v))
        heal = []
        if s16(r, 0x16):
            heal.append('HP %d' % s16(r, 0x16))
        if s16(r, 0x18):
            heal.append('MP %d' % s16(r, 0x18))
        st = u16(r, 0x34)
        stname = dict(STATES).get(st, str(st)) if st else ''
        if st and cat == 3:
            stname = '治' + stname if st != 1 else '復活'
        elif st and cat == 0:
            stname = '附加' + stname
        wc = WEAPON_CLASS.get(u16(r, 0x32), '') if cat == 0 else ''
        mask = u16(r, 0x36)
        rows.append((i, '%02X' % i, name_of(r), ITEM_CAT.get(cat, cat), s16(r, 0x14), ' '.join(heal), ' '.join(bon),
                     elem_list(r, 0x24), '%d-%d' % (s16(r, 0x2a), s16(r, 0x2c)), wc, stname,
                     (id_list(mask, names) if mask else '全員') if cat in (0, 1, 2) else ''))
    out = ['### 5.%d %d 代（%d 筆）' % (g, g, len(rows)), '']
    out += table(['編號', '十六進位', '名稱', '種類', '價格', '回復', '能力加成', '屬性', '距離', '武器攻擊', '狀態', '可裝備'], rows)
    return out + ['']


def sec_races(g, mnames):
    rows = []
    for i, r in enumerate(records(g, 'RACE.DAT', RACE_REC)):
        stats = []
        for k, lab in enumerate(('HP', 'MP', '力', '防', '智', '魔防', '敏')):
            stats.append('%d+%d' % (s16(r, 0x16 + 4 * k), s16(r, 0x18 + 4 * k)))
        sp = [s16(r, 0x4e + 2 * k) for k in range(4)]
        sp = '、'.join('%d %s' % (m, mnames.get(m, '')) for m in sp if m > 0)
        cl, dr = s16(r, 0x3a), s16(r, 0x3c)
        rows.append((i, '%02X' % i, name_of(r), s16(r, 0x14) or '', *stats, elem_list(r, 0x32),
                     '無限' if cl == 99 else cl, '無限' if dr == 99 else dr, sp))
    out = ['### 6.%d %d 代（%d 筆）' % (g, g, len(rows)), '']
    out += table(['編號', '十六進位', '名稱', 'EXP', 'HP', 'MP', '力', '防', '智', '魔防', '敏', '屬性', '可爬高', '可下降', '技能（敵方單位）'], rows)
    return out + ['']


HEADER = """# 資料對照表（1 代、2 代）

由 `python tools/data_tables.py docs/engine/data-tables.md` 從原版的 `DATA/*.DAT` 與 `FS.EXE` 產生，請勿手改；欄位解讀更新時改工具再重新產生。

## 1. 說明

- **編號 / 十六進位**：記錄編號，也就是存檔、劇情腳本裡存的值；改存檔時填十六進位這一欄。
- **名稱**：記錄開頭的 Big5 字串。後面接的日文位元組以 `«»` 標示；遊戲與重製版都照原樣畫出，可能出現亂碼字。`«欠»«番»`、`預備` 是空號。
- 欄位的出處與驗證程度：docs/formats/tables.md 第 3 節、docs/engine/battle.md 第 2 節；存檔格式：docs/formats/save.md。屬性：火 / 冰、風雷 / 地、光 / 闇三組，正值是前者，負值是後者（docs/engine/battle.md 7.5）。
- 「可裝備」（ITEM `0x36`）照重製版的解讀（我方角色編號的遮罩，0 = 全員），**尚未對原版確認**（docs/formats/tables.md 第 4 節第 1 項）。
- 未收：道具、技能、種族的說明文字（`*COM.DAT`），以及地形種類（`MAP\\LAY.LST` 的 9 個名稱與種族移動消耗的 8 種地形，對應關係未驗證）。

### 1.1 改存檔加技能要注意的原版行為

- 單位記錄 `+0x38` 是 10 格技能清單（docs/engine/battle.md 第 3 節）。**我方角色每次升級，清單會依技能表的「習得角色、習得等級」重建**（LevelUp 0x4376de，src/rules.c `unit_level_up`），改存檔加進去、本來學不到的技能會在下次升級時消失。
- 怪物技能給我方使用時效果與原版相同（docs/archive/verify/v13-fs2-targeted-spells.md、v15-self-spells-items.md 都是由我方角色施放比對）。
- 2 代 82（天使的召喚）在一般地圖上只扣 MP、顯示訊息；只有在藏有天使記錄的關卡才會召喚，召喚出來的是**敵方**單位（V15 F3、src/battle.c `summon_spell82`）。
- 對象為「敵我」的技能（例如 2 代 77 小雞）會打到自己人。
- 2 代的索恩（編號 9）在資料裡會照等級學會 12、29、78-83 等怪物技能（第 4.2 節「習得角色」欄）；未在遊戲中實測。

### 1.2 與外部資料的核對（2026-12-05）

來源：日文攻略站「らんの眼」2 代頁面（https://rcktrncn.github.io/mysite/game/tgl/fs2/ 的 fs2-char1..3、fs2-item1..3、fs2-crea1..5）。該站沒有內部編號，只能核對名稱與數值。

- 2 代角色編號 8、9 由該站資料認出（第 2 節）：9 號學ライトニング / バニッシュ、穿フェザーコート = 索恩；8 號用金槌 = 約翰。
- 技能：約 40 項的 MP 與習得等級大多一致。不一致：3 習得等級 5（站上 4）、10 等級 1（站上 11）、25 等級 20（站上 22）、51 MP 12（站上 11）；26、28、55 站上 MP 與等級寫反。本表照資料。
- 道具：價格、能力加成一致。「可裝備」欄與站上的限定說明相符（中國旗袍限莎蘿、愛麗絲；墮落天使的戒指限艾魯、索恩），支持第 1 節對 `0x36` 的解讀。
- 77-83 是敵方專用招式，站上只有 82 以「エンジェル召喚」出現（第 16、17 天的アルヴィース）；其餘的日文名只有資料殘留的部分（名稱欄 `«»` 內）。
- 未能讀取：日文作弊表 blog.goo.ne.jp「Dirty Cheater ! JPPM」（搜尋摘要顯示道具 00 無し、01 薬草、02 毒消し，與本表相同）、中文教學 blog.xuite.net。
"""


def main():
    global ROOT
    ROOT = fsroot.gamedata()
    out = [HEADER]
    names_sec, n1, n2 = sec_names()
    names = {1: n1, 2: n2}
    out += names_sec
    out += sec_states()
    out += ['## 4. 技能（MAGIC.DAT）', '',
            '習得等級：升到此等級時學會（空白 = 不會自然學會）。MP 標「技」的是物理技能（力量 / 防禦公式）。',
            '範圍（隨等級）的半徑依「目前等級 - 習得等級」決定。習得角色是學習遮罩 `0x34` 的角色編號（第 2 節）。', '']
    mn = {}
    for g in (1, 2):
        sec, mn[g] = sec_magic(g, names[g], 4)
        out += sec
    out += ['## 5. 道具與裝備（ITEM.DAT）', '',
            '能力加成：攻擊力只算武器與兩個飾品，防禦力只算防具與兩個飾品，其他三項四格都算（docs/formats/tables.md 3.1）。',
            '武器的「狀態」是攻擊時 20% 機率附加；消耗品的「狀態」是治療的狀態，「復活」= 可救絕息的角色。價格欄的解讀為 likely（商店程式未追）。', '']
    for g in (1, 2):
        out += sec_items(g, names[g])
    out += ['## 6. 種族、職業與怪物（RACE.DAT）', '',
            '能力欄是「初始值+每級成長」。可爬高 / 可下降是移動時允許的高低差。技能欄是敵方單位（編號 10 以上）出場時拿到的技能清單（RACE `0x4e`）。', '']
    for g in (1, 2):
        out += sec_races(g, mn[g])
    text = '\n'.join(out)
    if len(sys.argv) > 1 and sys.argv[1].startswith('-'):   # -h / --help must not become an output file named "-h"
        print('usage: python tools/data_tables.py [OUT.md]   (no argument: print to stdout)')
        return
    if len(sys.argv) > 1:
        open(sys.argv[1], 'w', encoding='utf-8', newline='\n').write(text)
    else:
        sys.stdout.reconfigure(encoding='utf-8')
        print(text)


if __name__ == '__main__':
    main()
