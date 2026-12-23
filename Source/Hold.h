#ifndef TIBAO_HOLD_H
#define TIBAO_HOLD_H
#include "Guard.h"
// Independent of the initial press burst, autorepeat, trial resets and keyboard layout text.
// Only currently held ordinary physical keys are retained. No history is kept.
typedef struct {
    uint64_t down[52], changed; unsigned count;
    bool latched;
    uint64_t waitMask;
} TBHold;
static inline void tb_hold_clear(TBHold *h) {memset(h,0,sizeof(*h));}
static inline bool tb_motion(unsigned k) {
    return k==13 || k==0 || k==1 || k==2 || k==49; // W A S D Space
}
static inline void tb_hold_event(TBHold *h,unsigned k,bool down,bool repeat,unsigned mods,uint64_t now) {
    if(repeat)return;
    h->changed=now;
    if(k>=52 || k==48) return;
    if(h->down[k]) { h->down[k]=0; h->count--; }
    if(down && !mods) { h->down[k]=now?now:1; h->count++; }
    if(h->count<2) h->latched=false;
}
static inline void tb_hold_input(TBHold *h,const TBWhitelist *list,unsigned k,bool down,
                                 bool repeat,unsigned mods,uint64_t now) {
    // Ignored keys must not even restart the stationary interval.
    if (!tb_ignored(list,k)) tb_hold_event(h,k,down,repeat,mods,now);
}
static inline void tb_hold_apply_list(TBHold *h,const TBWhitelist *list,uint64_t now) {
    if (h->waitMask) return; // A lock already in progress keeps its original release set.
    for(unsigned k=0;k<52;k++) if(h->down[k] && tb_ignored(list,k))
        tb_hold_event(h,k,false,false,0,now);
}
typedef bool (*TBVerifyKey)(unsigned);
// A sustained hold is a temporary guard. Keys pressed after the trip cannot
// keep the guard stuck on. A hardware check covers a missed key-up.
static inline void tb_hold_arm(TBHold *h, TBVerifyKey verify) {
    h->waitMask=0;
    for(unsigned k=0;k<52;k++)if(h->down[k] && (!verify || verify(k)))
        h->waitMask|=UINT64_C(1)<<k;
}
static inline bool tb_hold_released(TBHold *h, unsigned key, TBVerifyKey verify) {
    if(!h->waitMask)return false;
    if(key<52)h->waitMask&=~(UINT64_C(1)<<key);
    if(verify)for(unsigned k=0;k<52;k++)if((h->waitMask&(UINT64_C(1)<<k)) && !verify(k))
        h->waitMask&=~(UINT64_C(1)<<k);
    if(h->waitMask)return false;
    tb_hold_clear(h);return true;
}
// 3 ordinary keys held for 800 ms, or a neighboring pair for 1.6 s.
// Common movement-only combinations do not qualify. Return the rule that fired.
static inline int tb_hold_reason(const TBHold *h,uint64_t now,unsigned mods,TBVerifyKey verify) {
    if(h->count<2 || mods || now<h->changed || now-h->changed<800) return 0;
    unsigned n=0,p=0,pair[52];bool other=false;
    for(unsigned k=0;k<52;k++) {
        uint64_t start=h->down[k];
        if(!start || now<start || now-start<800)continue;
        if(verify && !verify(k))continue;
        n++;if(!tb_motion(k))other=true;
        if(now-start>=1600)pair[p++]=k;
    }
    if(n>=3 && other)return 3;
    if(now-h->changed<1600)return 0;
    for(unsigned i=0;i<p;i++)for(unsigned j=0;j<i;j++){
        if(tb_motion(pair[i]) && tb_motion(pair[j]))continue;
        if(tb_near(pair[i],pair[j],6))return 2;
    }
    return 0;
}
static inline int tb_hold_poll(TBHold *h,uint64_t now,unsigned mods,TBVerifyKey verify) {
    int reason=tb_hold_reason(h,now,mods,verify);
    bool fresh=reason && !h->latched;
    h->latched=reason!=0;
    return fresh?reason:0;
}
#endif
