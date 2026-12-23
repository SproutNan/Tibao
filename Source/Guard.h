#ifndef TIBAO_GUARD_H
#define TIBAO_GUARD_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "Whitelist.h"

// A synchronous filter. No text conversion, logging, delayed replay, or undo.
enum { TB_SHIFT=1, TB_CTRL=2, TB_OPTION=4, TB_CMD=8 };
typedef enum { TB_LIVE, TB_PAW, TB_MANUAL, TB_IDLE, TB_TEST, TB_PAUSED } TBMode;
typedef enum { TB_PASS, TB_DROP, TB_TRIPPED, TB_CONFIRM, TB_TEST_HIT, TB_REPEAT_STOP } TBAction;
typedef struct {
    uint64_t since;
    bool down, muted, quietStart, stopped, omitted, limited;
} TBKey;
typedef struct {
    TBKey keys[TB_NKEYS];
    TBWhitelist ignore;
    TBMode mode;
    bool sensitive, conservative, confirm, limitRepeat, shiftDown;
    unsigned held;
    uint64_t lastShift, lastTyping, confirmUntil, protectUntil, testEnd;
    unsigned shiftCount, confirmKey, confirmMods, trips, testHits, testPresses, testIgnored;
} TBState;

static inline bool tb_locked(const TBState *s) {
    return s->mode==TB_MANUAL || s->mode==TB_IDLE || s->mode==TB_PAW;
}
static inline void tb_cancel_confirm(TBState *s) {
    s->confirmUntil=0;
    s->confirmKey=s->confirmMods=0;
}
// Apply immediately, retaining release/mute state for each physical down.
// A deselected key rejoins detection on its next new press.
static inline void tb_apply_list(TBState *s,TBWhitelist list) {
    s->ignore=list;
    tb_cancel_confirm(s);
    for(unsigned i=0;i<TB_NKEYS;i++){
        TBKey *k=&s->keys[i];
        if(!k->down || k->omitted || !tb_ignored(&list,i))continue;
        s->held--;
        k->omitted=true;
        k->since=0;
        k->quietStart=k->limited=false;
    }
}
static inline void tb_stream_reset(TBState *s, uint64_t now) {
    memset(s->keys, 0, sizeof s->keys); s->held=0;
    tb_cancel_confirm(s);
    s->shiftCount=0; s->shiftDown=false; s->lastShift=0;
    s->protectUntil=0; s->lastTyping=now;
}
static inline void tb_mode(TBState *s, TBMode m, uint64_t now) {
    // Keep down/up pairs consistent across mode switches. In particular, a
    // held, blocked key must not start auto-repeating just after an unlock.
    for (unsigned i=0; i<TB_NKEYS; ++i) {
        s->keys[i].since=0;
        if ((m==TB_IDLE || m==TB_PAW || m==TB_MANUAL) && s->keys[i].down) s->keys[i].stopped=true;
    }
    s->mode=m;
    tb_cancel_confirm(s);
    s->shiftCount=0; s->shiftDown=false; s->lastShift=0;
    s->lastTyping=now; s->protectUntil=0;
    s->testEnd=0;
    if (m==TB_TEST) { s->testEnd=now+15000; s->testHits=0; s->testPresses=0; s->testIgnored=0; }
}
static inline bool tb_shift(TBState *s, bool isDown, uint64_t now) {
    if (!tb_locked(s) && s->mode!=TB_TEST) return false;
    if (s->shiftDown==isDown) return false;
    s->shiftDown=isDown;
    if (!isDown) return false;
    if (now<s->lastShift || now-s->lastShift>520) s->shiftCount=0;
    s->lastShift=now;
    if (++s->shiftCount<3) return false;
    tb_mode(s,TB_LIVE,now);
    return true;
}
static inline int tb_abs(int x) {return x<0?-x:x;}

