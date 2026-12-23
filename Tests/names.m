#import "../Source/Names.h"
#include <assert.h>
int main(int argc,const char **argv){@autoreleasepool{
    assert(argc==3);
    NSString *suite=@(argv[1]);
    NSUserDefaults *p=[[NSUserDefaults alloc] initWithSuiteName:suite];
    NSDictionary *home=nameScopes(NO,@"Example Keyboard",@"USB",1234,5678,nil,@1);
    NSDictionary *work=nameScopes(NO,@"Example Keyboard",@"USB",1234,5678,@"0000",@2);
    NSDictionary *a=nameScopes(NO,@"K",@"USB",1,1,@"SN1",@1);
    NSDictionary *b=nameScopes(NO,@"K",@"USB",1,1,@"SN1",@2);
    NSDictionary *c=nameScopes(NO,@"K",@"USB",1,1,@"SN2",@1);
    assert([a isEqual:b] && ![a isEqual:c]);
    assert([home[@"型号"] isEqual:work[@"型号"]] && ![home[@"接口"] isEqual:work[@"接口"]]);
    if([@(argv[2]) isEqual:@"save"]){
        saveAlias(p,home[@"型号"],@" 外接键盘 ");
        saveAlias(p,home[@"接口"],@"端口甲");
        saveAlias(p,work[@"接口"],@"端口乙");
        saveAlias(p,a[@"设备"],@"个人");
        [p synchronize];
    }else{
        assert([[p stringForKey:home[activeScope(home,p)]] isEqual:@"端口甲"]);
        assert([[p stringForKey:work[activeScope(work,p)]] isEqual:@"端口乙"]);
        assert([[p stringForKey:b[activeScope(b,p)]] isEqual:@"个人"]);
        assert(![p stringForKey:c[@"设备"]]);
        saveAlias(p,home[@"接口"],@"  ");
        assert([[p stringForKey:home[activeScope(home,p)]] isEqual:@"外接键盘"]);
        [p removePersistentDomainForName:suite];
        puts("Restart, port override, model fallback, serial identity and clearing passed");
    }
}}
