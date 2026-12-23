#ifndef TIBAO_WHITELIST_H
#define TIBAO_WHITELIST_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

enum { TB_NKEYS=256, TB_BACKSPACE=51 };
typedef struct { uint8_t bits[TB_NKEYS/8]; } TBWhitelist;
static inline bool tb_ignored(const TBWhitelist *list,unsigned k) {
    return k<TB_NKEYS && (list->bits[k/8] & (1u<<(k%8)))!=0;
}
static inline void tb_choose(TBWhitelist *list,unsigned k,bool on) {
    if (k>=TB_NKEYS) return;
    unsigned mask=1u<<(k%8);
    if (on) list->bits[k/8]|=mask;
    else list->bits[k/8]&=~mask;
}
static inline unsigned tb_choice_count(const TBWhitelist *list) {
    unsigned n=0;
    for(unsigned k=0;k<TB_NKEYS;k++) n+=tb_ignored(list,k);
    return n;
}
static inline TBWhitelist tb_default_list(void) {
    TBWhitelist list={0};
    tb_choose(&list,TB_BACKSPACE,true);
    return list;
}
// The stored value is a versioned bitmap of physical key codes. An all-zero
// bitmap is an explicit user choice and is distinct from a missing preference.
static inline TBWhitelist tb_load_list(const void *bytes,size_t length) {
    if(!bytes || length!=sizeof(TBWhitelist))return tb_default_list();
    TBWhitelist list;
    memcpy(&list,bytes,length);
    return list;
}
#endif