// Mac virtual-key positions in quarter-key horizontal units. The long space
// bar is treated as a span, not as a single dot. Layout is physical (ANSI/ISO).
static inline bool tb_pos(unsigned code, int *lo, int *hi, int *row) {
    static const uint8_t rows[5][15]={
        {50,18,19,20,21,23,22,26,28,25,29,27,24,51,255},
        {48,12,13,14,15,17,16,32,34,31,35,33,30,42,255},
        {255,0,1,2,3,5,4,38,40,37,41,39,36,255,255},
        {255,6,7,8,9,11,45,46,43,47,44,255,255,255,255},
        {49,255,255,255,255,255,255,255,255,255,255,255,255,255,255}
    };
    static const int offsets[5]={0,2,3,5,0};
    if (code>=128) return false;
    for (int y=0; y<5; y++) for (int x=0; x<15; x++) {
        if (rows[y][x]!=code) continue;
        *row=y; *lo=*hi=x*4+offsets[y];
        if (code==49) { *lo=15; *hi=37; }
        if (code==36 || code==51) *hi+=3;
        return true;
    }
    return false;
}
static inline bool tb_near(unsigned a, unsigned b, int reach) {
    int x0,x1,y,u0,u1,v;
    if (!tb_pos(a,&x0,&x1,&y) || !tb_pos(b,&u0,&u1,&v)) return false;
    int dx=x0>u1?x0-u1:(u0>x1?u0-x1:0);
    int dy=4*tb_abs(y-v);
    return dx*dx+dy*dy <= reach*reach;
}
static inline bool tb_cluster(const TBState *s, unsigned code, uint64_t now) {
    if (s->held<(s->conservative ? 4u : s->sensitive ? 2u : 3u)) return false;
    int compact=1, broad=1;
    for (unsigned i=0; i<TB_NKEYS; i++) {
        const TBKey *k=&s->keys[i];
        if (i==code || !k->down || !k->since) continue;
        uint64_t dt=now-k->since;
        if (dt>(s->conservative ? 45u : 90u)) continue;
        if (++broad>=4) return true;
        if (s->conservative) continue;
        if (s->sensitive && dt<=16 && tb_near(code,i,6)) return true;
        if (dt<=(s->sensitive?75:55) && tb_near(code,i,10) && ++compact>=3) return true;
    }
    return false;
}
static inline bool tb_risky(unsigned k, unsigned mods) {
    return k==36 || k==76 || ((mods&TB_CMD) && (k==12 || k==13));
}
static inline bool tb_text_key(unsigned k) {
    // Main section, Backspace, Escape excluded, keypad Enter and forward Delete.
    return (k<=51 && k!=48) || k==76 || k==117;
}
static inline TBAction tb_key(TBState *s, unsigned code, bool down, bool repeat,
                              unsigned mods, uint64_t now) {
    bool test=s->mode==TB_TEST;
    if (code>=TB_NKEYS) return (tb_locked(s)||test) ? TB_DROP : TB_PASS;
    TBKey *k=&s->keys[code];
    if (!down) {
        // Let the application release any key it actually received pre-lock.
        bool muted=k->muted || (!k->down && (tb_locked(s)||test));
        if (k->down && !k->omitted) s->held--;
        *k=(TBKey){0};
        return muted ? TB_DROP : TB_PASS;
    }
    s->shiftCount=0;
    if (repeat) {
        s->lastTyping=now;
        if (k->muted || k->stopped || tb_locked(s) || test) return TB_DROP;
        if (k->omitted || tb_ignored(&s->ignore,code)) return TB_PASS;
        if (k->limited) return TB_DROP;
        if (s->limitRepeat && k->quietStart && tb_text_key(code)) {
            k->limited=true;
            return TB_REPEAT_STOP;
        }
        return TB_PASS;
    }
    // A fresh non-repeat press also recovers from a lost release (e.g. USB unplug).
    bool newPress=!k->down;
    bool omitted=tb_ignored(&s->ignore,code);
    if (!newPress && !k->omitted) s->held--;
    if (!omitted) s->held++;
    *k=(TBKey){.down=true, .omitted=omitted, .since=omitted?0:now};
    if (s->mode==TB_PAUSED) return TB_PASS;
    if (tb_locked(s)) { k->muted=true; return TB_DROP; }
    if (omitted) {
        if (test) { s->testIgnored++; k->muted=true; return TB_DROP; }
        // Count activity for the idle clock only. Never arm a confirmation
        // or contribute to a burst, even as the first or last key.
        tb_cancel_confirm(s);
        s->lastTyping=now;
        return TB_PASS;
    }
    if (test) s->testPresses++;
    // In the conservative profile, command chords must not become the fourth
    // key of a preceding typing burst. Explicit confirmation is orthogonal.
    if (s->conservative && (mods&(TB_CMD|TB_CTRL|TB_OPTION))) k->since=0;
    if (k->since && tb_cluster(s,code,now)) {
        k->muted=true;
        if (test) {
            s->testHits++;
            for (unsigned i=0; i<TB_NKEYS; i++) s->keys[i].since=0;
            return TB_TEST_HIT;
        }
        s->trips++;
        tb_mode(s,TB_PAW,now);
        return TB_TRIPPED;
    }
    if (test) { k->muted=true; return TB_DROP; }
    if (now>=s->lastTyping && now-s->lastTyping>=5000) s->protectUntil=now+160;
    k->quietStart=now<s->protectUntil;
    s->lastTyping=now;
    if (s->confirm && tb_risky(code,mods)) {
        bool match=newPress && s->confirmUntil && now<s->confirmUntil &&
                   code==s->confirmKey && mods==s->confirmMods;
        if (!match && (now<s->protectUntil || s->confirmUntil)) {
            s->confirmKey=code; s->confirmMods=mods;
            s->confirmUntil=now+1800; k->muted=true;
            return TB_CONFIRM;
        }
        if (match) s->protectUntil=0;
    }
    tb_cancel_confirm(s);
    return TB_PASS;
}
#endif
