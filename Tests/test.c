#include "../Source/Guard.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define PRESS(k,t) tb_key(&s,(k),true,false,0,(t))
#define LIFT(k,t) tb_key(&s,(k),false,false,0,(t))
#define REPEAT(k,t) tb_key(&s,(k),true,true,0,(t))
#define NEW() do{s=(TBState){0};tb_stream_reset(&s,1000);}while(0)
#define OK(x) do{assert(x); checks++;}while (0)
int main(void) {
    TBState s;
    unsigned checks=0;
    NEW();
    OK(PRESS(0,1010)==TB_PASS);
    OK(PRESS(1,1030)==TB_PASS);
    OK(PRESS(2,1055)==TB_TRIPPED);
    OK(s.mode==TB_PAW && s.trips==1);
    OK(REPEAT(0,1200)==TB_DROP);
    OK(LIFT(0,1210)==TB_PASS && LIFT(2,1211)==TB_DROP);
    OK(PRESS(36,1222)==TB_DROP);
    OK(tb_key(&s,12,true,false,TB_CMD,1223)==TB_DROP);
    tb_mode(&s,TB_LIVE,1310);
    OK(REPEAT(36,1400)==TB_DROP && LIFT(36,1410)==TB_DROP);
    OK(PRESS(36,1450)==TB_PASS && LIFT(36,1452)==TB_PASS);
    NEW();
    OK(PRESS(0,1200)==TB_PASS && PRESS(1,1240)==TB_PASS && PRESS(2,1256)==TB_PASS);
    OK(LIFT(2,1257)==TB_PASS && LIFT(1,1258)==TB_PASS && LIFT(0,1259)==TB_PASS);
    OK(PRESS(0,1400)==TB_PASS && PRESS(41,1401)==TB_PASS && PRESS(6,1402)==TB_PASS);
    OK(PRESS(24,1489)==TB_TRIPPED);
    NEW();
    for (unsigned i=0; i<500; i++) {
        unsigned k=i%50; unsigned t=1000+30*i;
        OK(PRESS(k,t)==TB_PASS);
        if (i>0) OK(LIFT((i-1)%50,t+11)==TB_PASS);
    }
    OK(s.trips==0);
    NEW();
    OK(tb_key(&s,1,true,false,TB_CMD|TB_SHIFT,1100)==TB_PASS);
    OK(LIFT(1,1200)==TB_PASS);
    OK(PRESS(51,1300)==TB_PASS);
    for (int i=0;i<100;++i) OK(REPEAT(51,1310+i*10)==TB_PASS);
    OK(LIFT(51,2450)==TB_PASS && !tb_locked(&s));
    NEW();
    s.sensitive=true;
    OK(PRESS(0,1001)==TB_PASS && PRESS(1,1017)==TB_TRIPPED);
    NEW();
    s.sensitive=true;
    OK(PRESS(0,1001)==TB_PASS && PRESS(1,1018)==TB_PASS);
    NEW();
    s.sensitive=true;
    OK(PRESS(0,1001)==TB_PASS && PRESS(37,1002)==TB_PASS);
    NEW();
    OK(PRESS(7,1001)==TB_PASS && PRESS(8,1003)==TB_PASS && PRESS(49,1004)==TB_TRIPPED);
    NEW();
    tb_mode(&s,TB_IDLE,1500);
    OK(PRESS(76,1530)==TB_DROP && LIFT(76,1535)==TB_DROP);
    OK(!tb_shift(&s,true,1540) && !tb_shift(&s,true,1550));
    OK(!tb_shift(&s,false,1560) && !tb_shift(&s,true,1700));
    OK(!tb_shift(&s,false,1710) && !tb_shift(&s,true,2300));
    OK(!tb_shift(&s,false,2310) && !tb_shift(&s,true,2420));
    OK(!tb_shift(&s,false,2500) && tb_shift(&s,true,2600));
    OK(s.mode==TB_LIVE);
    NEW();
    tb_mode(&s,TB_MANUAL,1200);
    for (int i=0;i<256;i++) OK(PRESS(i,1300+i)==TB_DROP && LIFT(i,1300+i)==TB_DROP);
    OK(PRESS(400,2050)==TB_DROP);
    tb_mode(&s,TB_PAUSED,2100);
    for (int i=0;i<256;i++) OK(PRESS(i,2200+i)==TB_PASS && LIFT(i,2200+i)==TB_PASS);
    NEW();
    s.confirm=true;
    OK(PRESS(36,5999)==TB_PASS && LIFT(36,6000)==TB_PASS);
    OK(PRESS(36,11000)==TB_CONFIRM);
    OK(REPEAT(36,11200)==TB_DROP && REPEAT(36,11300)==TB_DROP);
    OK(LIFT(36,11305)==TB_DROP && PRESS(36,11400)==TB_PASS);
    OK(LIFT(36,11410)==TB_PASS);
    OK(tb_key(&s,12,true,false,TB_CMD,17000)==TB_CONFIRM);
    OK(LIFT(12,17100)==TB_DROP);
    OK(tb_key(&s,13,true,false,TB_CMD,17400)==TB_CONFIRM);
    OK(LIFT(13,17500)==TB_DROP);
    OK(tb_key(&s,13,true,false,TB_CMD,19900)==TB_CONFIRM);
    OK(LIFT(13,20000)==TB_DROP);
    OK(tb_key(&s,13,true,false,TB_CMD,20300)==TB_PASS);
    OK(LIFT(13,20400)==TB_PASS);
    OK(PRESS(76,26000)==TB_CONFIRM && LIFT(76,26001)==TB_DROP);
    OK(PRESS(0,26500)==TB_PASS && PRESS(36,26900)==TB_PASS);
    NEW();
    s.confirm=true;
    OK(PRESS(1,7000)==TB_PASS && PRESS(36,7020)==TB_CONFIRM);
    OK(PRESS(31,7030)==TB_PASS && PRESS(3,7040)==TB_TRIPPED);
    NEW();
    tb_mode(&s,TB_TEST,1500);
    OK(s.testEnd==16500 && PRESS(36,1501)==TB_DROP && LIFT(36,1504)==TB_DROP);
    OK(PRESS(0,1601)==TB_DROP && PRESS(1,1604)==TB_DROP && PRESS(2,1620)==TB_TEST_HIT);
    OK(s.mode==TB_TEST && s.testPresses==4 && s.testHits==1 && s.trips==0);
    tb_mode(&s,TB_LIVE,s.testEnd);
    OK(LIFT(0,16501)==TB_DROP && LIFT(1,16502)==TB_DROP && LIFT(2,16503)==TB_DROP);
    OK(PRESS(0,16504)==TB_PASS);
    NEW();
    s.limitRepeat=true;
    OK(PRESS(51,7000)==TB_PASS && REPEAT(51,7300)==TB_REPEAT_STOP);
    OK(REPEAT(51,7500)==TB_DROP && LIFT(51,7600)==TB_PASS);
    OK(PRESS(51,7800)==TB_PASS && REPEAT(51,8300)==TB_PASS);
    OK(LIFT(51,8350)==TB_PASS);
    OK(PRESS(124,14000)==TB_PASS && REPEAT(124,14500)==TB_PASS);
    NEW();
    s.confirm=true; s.limitRepeat=true;
    OK(PRESS(36,6200)==TB_CONFIRM && REPEAT(36,6500)==TB_DROP);
    OK(LIFT(36,6600)==TB_DROP && PRESS(36,6900)==TB_PASS);
    NEW();
    s.confirm=true;
    OK(PRESS(36,7000)==TB_CONFIRM && PRESS(36,7100)==TB_CONFIRM);
    OK(LIFT(36,7200)==TB_DROP && PRESS(36,8040)==TB_PASS);
    // Randomized safety invariant: while locked no ordinary keydown reaches apps.
    NEW();
    srand(17);
    for (unsigned i=0;i<100000;i++) {
        if (i%71==0) tb_mode(&s,(TBMode)(rand()%6),i+1000);
        unsigned code=rand()%300;
        bool force=tb_locked(&s)||s.mode==TB_TEST;
        bool down=(rand()%3)!=0;
        TBAction a=tb_key(&s,code,down,rand()%4==0,rand()%16,i+1000);
        if(force && down) OK(a!=TB_PASS);
    }
    printf("Guard tests passed (%u checks, including 100000 randomized events).\n",checks);
}
