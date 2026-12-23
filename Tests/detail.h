// Standalone replay analysis. Export only aggregate counts and 2-4 key contexts,
// without user identifiers, full sentences or absolute timestamps.
#include "../Source/Hold.h"
#include <stdio.h>
#define MAX_HITS 30000
typedef struct { unsigned m,key,order,w,dt,after,correct,tie,group; } Hit;
static Hit hits[MAX_HITS];
typedef struct {uint64_t mask;unsigned reason,extra,repeat;} Still;
static Still still[MAX_HITS];static unsigned nStill;
static unsigned nHits,base[64],two[4096],three[262144],four[16777216];
static unsigned hold2,hold3,combined,dual,senN,stable2,stable3,stableboth,stablecombo,strict3,oldAny;
static unsigned compact(unsigned k){
    if(k<=53)return k;
    switch(k){
        case 115:return 54;case 116:return 55;case 117:return 56;case 119:return 57;
        case 121:return 58;case 123:return 59;case 124:return 60;case 125:return 61;case 126:return 62;
        default:return 63;
    }
}
static int details(const Event *es,size_t b,size_t e){
    unsigned suffix=0,n=0,prev[3]={0};
    bool logged=false;
    uint64_t times[4]={0}; TBState profiles[3]={0};
    for (unsigned i=0;i<3;i++) profiles[i].ignore=replayList;
    profiles[1].sensitive=true;profiles[2].conservative=true;
    TBHold hold={0};bool hh2=false,hh3=false,ok2=false,ok3=false;
    for(size_t j=b;j<e;j++){
        Event a=es[j];unsigned key=compact(a.key);
        if(hold.count>=2 && a.t>=hold.changed+800) {
            // Evaluate at the end of this unchanged interval, before the next transition.
            // No human-readable content or real keyboard is involved.
            int rule=tb_hold_reason(&hold,a.t,0,NULL);
            ok2|=rule==2;ok3|=rule==3;
            if(rule && !logged){
                if(nStill>=MAX_HITS) return -3;
                logged=true;
                uint64_t mask=0;
                for(unsigned k=0;k<52;k++)if(hold.down[k])mask|=UINT64_C(1)<<k;
                Still st={mask,(unsigned)rule,0,0};
                for(size_t x=j;x<e && mask;x++){
                    Event ev=es[x];
                    uint64_t bit=ev.key<52 ? UINT64_C(1)<<ev.key : 0;
                    if(!ev.down){mask&=~bit;continue;}
                    if(mask&bit)st.repeat++;else st.extra++;
                }
                still[nStill++]=st;
            }
        }
        if(!a.down && hold.count>=2) {
            // Ablation without the stillness requirement.
            uint64_t last=hold.changed; hold.changed=0;
            int rule=tb_hold_reason(&hold,a.t,0,NULL);
            hh2|=rule==2;hh3|=rule==3;hold.changed=last;
        }
        tb_hold_input(&hold,&replayList,a.key,a.down,false,0,a.t);
        if(a.down){
            suffix=((suffix<<6)|key)&16777215u; times[n%4]=a.t;n++;
            base[key]++;if(n>=2)two[suffix&4095]++;
            if(n>=3)three[suffix&262143]++;
            if(n>=4)four[suffix]++;
        }
        for(unsigned mode=0;mode<3;mode++){
            if(prev[mode]) continue;
            TBState *s=profiles+mode;
            // Infer which rule can fire without touching the production state.
            unsigned width=mode==2?4:3;
            if(a.down && ((mode==1 && s->held) || (mode==0 && s->held>=3))){
                unsigned close=1;bool near=false;
                for(unsigned k=0;k<128;k++) {
                    uint64_t when=s->keys[k].since;
                    if(k==a.key || !when || a.t<when || a.t-when>75)continue;
                    if(a.t-when<=16 && tb_near(a.key,k,6)) near=true;
                    if(a.t-when<=(mode?75u:55u) && tb_near(a.key,k,10))close++;
                }
                if(mode==1 && near)width=2;
                else if(close<3)width=4;
            }
            if(tb_key(s,a.key,a.down,false,0,a.t)!=TB_TRIPPED)continue;
            prev[mode]=1;
            if(nHits>=MAX_HITS || n<width)return -3;
            unsigned after=0,bs=0,tie=0;
            for(unsigned r=1;r<width;r++)tie|=times[(n-r)%4]==times[(n-r-1)%4];
            for(size_t k=j+1;k<e && es[k].t-a.t<=1000;k++)if(es[k].down){
                after++;
                if(es[k].key==51 || es[k].key==117)bs=1;
            }
            unsigned word=suffix&((1u<<(6*width))-1);
            hits[nHits++]=(Hit){mode,key,word,width,(unsigned)(a.t-times[(n-width)%4]),after,bs,tie,0};
        }
    }
    stable2+=ok2;stable3+=ok3;stableboth+=ok2&&ok3;stablecombo+=ok2||ok3||prev[2];strict3+=ok3||prev[2];oldAny+=ok2||ok3||prev[0];
    hold2+=hh2;hold3+=hh3;dual+=hh2&&hh3;combined+=hh2||hh3||prev[2];senN++;
    return 0;
}
void dump(void){
    printf("hold2,hold3,both,union_conservative_hold,sentences,stable2,stable3,stableboth,stablecombo,strict3,oldAny\n%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",hold2,hold3,dual,combined,senN,stable2,stable3,stableboth,stablecombo,strict3,oldAny);
    printf("key,presses\n");
    for(unsigned i=0;i<64;i++)printf("%u,%u\n",i,base[i]);
    printf("mode,key,sequence,nkeys,span_ms,following_1s,backspace_1s,tied,occurrences\n");
    for(unsigned i=0;i<nHits;i++){
        Hit h=hits[i];unsigned occ=h.w==2?two[h.order]:h.w==3?three[h.order]:four[h.order];
        printf("%u,%u,%u,%u,%u,%u,%u,%u,%u\n",h.m,h.key,h.order,h.w,h.dt,h.after,h.correct,h.tie,occ);
    }
    printf("active_keys,reason,new_keys_before_release,same_keys_before_release\n");
    for(unsigned i=0;i<nStill;i++)printf("%llu,%u,%u,%u\n",(unsigned long long)still[i].mask,still[i].reason,still[i].extra,still[i].repeat);
    fflush(stdout);
}
