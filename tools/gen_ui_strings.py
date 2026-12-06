"""Generate src/ui_strings.h: engine UI labels encoded as Big5 C string literals.

The text module renders game-encoded (Big5) bytes, so engine-side labels are
stored the same way. Run: python tools/gen_ui_strings.py
"""
from pathlib import Path

ITEMS = [
    ("UI_MOVE", "移動"),
    ("UI_ATTACK", "攻擊"),
    ("UI_MAGIC", "魔法"),
    ("UI_ITEM", "道具"),
    ("UI_WAIT", "待機"),
    ("UI_END_TURN", "回合結束"),
    ("UI_CANCEL", "取消"),
    ("UI_ENEMY_PHASE", "敵方回合"),
    ("UI_PLAYER_PHASE", "我方回合"),
    ("UI_CHOOSE_DIR", "請指定方向"),
    ("UI_WIN", "勝利"),
    ("UI_LOSE", "全軍覆沒"),
    ("UI_GOLD_FMT", "獲得%dGold"),
    ("UI_LEVEL_UP", "升級！"),
    ("UI_MISS", "MISS"),
    ("UI_FOUND", "發現了什麼！"),  # FS1 0x44d91c
    ("UI_FOUND2", "發現什麼了！"),  # FS2 0x45ecf8
    ("UI_GOT_ITEM", "獲得%s"),  # FS1 0x44d8e8 / FS2 0x45ecbc: the pickup message of an item (the item name)
    ("UI_CANT_CARRY", "可是已經不能再拿下去了"),  # FS1 0x44d8f0
    ("UI_CANT_CARRY2", "但是已經無法再持有了"),  # FS2 0x45eccc
    ("UI_NO_UNIT", "沒有可行動的角色"),
    ("UI_TURN_FMT", "第 %d 回合"),  # FS1 0x44da34
    ("UI_TURN_FMT2", "第 %d回合"),  # FS2 0x45ee48 (no space after the number)
    ("UI_NO_TARGET", "沒有可以攻擊的對象"),
    ("UI_HP", "HP"),
    ("UI_MP", "MP"),
    ("UI_LV", "Lv"),
    # --- src/ui.c (shop, roster, save slots) ---
    ("UI_SLOT_TITLE", "選擇進度"),
    ("UI_SLOT_PROMPT_LOAD", "請指定讀取的進度"),
    ("UI_SLOT_PROMPT_SAVE", "請指定儲存的地方"),
    ("UI_TAB_STATS", "能力"),
    ("UI_TAB_EQUIP", "裝備"),
    ("UI_TAB_SKILL", "特技"),
    ("UI_LBL_HP", "體力"),
    ("UI_LBL_MP", "魔力"),
    ("UI_LBL_ATK", "攻擊力"),
    ("UI_LBL_DEF", "防禦力"),
    ("UI_LBL_WIS", "智力"),
    ("UI_LBL_MGR", "抗魔力"),
    ("UI_LBL_AGR", "敏捷度"),
    ("UI_LBL_EXP", "經驗值"),
    ("UI_SLOT_WEAPON", "武器"),
    ("UI_SLOT_ARMOR", "防具"),
    ("UI_SLOT_ACC1", "裝備1"),
    ("UI_SLOT_ACC2", "裝備2"),
    ("UI_CARRY", "持有物"),
    ("UI_NOTHING", "沒有"),
    ("UI_HDR_NAME", "名稱"),
    ("UI_HDR_PRICE", "價格"),
    ("UI_HDR_COUNT", "件數"),
    ("UI_HELD_GOLD", "持有金"),
    ("UI_BUY", "購買"),
    ("UI_LEAVE_SHOP", "走出商店"),
    ("UI_PARTY_LIST", "人物一覽"),
    ("UI_OK_FS2", "決定"),
    ("UI_NOT_BUY", "不買"),
    ("UI_BOUGHT_FS2", "買了"),
    ("UI_WHO_BUYS_FS2", "是誰要買的呢？"),
    ("UI_CURRENT_HOLD_FS2", "現在的持有物品"),
    ("UI_HOW_MANY_FS2", "請問要購買幾個？"),
    ("UI_HELD_GOLD_FS2", "所持金額"),
    ("UI_SHOP_HINT_FS2", "請在欲購買商品的選項上連續按兩下滑鼠鈕"),
    ("UI_BOUGHT", "買了！"),
    ("UI_SOLD", "賣了！"),  # FS1 dialog 153
    ("UI_NOT_SELL", "不賣"),
    ("UI_SOLD_FS2", "賣了"),  # FS2 dialog 153
    ("UI_NOT_SELL_FS2", "不賣！"),
    ("UI_WHO_BUYS", "請問是誰要買呢？"),
    ("UI_HOW_MANY", "請問要買幾個呢？"),
    ("UI_SELL_HOW_MANY", "請問要賣幾個呢？"),
    ("UI_CONFIRM_LEAVE", "您確定要走出商店嗎？"),
    ("UI_AMOUNT", "金額"),
    ("UI_CURRENT_HOLD", "現在的持有品"),
    ("UI_YES", "是"),
    ("UI_NO", "否"),
    ("UI_UNEQUIP", "解開"),
    ("UI_SELL_FMT", "用%d販賣"),
    ("UI_SELL", "販賣"),
    ("UI_GIVE", "交給"),
    ("UI_GIVE_WHO", "要交給誰呢？"),
    ("UI_CANT_EQUIP", "此項無法裝備"),
    ("UI_CANT_UNEQUIP", "因持有物已滿所以解不開"),
    ("UI_PACK_FULL_FMT", "%s的持有物已滿"),
    ("UI_CLOSE", "關閉"),
    ("UI_OK", "確定"),
    ("UI_NEW_GAME", "重新開始"),
    ("UI_LOAD", "讀取"),
    ("UI_SAVE", "儲存"),
    ("UI_SAVED", "已經儲存了"),
    ("UI_NOT_ENOUGH", "金錢不足"),
    ("UI_SELL_HINT", "連續按兩下滑鼠鈕即可販賣"),
    ("UI_QTY", "個數"),
    ("UI_NONE", "（無）"),
    ("UI_ROSTER", "角色一覽"),
    ("UI_ROSTER_FS2", "人物一覽"),
    ("UI_SHOP_TITLE", "物品目錄"),
    # --- src/options.c (F11 settings) ---
    ("UI_OPT_TITLE", "環境設定"),
    ("UI_L_TITLE", "神奇傳說的環境設定"),  # FS1 dialog 156 caption
    ("UI_L_TITLE2", "神奇傳說環境設定"),  # FS2 dialog 156 caption
    ("UI_L_MUSIC", "使用音源"),  # dialog 156 static
    # dialog 156 hint box, port wording (owner 2026-12-04); the first line is the heading, launch.c adds the line break
    ("UI_L_HINT_FULL1", "選擇是否要以全畫面模式玩遊戲"),
    ("UI_L_HINT_FULL2", "遊戲中按 F4 也能切換，視窗大小在 F11 選項裡調整"),
    ("UI_L_HINT_MUSIC1", "選擇音源"),
    ("UI_L_HINT_MUSIC2", "CD-DA 需有音樂光碟的 CUE/BIN 檔，請放在 ISO 資料夾"),
    ("UI_OPT_MUSIC", "選擇音源"),
    ("UI_OPT_MUSIC_OFF", "無音樂"),
    ("UI_OPT_SFX", "效果音"),
    ("UI_OPT_VOL_MASTER", "主音量"),
    ("UI_OPT_VOL_BGM", "音樂音量"),
    ("UI_OPT_VOL_VOICE", "語音音量"),
    ("UI_OPT_VOL_SFX", "效果音量"),
    ("UI_OPT_FULLSCREEN", "全畫面顯示"),
    ("UI_OPT_SCALE", "視窗倍率"),
    ("UI_OPT_CURSOR", "滑鼠指標大小"),
    ("UI_OPT_SWAP", "將左鍵改為右鍵"),
    ("UI_OPT_NOZOOM", "不執行縮放處理"),
    ("UI_OPT_NOPAL", "不執行色彩效果"),
    ("UI_OPT_NOFX", "不執行特殊效果"),
    ("UI_OPT_SKIP_FRIEND", "不執行我方戰鬥效果"),
    ("UI_OPT_SKIP_ENEMY", "不執行敵人戰鬥效果"),
    ("UI_OPT_SEETHRU", "即使被障礙物遮住也看得見"),
    ("UI_OPT_HINT", "上下選擇　左右調整　Esc取消"),
    # --- src/bui.c / battle.c: original battle HUD (hint box, popup menu, dialogs; strings from FS.EXE 0x44d7a0..0x44d8d0) ---
    ("UI_H_MOVE", "移動目的地"),
    ("UI_H_OR", "或"),
    ("UI_H_ATTACK", "欲攻擊的對象"),
    ("UI_H_LEFT", "請按左鍵"),
    ("UI_H_SPELL", "請指定施魔法的地點"),
    ("UI_H_USE", "請指定使用對象"),
    ("UI_H_CAST_ASK", "您確定要在這裡施魔法嗎？"),
    ("UI_STATE0", "正常"),
    ("UI_STATE1", "絕息"),
    ("UI_STATE2", "毒氣"),
    ("UI_STATE3", "昏睡"),
    ("UI_STATE4", "石化"),
    ("UI_STATE5", "冷凍"),
    ("UI_STATE6", "沉默"),
    ("UI_STATE7", "出神"),
    ("UI_STATE8", "痲痺"),
    ("UI_STATE2_FS2", "毒"),  # FS2 state names (bui_state_name)
    ("UI_STATE5_FS2", "結凍"),
    ("UI_STATE7_FS2", "誘惑"),
    ("UI_STATE8_FS2", "麻痺"),
    ("UI_H_LEFT_FS2", "請按左鍵指定"),  # FS2 0x45ebd0: the move / attack hint (0x41f24d)
    ("UI_H_ATTACK_FS2", "攻擊對象"),  # FS2 0x45ebf0
    ("UI_P_ACT", "的行動"),
    ("UI_P_MAGIC", "的魔法/特技"),
    ("UI_P_ITEMS", "使用道具"),
    ("UI_P_ROSTER", "角色一覽"),
    ("UI_P_MAP", "整體地圖"),
    ("UI_P_ENDTURN", "回合結束"),
    ("UI_P_FULL", "全畫面顯示"),
    ("UI_P_OBJ", "過關條件"),
    ("UI_P_SYSTEM", "系統"),
    ("UI_P_LOAD", "讀取"),
    ("UI_P_SAVE", "儲存"),
    ("UI_P_OPT", "環境設定"),
    ("UI_P_QUIT", "結束遊戲"),
    ("UI_P_CAST", "施魔法"),
    ("UI_P_NOCAST", "不施魔法"),
    ("UI_P_NOTARGET", "沒有施魔法的對象"),
    ("UI_D_CONFIRM", "確認"),
    ("UI_D_ENDTURN", "您確定要結束回合嗎？"),
    ("UI_D_QUIT", "您確定要結束嗎？"),  # FS1 quit confirmation (F12 / 結束遊戲)
    ("UI_D_QUIT_FS2", "您確定要結束遊戲嗎？"),  # FS2 quit confirmation
    ("UI_D_YES", "是"),
    ("UI_D_NO", "否"),
    ("UI_D_EXP", "獲得%3d 點的經驗值"),
    ("UI_D_LVUP", "等級提升到%d！"),
    ("UI_D_NOUNIT", "沒有可行動的角色"),
    ("UI_D_OBJ_FMT", "%s"),
    ("UI_LBL_ELEM", "屬性"),
    ("UI_D_CAST", "您確定要在這裡施魔法嗎？"),
    ("UI_LBL_STATE", "狀態"),
    ("UI_D_IDENTITY", "%s的身份"),
]


