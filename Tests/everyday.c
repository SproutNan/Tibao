#include "../Source/DevicePolicy.h"
#include "../Source/Observe.h"
#include "../Source/Hold.h"
#include <assert.h>
#include <stdio.h>
static bool downExceptJ(unsigned key){return key!=38;}
static bool allDown(unsigned key){(void)key;return true;}
static void devices(void) {
    TBDevice internal={"Apple Internal Keyboard / Trackpad","SPI",1452,1,true,false};
    TBDevice appleusb={"Magic Keyboard","USB",1452,0,true,false};
    TBDevice bluetooth={"Keyboard K380","Bluetooth Low Energy",1133,-1,true,false};
    TBDevice combined=internal;combined.pointer=true;
    TBDevice phantom={"Karabiner VirtualHIDKeyboard","USB",1452,0,true,false};
    TBDevice unknown=internal;unknown.transport="USB";unknown.builtin=-1;
    TBRole a[]={tb_device_role(appleusb),tb_device_role(internal),tb_device_role(bluetooth)};
    assert(a[0]==TB_EXTERNAL && a[1]==TB_INTERNAL && a[2]==TB_EXTERNAL);
    assert(tb_select(a,3)==1 && tb_select(a,1)==-1 && tb_select(a+1,1)==-3);
    a[2]=TB_INTERNAL;assert(tb_select(a,3)==-2);
    assert(tb_device_role(phantom)==TB_OTHER && tb_device_role(combined)==TB_OTHER);
    assert(tb_device_role(unknown)==TB_OTHER);
    unknown.builtin=1;assert(tb_device_role(unknown)==TB_INTERNAL);
    internal.vendor=123;assert(tb_device_role(internal)==TB_OTHER);
    for(unsigned n=0;n<4096;n++){
        unsigned x=n,ni=0,ne=0;TBRole roles[6];
        for(int j=0;j<6;j++){roles[j]=(TBRole)(x%3);x/=3;ni+=roles[j]==TB_INTERNAL;ne+=roles[j]==TB_EXTERNAL;}
        int chosen=tb_select(roles,6);
        assert((chosen>=0)==(ni==1&&ne>0));
        if(chosen>=0)assert(roles[chosen]==TB_INTERNAL);
    }
}
static void sustained(void){
    TBHold h={0};
    tb_hold_event(&h,38,true,false,0,1000); // J
    tb_hold_event(&h,40,true,false,0,1350); // K
    tb_hold_event(&h,37,true,false,0,1700); // L
    assert(!tb_hold_poll(&h,2499,0,allDown));
    assert(!tb_hold_poll(&h,2500,0,downExceptJ));
    assert(!tb_hold_poll(&h,2500,TB_CMD,allDown));
    assert(tb_hold_poll(&h,2500,0,allDown)==3);
    assert(!tb_hold_poll(&h,8000,0,allDown));
    tb_hold_arm(&h,allDown);
    assert(h.waitMask && !tb_hold_released(&h,30,NULL));
    assert(!tb_hold_released(&h,40,NULL));
    assert(!tb_hold_released(&h,37,NULL));
    assert(tb_hold_released(&h,255,downExceptJ));
    assert(!h.waitMask && !h.count); // no repeated notification
    tb_hold_clear(&h);
    tb_hold_event(&h,38,true,false,0,1000);
    tb_hold_event(&h,40,true,false,0,1300);
    tb_hold_event(&h,40,true,true,0,2800); // auto-repeat does not restart the clock
    assert(!tb_hold_poll(&h,2899,0,NULL) && tb_hold_poll(&h,2900,0,NULL)==2);
    tb_hold_arm(&h,allDown);
    assert(!tb_hold_released(&h,38,NULL) && tb_hold_released(&h,40,NULL));
    tb_hold_event(&h,40,false,false,0,2980);
    assert(!tb_hold_poll(&h,5000,0,NULL));
    tb_hold_clear(&h);
    tb_hold_event(&h,38,true,false,0,1000);tb_hold_event(&h,40,true,false,0,1050);
    tb_hold_event(&h,3,true,false,0,2600);tb_hold_event(&h,3,false,false,0,2650);
    assert(!tb_hold_poll(&h,2850,0,NULL));
    assert(tb_hold_poll(&h,4250,0,NULL)==2);
    tb_hold_clear(&h);
    unsigned move[]={13,0,1,2,49,123,124,125,126};
    for(unsigned i=0;i<9;i++)tb_hold_event(&h,move[i],true,false,0,1000+i*200);
    assert(!tb_hold_poll(&h,12000,0,NULL));
    tb_hold_clear(&h);
    for(unsigned i=0;i<4;i++)tb_hold_event(&h,i,true,false,TB_SHIFT,2000);
    assert(!tb_hold_poll(&h,10000,0,NULL));
    tb_hold_clear(&h);
    tb_hold_event(&h,51,true,false,0,1000);
    for(unsigned i=0;i<1000;i++)tb_hold_event(&h,51,true,true,0,2000+i*30);
    assert(!tb_hold_poll(&h,33000,0,NULL));
    tb_hold_event(&h,0,true,false,0,34000);
    assert(!tb_hold_poll(&h,38000,0,NULL)); // distant pair
}
static void shortcuts(void){
    // These are artificial key patterns, not observations of real users.
    static const unsigned bindings[][2]={
        {20,9},{21,9},{23,9},{20,11},{21,11},{8,8},{9,8},{7,8},{6,8},{6,9},
        {0,8},{1,8},{3,8},{35,8},{35,9},{13,8},{12,8},{49,8},{48,8},{48,9},
        {49,2},{8,2},{2,2},{124,4},{123,9},{36,8},{9,13},{5,2},{41,8},{17,8}};
    unsigned n=0;
    for(unsigned mode=0;mode<3;mode++)for(unsigned i=0;i<30;i++)for(unsigned t=0;t<100;t++){
        unsigned k=bindings[i][0],mods=bindings[i][1],now=6000+t*89;
        TBState s={.sensitive=mode==1,.conservative=mode==2};
        TBHold h={0};tb_hold_event(&h,k,true,false,mods,now);
        assert(tb_key(&s,k,true,false,mods,now)==TB_PASS);
        assert(tb_key(&s,k,true,true,mods,now+510)==TB_PASS);
        assert(!tb_hold_poll(&h,now+3000,mods,NULL));
        assert(tb_key(&s,k,false,false,mods,now+3100)==TB_PASS);n++;
    }
    // Explicit shortcut immediately after 3 ordinary rollover keys.
    TBState s={.conservative=true};
    for(unsigned k=0;k<3;k++)assert(tb_key(&s,k,true,false,0,1000+k)==TB_PASS);
    assert(tb_key(&s,21,true,false,TB_CMD|TB_SHIFT,1020)==TB_PASS);
    assert(s.mode==TB_LIVE);
    assert(tb_key(&s,3,true,false,0,1045)==TB_TRIPPED);
    tb_mode(&s,TB_LIVE,1100);
    assert(tb_key(&s,0,true,true,0,1110)==TB_DROP && tb_key(&s,0,false,false,0,1120)==TB_PASS);
    TBObserve w;tb_watch_begin(&w,1000);
    for(unsigned k=0;k<4;k++)tb_watch_event(&w,k,true,false,0,1100+k);
    assert(w.profiles[0].testHits==1 && w.profiles[1].testHits==1 && w.profiles[2].testHits==2);
    tb_watch_reset_keys(&w,5000);assert(!w.profiles[0].held && w.profiles[0].testHits==1);
    printf("30 synthetic shortcut patterns x 3 profiles x 100 start times, %u passed.\n",n);
}
int main(void){devices();sustained();shortcuts();puts("Device selection, long holds, fresh release and observation checks passed.");}
