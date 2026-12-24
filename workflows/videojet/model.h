/* Shared by the x86 STA bridge and by the portable, no-hardware tests.
   No implicit writes. BatchCount and the DataFile cursor are different values. */
#ifndef VIDEOJET_MODEL_H
#define VIDEOJET_MODEL_H
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#define VJ_HASH "dda7d181266958ec48fa7dedef890c01e85036be8a30b43f86af0dda3d611aed"

typedef struct {
    char name[256], fault[384], selected[48];
    uint32_t flags, batch, total;
    int fault_type;
    bool has_state, has_job, has_counts;
} VjInfo;

typedef struct {
    char job[256];
    int product, supplier, count, state, status, progress, exhausted;
    bool file, has_counter;
    unsigned seen;
} VjParams;

static void reset_params(VjParams *p) {
    memset(p, 0, sizeof *p);
    p->product = p->supplier = p->count = p->state = p->status = p->progress = p->exhausted = -1;
}

static int decimal(const char *s) {
    if (!s || !*s || strlen(s)>9) return -1;
    int n = 0;
    for (; *s; ++s) {
        if (*s<'0' || *s>'9') return -1;
        n = n*10+(*s-'0');
    }
    return n;
}

/* Paths are relative to the Params root. Only live UserFields count.
   Imaging/Preview and saved CIFF CalcData must never be treated as live. */
static bool param(VjParams *p, const char *path, const char *value) {
    static const char *keys[] = {
        "Imaging/Job", "Imaging/UserFields/2-1/Value", "Imaging/UserFields/4-1/Value",
        "Imaging/CLARiTY Data File/Count", "Imaging/CLARiTY Data File/State",
        "Imaging/CLARiTY Data File/Status", "Imaging/CLARiTY Data File/Progress",
        "Imaging/CLARiTY Data File/Exhausted", "Imaging/CLARiTY Data File/Load",
        "Imaging/UserFields/5-1-1/Type"
    };
    for (unsigned i=0; i<sizeof keys/sizeof *keys; ++i) {
        if (strcmp(path,keys[i])) continue;
        if ((p->seen & (1u<<i)) != 0) return false;
        p->seen |= 1u<<i;
        int n=decimal(value);
        switch (i) {
            case 0:
                if (strlen(value)>=sizeof p->job) return false;
                strcpy(p->job,value); break;
            case 1: p->product=strlen(value)==2?n:-1; break;
            case 2: p->supplier=strlen(value)==2?n:-1; break;
            case 3: p->count=n; break;
            case 4: p->state=n; break;
            case 5: p->status=n; break;
            case 6: p->progress=n; break;
            case 7: p->exhausted=n; break;
            case 8: {
                const char *end=value;
                for (const char *v=value; *v; ++v) if (*v=='/' || *v=='\\') end=v+1;
                p->file=strcmp(end,"CLARiTY Data File.txt")==0;
                break;
            }
            case 9: p->has_counter=n==5; break;
        }
        break;
    }
    return true;
}

static bool data_loaded(const VjParams *p) {
    return p->file && p->state==1 && p->status==2 && p->progress==100 &&
        p->exhausted==0 && p->count>=0 && p->count<=100000;
}
static bool ready(const VjInfo *i, const VjParams *p) {
    return i->has_state && i->has_job && i->has_counts && i->selected[0] &&
        (i->flags&0x4f)==2 && !i->fault_type && !*i->fault &&
        *i->name && !strcmp(i->name,p->job) && p->has_counter &&
        p->product>=11 && p->product<=15 && p->supplier==16 && data_loaded(p);
}
static bool changing_format(const VjInfo *i,const VjParams *p,int product) {
    return i->has_job && *i->name && *i->selected && !strcmp(i->name,p->job) &&
        p->has_counter && p->supplier==16 && p->product>=11 && p->product<=15 &&
        product>=11 && product<=15 && product!=p->product && data_loaded(p);
}
static bool same_selection(const VjInfo *a,const VjInfo *b) {
    return a->has_job && b->has_job && !strcmp(a->name,b->name) &&
        !strcmp(a->selected,b->selected);
}
static bool stationary(const VjInfo *a, const VjInfo *b) {
    /* A stopped printer can be online. Flags alone can miss prints between cycles. */
    return same_selection(a,b) && a->has_state && b->has_state && a->has_counts && b->has_counts &&
        !a->fault_type && !b->fault_type && !*a->fault && !*b->fault &&
        !((a->flags|b->flags)&0x7d) && a->batch==b->batch && a->total==b->total;
}
static bool valid_job(const char *job) {
    size_t n=strlen(job);
    if (!n || n>60) return false;
    return strspn(job,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==n;
}
static bool make_selection(char *dst,size_t cap,const char *job,const char *product) {
    if (!valid_job(job) || strlen(product)!=2 || decimal(product)<11 || decimal(product)>15) return false;
    /* IZBC2MasterSession.SelectJob's cMax is bytes, not a count of fields.
       Pass only the two variable-text fields, never change the counter. */
    int n=snprintf(dst,cap,"<ImageData ReferenceCiff=\"%s\"><Field Name=\"2\">%s</Field>"
        "<Field Name=\"4\">16</Field></ImageData>",job,product);
    return n>0 && (size_t)n<cap;
}
#endif
