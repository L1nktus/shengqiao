#include "bluetooth_name.h"
#include <string.h>

static char name[BLUETOOTH_NAME_MAX_BYTES+1]=BLUETOOTH_NAME_DEFAULT;
static char json[2*BLUETOOTH_NAME_MAX_BYTES+3];

int bluetooth_name_set(const char *value) {
    // BTstack expands this token into the controller address in GAP/EIR.
    if (!value || strstr(value,"00:00:00:00:00:00")) return -1;
    size_t length=strlen(value);
    if (!length || length>BLUETOOTH_NAME_MAX_BYTES) return -1;
    const unsigned char *bytes=(const unsigned char *)value;
    for (size_t i=0;i<length;) {
        unsigned code=bytes[i++],remaining=0,minimum=0;
        if (code<0x80) {
            if (code<0x20 || code==0x7f) return -1;
            continue;
        }
        if (code>=0xc2 && code<=0xdf) {code&=0x1f;remaining=1;minimum=0x80;}
        else if (code>=0xe0 && code<=0xef) {code&=0x0f;remaining=2;minimum=0x800;}
        else if (code>=0xf0 && code<=0xf4) {code&=7;remaining=3;minimum=0x10000;}
        else return -1;
        if (i+remaining>length) return -1;
        while (remaining--) {
            unsigned next=bytes[i++];if ((next&0xc0)!=0x80) return -1;
            code=(code<<6)|(next&0x3f);
        }
        if (code<minimum || code>0x10ffff || (code>=0xd800 && code<=0xdfff) ||
            (code>=0x80 && code<=0x9f) || code==0x2028 || code==0x2029) return -1;
    }
    memcpy(name,value,length+1);return 0;
}
const char *bluetooth_name_get(void) {return name;}
const char *bluetooth_name_json(void) {
    size_t out=0;json[out++]='"';
    for (size_t i=0;name[i];i++) {
        if (name[i]=='"' || name[i]=='\\') json[out++]='\\';
        json[out++]=name[i];
    }
    json[out++]='"';json[out]=0;return json;
}