def c_literal(b: bytes) -> str:
    out = []
    for c in b:
        if c >= 0x80 or c in (0x22, 0x5C):
            out.append("\\x%02x" % c)
        else:
            out.append(chr(c))
    # split after hex escapes so a following hex digit isn't swallowed
    return '"' + '" "'.join(["".join(out)]) + '"'


def main() -> None:
    lines = [
        "/* SPDX-License-Identifier: GPL-3.0-or-later */",
        "/* UI strings in Big5 (the text module draws game-encoded text).",
        " * Generated by tools/gen_ui_strings.py - do not edit. */",
        "#ifndef FARLAND_UI_STRINGS_H",
        "#define FARLAND_UI_STRINGS_H",
        "",
    ]
    for key, text in ITEMS:
        b = text.encode("cp950")
        # emit each byte escape as its own literal piece to avoid \x greediness
        parts = []
        for c in b:
            if c >= 0x80 or c in (0x22, 0x5C):
                parts.append('"\\x%02x"' % c)
            else:
                parts.append('"%s"' % chr(c))
        lines.append("#define %s %s /* %s */" % (key, " ".join(parts), text))
    lines += ["", "#endif", ""]
    out = Path(__file__).resolve().parent.parent / "src" / "ui_strings.h"
    out.write_text("\n".join(lines), encoding="utf-8")
    print("wrote", out)


if __name__ == "__main__":
    main()
