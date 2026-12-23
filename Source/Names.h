#pragma once
#import <Foundation/Foundation.h>
#import <CommonCrypto/CommonDigest.h>

// Persist labels only. Never use an alias or a model match to seize a device.
static NSString *nameKey(NSArray *parts){
    NSData *data=[NSJSONSerialization dataWithJSONObject:parts options:0 error:nil];
    unsigned char hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes,(CC_LONG)data.length,hash);
    NSMutableString *out=[NSMutableString stringWithString:@"TibaoAlias1."];
    for(unsigned i=0;i<sizeof hash;i++)[out appendFormat:@"%02x",hash[i]];
    return out;
}
static NSDictionary *nameScopes(BOOL internal,NSString *product,NSString *transport,
                                int vendor,int model,id rawSerial,id location){
    if(internal)return @{@"内置":nameKey(@[@"internal"])};
    NSArray *base=@[product,transport,@(vendor),@(model)];
    NSString *serial=[rawSerial isKindOfClass:NSString.class]?
        [rawSerial stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]:@"";
    if([serial stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"0 :-"]].length &&
       ![@[@"unknown",@"none",@"n/a",@"default"] containsObject:serial.lowercaseString])
        return @{@"设备":nameKey([base arrayByAddingObjectsFromArray:@[@"serial",serial]])};
    NSMutableDictionary *out=[@{@"型号":nameKey(base)} mutableCopy];
    if([transport isEqual:@"USB"] && [location isKindOfClass:NSNumber.class] && [location unsignedIntValue])
        out[@"接口"]=nameKey([base arrayByAddingObjectsFromArray:@[@"port",location]]);
    return out;
}
static NSString *activeScope(NSDictionary *scopes,NSUserDefaults *prefs){
    if(scopes[@"内置"])return @"内置";
    if(scopes[@"设备"])return @"设备";
    if(scopes[@"接口"] && [prefs stringForKey:scopes[@"接口"]].length)return @"接口";
    return @"型号";
}
static void saveAlias(NSUserDefaults *prefs,NSString *key,NSString *text){
    NSString *clean=[text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if(clean.length)[prefs setObject:clean forKey:key];
    else [prefs removeObjectForKey:key];
}
