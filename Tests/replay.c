// Replay paired browser keycodes and millisecond timestamps from Aalto 136M.
// No keyboard APIs, no event injection, no output of text or individual timings.
#include "../Source/Guard.h"
#include <stdlib.h>
#include <limits.h>
static TBWhitelist replayList;
void set_ignored(unsigned code){tb_choose(&replayList,code,true);}
typedef struct { uint64_t t; unsigned sec, ordinal, key, down; } Event;
static int cmp(const void *pa, const void *pb){
    const Event *a=pa,*b=pb;
    if(a->sec!=b->sec) return a->sec<b->sec?-1:1;
    if(a->t!=b->t) return a->t<b->t?-1:1;
    if(a->down!=b->down) return a->down?1:-1;
    return (a->ordinal>b->ordinal)-(a->ordinal<b->ordinal);
}
static int mac(unsigned k) {
    static const int alpha[]={0,11,8,2,14,3,5,4,34,38,40,37,46,45,31,35,12,15,1,17,32,9,13,7,16,6};
    static const int nums[]={29,18,19,20,21,23,22,26,28,25};
    if(k>=65 && k<=90) return alpha[k-65];
    if(k>=48 && k<=57) return nums[k-48];
    switch(k){
        case 8:return 51;case 9:return 48;case 13:return 36;case 27:return 53;
        case 32:return 49;case 33:return 116;case 34:return 121;case 35:return 119;
        case 36:return 115;case 37:return 123;case 38:return 126;case 39:return 124;
        case 40:return 125;case 46:return 117;
        case 59:case 186:return 41;case 61:case 187:return 24;
        case 188:return 43;case 173:case 189:return 27;case 190:return 47;
        case 191:return 44;case 192:return 50;case 219:return 33;
        case 220:return 42;case 221:return 30;case 222:return 39;
        case 16:case 17:case 18:case 20:case 91:case 92:case 93:case 224:return -2;
        default:return -1;
    }
}
static uint64_t num(const char *p, const char *end){
    uint64_t v=0;
    if(p>=end) return UINT64_MAX;
    for(;p<end;p++){
        if(*p<'0'||*p>'9'||v>UINT64_MAX/10-10)return UINT64_MAX;
        v=v*10+(unsigned)(*p-'0');
    }
    return v;
}
#ifdef AUDIT
#include "detail.h"
#endif
// Run the app's unmodified state machine once per sentence, stopping on its first trip.
// Output columns are named in replay.py. Browser modifier keys are excluded.
int replay(const char *data, size_t len, uint64_t *out) {
    if(len>100000000) return -1;
    size_t cap=0,n=0;
    Event *es=NULL;
    const char *end=data+len, *line=memchr(data,'\n',len);
    if(!line) return -1;
    line++;
    while(line<end){
        const char *nl=memchr(line,'\n',end-line);if(!nl)nl=end;
        const char *stop=nl; if(stop>line && stop[-1]=='\r')stop--;
        const char *f[10]={line}; unsigned c=1;
        for(const char *p=line;p<stop && c<10;++p) if(*p=='\t') f[c++]=p+1;
        line=nl==end?nl:nl+1;
        if(stop==f[0])continue;
        out[0]++;
        if(c!=9){out[4]++;continue;}
        uint64_t sec=num(f[1],f[2]-1), key=num(f[8],stop);
        if(key>UINT_MAX||sec>=UINT_MAX){out[4]++;continue;}
        int code=mac((unsigned)key);
        if(code<0){out[code==-2?2:3]++;continue;}
        uint64_t d=num(f[5],f[6]-1),u=num(f[6],f[7]-1);
        if(!d||u==UINT64_MAX||d>=u){out[4]++;continue;}
        out[1]++;
        if(n+2>cap) {
            cap=cap?cap*2:2048;
            void *tmp=realloc(es,sizeof(Event)*cap);
            if(!tmp){free(es);return -2;}es=tmp;
        }
        es[n]=(Event){d,(unsigned)sec,(unsigned)n,(unsigned)code,1}; n++;
        es[n]=(Event){u,(unsigned)sec,(unsigned)n,(unsigned)code,0}; n++;
    }
    if(n) qsort(es,n,sizeof(Event),cmp);
    size_t b=0;
    while(b<n){
        size_t e=b+1;
        while(e<n && es[e].sec==es[b].sec)e++;
        out[5]++;
#ifdef AUDIT
        if(details(es,b,e)){free(es);return -3;}
#else
        for(unsigned mode=0;mode<3;mode++){
            TBState s={0};s.ignore=replayList;s.sensitive=mode==1;s.conservative=mode==2;
            for(size_t j=b;j<e;j++){
                Event ev=es[j];
                if(tb_key(&s,ev.key,ev.down,false,0,ev.t)==TB_TRIPPED){
                    out[6+mode]++;break;
                }
            }
        }
#endif
        b=e;
    }
    free(es);return 0;
}
