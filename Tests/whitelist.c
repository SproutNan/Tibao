// C-only tests. No keyboard access, user defaults or OS interaction.
#include "../Source/Observe.h"
#include "../Source/Hold.h"
#include "../Source/KeyMap.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#define DOWN(k,t) tb_key(&s,(k),true,false,0,(t))
#define UP(k,t) tb_key(&s,(k),false,false,0,(t))
#define AUTO(k,t) tb_key(&s,(k),true,true,0,(t))
static void settings(void){
    TBWhitelist d=tb_load_list(NULL,0),zero={0};
    assert(tb_choice_count(&d)==1 && tb_ignored(&d,51) && !tb_ignored(&d,117));
    TBWhitelist loaded=tb_load_list(zero.bits,sizeof zero);
    assert(tb_choice_count(&loaded)==0);
    loaded=tb_load_list(zero.bits,sizeof zero-1);
    assert(tb_ignored(&loaded,51));
    TBWhitelist all={0};
    tb_choose(&all,256,true);assert(!tb_ignored(&all,256));
    for (unsigned r=0;r<sizeof(tb_rows)/sizeof(*tb_rows);r++){
        const TBPickRow *row=tb_rows+r;
        assert(row->page<5 && row->row<4 && row->count<=row->columns);
        for(unsigned i=0;i<row->count;i++) {
            unsigned k=row->keys[i].code;
            assert(k<256 && !tb_ignored(&all,k) && row->keys[i].name[0]);
            tb_choose(&all,k,true);
            TBWhitelist saved=tb_load_list(all.bits,sizeof all.bits);
            assert(tb_ignored(&saved,k));
            TBState s={.limitRepeat=true,.sensitive=true,.confirm=true,.ignore=saved};
            assert(DOWN(k,6000)==TB_PASS && s.held==0 && !s.keys[k].since);
            assert(AUTO(k,7000)==TB_PASS && UP(k,7020)==TB_PASS && !s.held);
        }
    }
    for(unsigned k=0;k<52;k++)assert(tb_ignored(&all,k));
    printf("%u unique configurable keys, empty/default and custom persistence passed.\n",tb_choice_count(&all));
}
static void fast(void) {
    for(unsigned m=0;m<3;m++){
        unsigned n=2+m;
        for(unsigned skip=0;skip<n;skip++){
            TBState s={.conservative=m==2,.sensitive=m==0};
            TBWhitelist list={0};tb_choose(&list,skip,true);tb_apply_list(&s,list);
            for(unsigned k=0;k<n;k++)assert(DOWN(k,1000+k)==TB_PASS);
            assert(!tb_locked(&s) && s.held==n-1);
            for(unsigned k=0;k<n;k++)assert(UP(k,1300+k)==TB_PASS);
            assert(!s.held);
            tb_apply_list(&s,(TBWhitelist){0});
            for(unsigned k=0;k<n;k++)assert(DOWN(k,2000+k)==(k==n-1?TB_TRIPPED:TB_PASS));
        }
    }
    TBState s={.sensitive=true,.ignore=tb_default_list()};
    assert(DOWN(24,100)==TB_PASS && DOWN(51,102)==TB_PASS);
    assert(DOWN(27,105)==TB_TRIPPED); // excluded key cannot suppress a real pair
    assert(AUTO(51,400)==TB_DROP && UP(51,410)==TB_PASS);
}
static void repeat_and_lock(void){
    TBState s={.ignore=tb_default_list(),.limitRepeat=true,.confirm=true};
    assert(DOWN(51,9000)==TB_PASS);
    for(unsigned i=0;i<1000;i++)assert(AUTO(51,9400+20*i)==TB_PASS);
    assert(UP(51,30300)==TB_PASS);
    assert(DOWN(117,40000)==TB_PASS && AUTO(117,41000)==TB_REPEAT_STOP);
    TBWhitelist list=s.ignore;tb_choose(&list,117,true);tb_apply_list(&s,list);
    assert(!s.held && AUTO(117,41200)==TB_PASS && UP(117,41220)==TB_PASS);
    tb_apply_list(&s,(TBWhitelist){0});
    assert(DOWN(51,49000)==TB_PASS && AUTO(51,49500)==TB_REPEAT_STOP && UP(51,49600)==TB_PASS);
    tb_choose(&list,12,true);tb_apply_list(&s,list);
    assert(tb_key(&s,12,true,false,TB_CMD,56000)==TB_PASS && UP(12,56100)==TB_PASS);
    assert(tb_key(&s,13,true,false,TB_CMD,62000)==TB_CONFIRM && UP(13,62100)==TB_DROP);
    TBMode modes[]={TB_PAW,TB_MANUAL,TB_IDLE,TB_TEST};
    for(unsigned m=0;m<4;m++){
        tb_mode(&s,modes[m],65000);
        assert(DOWN(51,65100)==TB_DROP && AUTO(51,65500)==TB_DROP);
        if(modes[m]==TB_TEST)assert(!s.testHits && !s.testPresses && s.testIgnored==1);
        tb_mode(&s,TB_LIVE,66000);
        assert(AUTO(51,66700)==TB_DROP && UP(51,66800)==TB_DROP);
        assert(DOWN(51,66810)==TB_PASS && UP(51,66820)==TB_PASS);
    }
}
static void hold_and_watch(void){
    TBWhitelist list=tb_default_list();
    TBHold h={0};
    tb_hold_input(&h,&list,38,true,false,0,100);
    tb_hold_input(&h,&list,40,true,false,0,400);
    tb_hold_input(&h,&list,51,true,false,0,700);
    assert(h.count==2 && tb_hold_reason(&h,1500,0,NULL)==0);
    tb_hold_input(&h,&list,51,false,false,0,1998);
    assert(h.changed==400 && tb_hold_reason(&h,2000,0,NULL)==2);
    tb_hold_input(&h,&list,37,true,false,0,2100);
    tb_hold_input(&h,&list,51,true,false,0,2860);
    assert(tb_hold_reason(&h,2900,0,NULL)==3);
    tb_choose(&list,37,true);tb_hold_apply_list(&h,&list,2920);
    assert(h.count==2 && !tb_hold_reason(&h,2930,0,NULL));
    tb_hold_arm(&h,NULL);
    uint64_t armed=h.waitMask;
    tb_choose(&list,38,true);tb_hold_apply_list(&h,&list,3000);
    assert(armed && h.waitMask==armed && !tb_hold_released(&h,40,NULL));
    assert(tb_hold_released(&h,38,NULL));
    TBObserve o;tb_watch_begin(&o,4000);tb_watch_list(&o,list);
    tb_watch_event(&o,51,true,false,0,4010);
    tb_watch_event(&o,51,true,true,0,4020);
    tb_watch_event(&o,24,true,false,0,4021);
    for(unsigned i=0;i<3;i++)
        assert(o.profiles[i].testPresses==1 && o.profiles[i].testIgnored==1 && !o.profiles[i].testHits);
    tb_choose(&list,24,true);tb_watch_list(&o,list);
    for(unsigned i=0;i<3;i++)assert(!o.profiles[i].held);
}
static void stress(void){
    srand(127);
    TBState s={.limitRepeat=true,.confirm=true};
    for(unsigned i=0;i<100000;i++){
        unsigned code=rand()%256;
        bool down=rand()%3!=0;
        if(i%13==0){TBWhitelist l=s.ignore;tb_choose(&l,code,!tb_ignored(&l,code));tb_apply_list(&s,l);}
        if(i%41==0)tb_mode(&s,(TBMode)(rand()%6),1000+i);
        bool block=tb_locked(&s)||s.mode==TB_TEST;
        TBAction a=tb_key(&s,code,down,rand()%5==0,0,1000+i);
        if(down && block)assert(a!=TB_PASS);
        unsigned n=0;
        for(unsigned j=0;j<256;j++){
            TBKey *k=&s.keys[j];
            if(k->omitted)assert(!k->since);
            n+=k->down&&!k->omitted;
        }
        assert(n==s.held);
    }
}
int main(void){
    settings();fast();repeat_and_lock();hold_and_watch();stress();
    puts("Whitelist tests passed: all profiles, 1000 repeats, locks, watch, hold timer and 100000 randomized changes/events.");
}
