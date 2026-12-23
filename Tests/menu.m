#define main tibao_app_main
#import "../Source/Tibao.m"
#undef main
#include <assert.h>
// Build and exercise the AppKit menu without opening a keyboard.
int main(void){@autoreleasepool{
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    Tibao *t=[Tibao new];NSMenu *m=[NSMenu new];m.autoenablesItems=NO;
    [t setValue:m forKey:@"menu"];state.mode=TB_PAUSED;
    [t menuNeedsUpdate:m];
    NSUInteger count=0;
    for(NSMenuItem *row in m.itemArray)if(row.action==@selector(chooseDevice:)){
        [t chooseDevice:row];count++;
    }
    assert(count==selection.count);
    [t menuNeedsUpdate:m];
    for(NSMenuItem *row in m.itemArray){
        if(row.action==@selector(chooseDevice:)){assert(row.state==NSControlStateValueOn);[t chooseDevice:row];}
        if(row.action==@selector(enterDesk:))assert(row.enabled==(count>0));
    }
    assert(selection.count==0);
    [t menuNeedsUpdate:m];
    for(NSMenuItem *row in m.itemArray)if(row.action==@selector(enterDesk:))assert(!row.enabled);
    assert(deskRegister());
    assert(deskStop() && !deskHotKey && !deskHandler);
    puts("Menu multiselect, clear, hotkey registration and cleanup passed");
}}
