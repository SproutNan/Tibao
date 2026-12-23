#pragma once
#include <stdbool.h>
#include <stdint.h>
// USB HID keyboard page: left Control, left Alt/Option, Escape.
static inline unsigned deskBit(unsigned usage) {
    return usage==224?1:usage==226?2:usage==41?4:0;
}
static inline bool deskChord(unsigned *mask,unsigned usage,bool down) {
    unsigned bit=deskBit(usage);
    if(down)*mask|=bit; else *mask&=~bit;
    return *mask==7;
}
