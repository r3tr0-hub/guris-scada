#ifndef VJ_AUTO_READBACK_H
#define VJ_AUTO_READBACK_H
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "auto_job.h"

/* Two pinned serializations of the same reviewed AUTO design. NEVER use the
   device representation to approve a local upload. No XML nodes are skipped.
   In the captured KP4 serialization the UTF-16LE LastDownloaded value starts
   at byte 572. Its delimiters, location, decimal point, ClStVersionInfo, every
   field binding and all other bytes are pinned by the normalized digest. */
enum { VJ_AUTO_BYTES=12812, VJ_KP4_BYTES=12086, VJ_DATE_AT=572, VJ_DATE_CHARS=12 };
#define VJ_KP4_SHA "9c9933e5e908e9cfabd499ec0fcda06a99658fcad5835e87ea2787a26f871f07"

static inline bool auto_length(size_t n) {
    return n==VJ_AUTO_BYTES || n==VJ_KP4_BYTES;
}

/* Operates on a private scratch buffer only. A digest check is mandatory even
   if size and encoding match. The local CIFF and received file stay intact. */
static inline const char *auto_digest_target(unsigned char *bytes,size_t n) {
    if (!bytes || !auto_length(n) || bytes[0]!=0xff || bytes[1]!=0xfe) return NULL;
    if (n==VJ_AUTO_BYTES) return VJ_AUTO_HASH;
    _Static_assert(VJ_DATE_AT+2*VJ_DATE_CHARS<=VJ_KP4_BYTES,"timestamp bounds");
    unsigned char *date=bytes+VJ_DATE_AT;
    for (size_t i=0;i<VJ_DATE_CHARS;++i) {
        unsigned char c=date[2*i];
        if (date[2*i+1] || (i==5 ? c!='.' : (c<'0'||c>'9'))) return NULL;
    }
    for (size_t i=0;i<VJ_DATE_CHARS;++i) if (i!=5) date[2*i]='0';
    return VJ_KP4_SHA;
}
#endif
