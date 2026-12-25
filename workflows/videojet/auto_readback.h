#ifndef VJ_AUTO_READBACK_H
#define VJ_AUTO_READBACK_H
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "auto_job.h"

/* For readback ONLY. An upload must still pass the original full-file pin.
   The bytes from </Header> through EOF are pinned verbatim in each of the
   two reviewed serializations (CLARiSOFT and KP4). The XML preamble, header,
   device profile, metadata tags and their order are checked separately.
   No XML search, unbounded strings or hard-coded offsets in the response. */
#define VJ_NATIVE_BODY_SHA "34ac5e2d8919f4bd11e639074cf8974a92fbf1ff53a62850f8d49afeeb8f2aa4"
#define VJ_KP4_BODY_SHA    "b0435194bfd02dd4361104f49e47b0142e37ce9ee9167b3409ca296fa32fc23d"
enum { VJ_AUTO_MAX=65536 };
typedef struct {
    size_t body_at, version_chars, date_chars;
} AutoHeader;

static inline bool auto_prefix(const unsigned char *b,size_t n,size_t *at,const char *s) {
    size_t i=*at;
    while (*s) {
        if (i>=n || n-i<2 || b[i]!=(unsigned char)*s++ || b[i+1]) return false;
        i+=2;
    }
    *at=i;
    return true;
}
static inline bool auto_digit(const unsigned char *b,size_t n,size_t i) {
    return i<n && n-i>=2 && b[i]>='0' && b[i]<='9' && !b[i+1];
}
static inline bool auto_header(const unsigned char *b,size_t n,AutoHeader *out) {
    if (!out) return false;
    *out=(AutoHeader){0};
    if (!b || n<2 || n>VJ_AUTO_MAX || (n&1) || b[0]!=0xff || b[1]!=0xfe) return false;
    size_t i=2;
    if (!auto_prefix(b,n,&i,"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
           "<ImageDesign Version=\"23\" xml:space=\"default\">"
           "<Header DesignedFor=\"DataFlex 6330(53mm) - Intermittent\"><ClStVersionInfo>"))
        return false;
    size_t start=i;
    if (!auto_prefix(b,n,&i,"PyOA!LMe37jF5gGD_OEeQJPAIR3Et2HVCOk4RKDB93Hl9AjBVgIOzL2x64vRUW"))
        return false;
    while (i<n && b[i]!='<') {
        unsigned char c=b[i];
        if (i-start>=2048 || b[i+1] ||
            !((c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='!' || c=='_'))
            return false;
        i+=2;
    }
    out->version_chars=(i-start)/2;
    if (out->version_chars<90 || !auto_prefix(b,n,&i,"</ClStVersionInfo>")) return false;
    if (auto_prefix(b,n,&i,"<LastDownloaded>")) {
        start=i;
        for (int j=0;j<5;++j) {
            if (!auto_digit(b,n,i)) return false;
            i+=2;
        }
        if (auto_prefix(b,n,&i,".")) {
            size_t fraction=i;
            while (auto_digit(b,n,i) && i-fraction<18) i+=2;
            if (i==fraction) return false;
        }
        out->date_chars=(i-start)/2;
        if (!auto_prefix(b,n,&i,"</LastDownloaded>")) return false;
    }
    size_t at=i;
    if (!auto_prefix(b,n,&i,"</Header><SubImage")) return false;
    out->body_at=at;
    return true;
}
static inline bool auto_body_match(const char *hex) {
    return hex && (!strcmp(hex,VJ_NATIVE_BODY_SHA) || !strcmp(hex,VJ_KP4_BODY_SHA));
}
#endif
