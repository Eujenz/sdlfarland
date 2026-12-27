# Known differences from the original

[繁體中文](known-differences.md) | **English** | [日本語](known-differences.ja.md)

This engine aims for no difference a player can notice. The remaining ones are listed here; most are deliberate.

## Limits and parts not yet compared

- Tested only on Windows 10/11.
- Some targeted spells of part 2 are not yet fully compared with the original; the values of the other spells and items match.
- Enemies act as in the original for the first turns, then diverge because the random numbers differ.
- The F11 options window follows the original's style, but it is larger because it also holds this engine's own settings; some lists are this engine's own design; part 2's save and load windows are not compared pixel by pixel (part 2's shop has been compared pixel by pixel with the original).

## Deliberately different

- In battle, 移動 (Move) in the unit list (or a double click on a unit at the left) scrolls the map to the unit and then selects it, showing its move range; the original only scrolls the map.
- In the equipment popup of the unit list, 用○○販賣 (sell) is the last entry, to avoid a wrong click; in the original it is the second.
- A new voice line interrupts the one playing (the original overlaps them; deliberately not copied).
- In the identity window of named units and bosses (the large dialog) the race description joins its hard line breaks, uses the full width under the portrait and shows up to 3 lines; the original wraps about every 10 characters and shows only about 3 lines, cutting the rest off. Deliberately not copied, so the whole text can be read.
- In the description boxes for items, equipment and skills (the roster pages and the shops) the text joins its hard line breaks and wraps at the full width of the box; the lines saying who can equip an item and its bonuses stay on lines of their own. The original shows the line breaks stored in the data, about 10 to 18 characters a line, and often leaves the right side empty. Deliberately not copied, so the box is filled.
- In the item and equipment description boxes (the roster 裝備 / 道具 pages and the shop) the text keeps clear of the frame (at least 3 px above and 4 px to the left); the original's text touches it, 1 px below and 2 px right of the frame. The roster's description box is therefore 2 px taller than the original's. Deliberately not copied, so the text does not touch the frame.
- The full-width plus "＋" in description texts (for example "防禦力＋20點") is drawn by the 12 and 13 px MingLiU bitmap strikes as a glyph identical to "十"; it is replaced by a symmetric plus (equal arms, centred on the digits' mid-line, same advance, so wrapping is unchanged). Sizes of 14 px and up, the game font and every other character are untouched. Deliberately not copied, so "＋" can be told from "十".
- In the identity window of ordinary enemies (the small dialog), when a hard line break in the race description is followed by 。 ， or 、, the original starts the next line with the punctuation mark; here the mark moves to the end of the previous line, the break stays where it is, and the previous line is never pushed past the box width (otherwise the text is left as in the data). Deliberately not copied, so no line starts with punctuation.
- The staff list at the end of part 1's hidden chapters (chapter 50) is shown. The original shows only a black screen with music because of a bug (an incomplete layer order puts the black layer over the text); deliberately not copied.
- The save and load lists show the whole date and time (for example "12/ 2  1:08") in the date column. The original draws the date at x 470 of the row, where the scroll bar clips the time, so only "12/ 2" is visible; deliberately not copied, so the full save time can be read.
- When buying items in a shop, the amount stops at the stock limit minus what you already own (99 in part 1, 9999 in part 2). The original accepts more and still charges for what does not fit, which is then lost. Deliberately not copied, so no gold is wasted.
- In part 2, when the story gives an item to a character whose pack is full, the message names the item that does not fit (for example John's gift on day 10: 「無法再持有疾風戒指」, "cannot carry any more 疾風戒指"). The original fills in the character's name by mistake (「無法再持有卡羚」). Deliberately not copied, so the sentence makes sense.

## Cheats that work as in the original

- The well-known part 1 cheats work as in the original: item transfer (the load dialog's New Game, 重新開始, keeps the items), infinite items (an item bought up to 99 is not used up) and infinite money (selling those items). The secret treasure chests and the hidden chapters work as usual.
