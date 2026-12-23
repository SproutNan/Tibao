#ifndef TIBAO_KEYMAP_H
#define TIBAO_KEYMAP_H
// Virtual key numbers, grouped by physical position. Ordinary keyDown/keyUp
// only. Modifier transitions and system-defined media events are separate.
typedef struct {unsigned code; const char *name;} TBPick;
typedef struct {unsigned page, row, columns, count; const TBPick *keys;} TBPickRow;
#define TB_ROW(p,r,c,...) {p,r,c,sizeof((TBPick[]){__VA_ARGS__})/sizeof(TBPick),(const TBPick[]){__VA_ARGS__}}
static const TBPickRow tb_rows[]={
    TB_ROW(0,0,4, {51,"⌫  退格"},{117,"⌦  向前删除"},{49,"空格"},{36,"回车"}),
    TB_ROW(0,1,4, {48,"Tab"},{53,"Esc"},{115,"Home"},{119,"End"}),
    TB_ROW(0,2,4, {123,"←  左"},{124,"→  右"},{126,"↑  上"},{125,"↓  下"}),
    TB_ROW(0,3,4, {116,"Page Up"},{121,"Page Down"},{114,"Help / Insert"}),
    TB_ROW(1,0,13, {50,"`"},{18,"1"},{19,"2"},{20,"3"},{21,"4"},{23,"5"},{22,"6"},{26,"7"},{28,"8"},{25,"9"},{29,"0"},{27,"-"},{24,"="}),
    TB_ROW(1,1,13, {12,"Q"},{13,"W"},{14,"E"},{15,"R"},{17,"T"},{16,"Y"},{32,"U"},{34,"I"},{31,"O"},{35,"P"},{33,"["},{30,"]"},{42,"\\"}),
    TB_ROW(1,2,13, {0,"A"},{1,"S"},{2,"D"},{3,"F"},{5,"G"},{4,"H"},{38,"J"},{40,"K"},{37,"L"},{41,";"},{39,"'"}),
    TB_ROW(1,3,13, {6,"Z"},{7,"X"},{8,"C"},{9,"V"},{11,"B"},{45,"N"},{46,"M"},{43,","},{47,"."},{44,"/"}),
    TB_ROW(2,0,5, {122,"F1"},{120,"F2"},{99,"F3"},{118,"F4"},{96,"F5"}),
    TB_ROW(2,1,5, {97,"F6"},{98,"F7"},{100,"F8"},{101,"F9"},{109,"F10"}),
    TB_ROW(2,2,5, {103,"F11"},{111,"F12"},{105,"F13"},{107,"F14"},{113,"F15"}),
    TB_ROW(2,3,5, {106,"F16"},{64,"F17"},{79,"F18"},{80,"F19"},{90,"F20"}),
    TB_ROW(3,0,5, {89,"7"},{91,"8"},{92,"9"},{75,"÷"},{67,"×"}),
    TB_ROW(3,1,5, {86,"4"},{87,"5"},{88,"6"},{78,"−"},{69,"+"}),
    TB_ROW(3,2,5, {83,"1"},{84,"2"},{85,"3"},{81,"="},{71,"Clear"}),
    TB_ROW(3,3,5, {82,"0"},{65,"小数点"},{95,"JIS 逗号"},{76,"Enter"}),
    TB_ROW(4,0,3, {10,"ISO §"},{93,"JIS ¥"},{94,"JIS 下划线"}),
    TB_ROW(4,1,3, {102,"JIS 英数"},{104,"JIS かな"})
};
#undef TB_ROW
#endif
