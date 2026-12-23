#ifndef TIBAO_OBSERVE_H
#define TIBAO_OBSERVE_H
#include "Guard.h"
// Compare trigger counts in memory only. Actual event tap is listen-only.
typedef struct { TBState profiles[3]; uint64_t end; bool on, hasData; } TBObserve;
static inline void tb_watch_begin(TBObserve *o,uint64_t now) {
    memset(o,0,sizeof(*o));
    o->on=true; o->hasData=true; o->end=now+600000;
    o->profiles[0].conservative=true;
    o->profiles[2].sensitive=true;
    for(int i=0;i<3;i++) tb_mode(&o->profiles[i],TB_TEST,now);
}
static inline void tb_watch_list(TBObserve *o,TBWhitelist list) {
    for(int i=0;i<3;i++) tb_apply_list(&o->profiles[i],list);
}
static inline void tb_watch_reset_keys(TBObserve *o,uint64_t now) {
    for(int i=0;i<3;i++) tb_stream_reset(&o->profiles[i],now);
}
static inline void tb_watch_event(TBObserve *o,unsigned code,bool down,bool repeat,unsigned mods,uint64_t time) {
    for(int i=0;i<3;i++) (void)tb_key(&o->profiles[i],code,down,repeat,mods,time);
}
#endif
