#import <Cocoa/Cocoa.h>
#import "../Source/Desk.h"
#include <assert.h>
int main(){@autoreleasepool{
    unsigned a=0,b=0;
    assert(!deskChord(&a,224,true) && !deskChord(&a,226,true));
    assert(!deskChord(&b,41,true) && !deskChord(&a,4,true));
    assert(!deskChord(&a,224,false) && !deskChord(&a,41,true));
    assert(deskChord(&a,224,true));
    assert(!deskChord(&a,41,false));
    TBDevice mac={"Apple Internal Keyboard / Trackpad","FIFO",0,1,true,false};
    assert(tb_device_role(mac)==TB_INTERNAL);
    mac.vendor=-1;assert(tb_device_role(mac)==TB_INTERNAL);
    mac.pointer=true; assert(tb_device_role(mac)==TB_OTHER);
    mac.pointer=false; mac.builtin=-1;assert(tb_device_role(mac)==TB_OTHER);
    NSDictionary *devices=deskList();
    printf("Detected %lu eligible keyboard interfaces\n",(unsigned long)devices.count);
    selection=[NSMutableSet setWithObject:@0];
    assert(deskStart()!=nil && !deskEngaged() && !deskManager);
    assert(deskStop() && !rescue && !deskUntil);
    puts("Device discovery, stale selection and independent escape keys passed");
}}
