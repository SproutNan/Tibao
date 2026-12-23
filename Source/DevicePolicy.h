#ifndef TIBAO_DEVICE_POLICY_H
#define TIBAO_DEVICE_POLICY_H
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
typedef enum { TB_OTHER, TB_INTERNAL, TB_EXTERNAL } TBRole;
typedef struct {
    const char *product, *transport;
    int vendor, builtin; // -1 = not advertised, 0 = explicitly false, 1 = true
    bool keyboard, pointer;
} TBDevice;

static inline TBRole tb_device_role(TBDevice d) {
    if (!d.keyboard || d.pointer || !d.transport || !d.product || !*d.product) return TB_OTHER;
    bool spi=!strcmp(d.transport,"SPI"), usb=!strcmp(d.transport,"USB");
    bool bluetooth=!strcmp(d.transport,"Bluetooth") ||
                   !strcmp(d.transport,"Bluetooth Low Energy") || !strcmp(d.transport,"BLE");
    bool internalName=strstr(d.product,"Apple Internal Keyboard")!=NULL;
    if (internalName && d.builtin==1 && !strcmp(d.transport,"FIFO") && (d.vendor==-1 || d.vendor==0 || d.vendor==1452)) return TB_INTERNAL;
    // Never seize based on a name, vendor or transport alone. Older USB models
    // must also positively identify themselves as built-in.
    if (d.vendor==0x05ac && internalName && (spi || (usb && d.builtin==1)))
        return TB_INTERNAL;
    if (d.builtin==1 || internalName || (!usb && !bluetooth) ||
        strstr(d.product,"Virtual") || strstr(d.product,"virtual") ||
        strstr(d.product,"Karabiner") || strstr(d.product,"Touch Bar")) return TB_OTHER;
    return TB_EXTERNAL;
}
static inline int tb_select(const TBRole *roles, int n) {
    int index=-1, external=0;
    for (int i=0;i<n;i++){
        if (roles[i]==TB_INTERNAL) { if(index!=-1)return -2; index=i; }
        if (roles[i]==TB_EXTERNAL) external++;
    }
    if(index<0)return -1;
    return external?index:-3;
}
#endif
