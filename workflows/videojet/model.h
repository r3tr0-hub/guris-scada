/* Shared by the x86 STA bridge and by the portable, no-hardware tests.
   No implicit writes. BatchCount and the DataFile cursor are different values. */
#ifndef VIDEOJET_MODEL_H
#define VIDEOJET_MODEL_H
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#ifndef _WIN32
#include <strings.h>
#endif

#define VJ_HASH "dda7d181266958ec48fa7dedef890c01e85036be8a30b43f86af0dda3d611aed"
#define VJ_TEST_JOB "CDEK_code128_AUTO"
#define VJ_TEST_PREFIX "[T"
#define VJ_TEST_FIRST 12345
#define VJ_TEST_LIMIT 10
enum { VJ_PRODLIMIT=1, VJ_LINEUPDATE=0x80, VJ_EXPIRED=0x100 };

/* Reserve the name even if a Windows filesystem or the printer folds case. */
static bool test_job(const char *name) {
#ifdef _WIN32
    return !_stricmp(name,VJ_TEST_JOB) || !_stricmp(name,VJ_TEST_JOB ".ciff");
#else
    return !strcasecmp(name,VJ_TEST_JOB) || !strcasecmp(name,VJ_TEST_JOB ".ciff");
#endif
}

typedef struct {
    char name[256], fault[384], selected[48];
    uint32_t flags, batch, total, job_flags, remaining;
    int fault_type;
    bool has_state, has_job, has_counts, has_allocation;
} VjInfo;

typedef struct {
    char job[256];
    int product, supplier, count, state, status, progress, exhausted, counter_value;
    int queue_empty, queue_full, reset_limit, transmit_mode;
    int allocation_total, allocation_printed, allocation_left;
    bool file, has_counter, has_type, test_prefix, line_select;
    char counter_text[10];
    unsigned seen;
} VjParams;

static void reset_params(VjParams *p) {
    memset(p, 0, sizeof *p);
    p->product = p->supplier = p->count = p->state = p->status = p->progress = p->exhausted = -1;
    p->counter_value=p->queue_empty=p->queue_full=p->reset_limit=-1;
    p->transmit_mode=-1;
    p->allocation_total=p->allocation_printed=p->allocation_left=-1;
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
        "Imaging/UserFields/5-1-1/Type", "Imaging/UserFields/5-1-1/Value",
        "Imaging/Line Selection/EnableLineSelection",
        "Imaging/UpdateQueue/QueueEmpty", "Imaging/UpdateQueue/QueueFull",
        "Imaging/ResetPrintLimitOnStartup", "Imaging/UserFields/1-1/Value",
        "Imaging/TotalPrintAllocation", "Imaging/PrintAllocationPrinted", "Imaging/PrintAllocationRemaining",
        "Imaging/TransmittedField/TriggerMode"
    };
    for (unsigned i=0; i<sizeof keys/sizeof *keys; ++i) {
        if (strcmp(path,keys[i])) continue;
        if ((p->seen & (1u<<i)) != 0) {
            if (i!=19) return false;
            /* An ambiguous optional diagnostic cannot veto an otherwise valid job. */
            p->transmit_mode=-1;
            return true;
        }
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
            case 9: p->has_type=true; p->has_counter=n==5; break;
            case 10:
                p->counter_value=n;
                if (n>=0 && strlen(value)==9) strcpy(p->counter_text,value);
                break;
            case 11: p->line_select=n!=0; break;
            case 12: p->queue_empty=n; break;
            case 13: p->queue_full=n; break;
            case 14: p->reset_limit=n; break;
            case 15: p->test_prefix=!strcmp(value,VJ_TEST_PREFIX); break;
            case 16: p->allocation_total=n; break;
            case 17: p->allocation_printed=n; break;
            case 18: p->allocation_left=n; break;
            case 19: p->transmit_mode=strlen(value)==1 && n>=0 && n<=2?n:-1; break;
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
    return !test_job(i->name) && i->has_state && i->has_job && i->has_counts && i->selected[0] &&
        (i->flags&0x4f)==2 && !i->fault_type && !*i->fault &&
        *i->name && !strcmp(i->name,p->job) && p->has_counter &&
        p->product>=11 && p->product<=15 && p->supplier==16 && data_loaded(p);
}
static bool changing_format(const VjInfo *i,const VjParams *p,int product) {
    return !test_job(i->name) && i->has_job && *i->name && *i->selected && !strcmp(i->name,p->job) &&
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
        !((a->flags|b->flags)&0x7d) && a->batch==b->batch && a->total==b->total &&
        a->has_allocation==b->has_allocation && (!a->has_allocation ||
        (a->job_flags==b->job_flags && a->remaining==b->remaining));
}
/* A job that is still consuming an allocation may hold a newly selected job
   in the queue. Never stack a test behind it, or reset a live test. */
static bool test_queue_clear(const VjParams *p) {
    return p->queue_empty==1 && p->queue_full==0;
}
/* KP4's IR_JIU reports 0/0 even with a limit on the panel. Require all
   three live Imaging values, from one XML response for this job. Treat
   non-placeholder tag values as a cross-check, not an alternative source.
   Imaging/JobFlags is a different flag set from ZBC2 EJobFlags. */
static bool allocation_valid(const VjInfo *i,const VjParams *p) {
    if (!i->has_job || !i->has_allocation || strcmp(i->name,p->job) ||
        p->allocation_total<0 || p->allocation_printed<0 || p->allocation_left<0 ||
        p->allocation_printed+p->allocation_left!=p->allocation_total ||
        (i->job_flags&VJ_LINEUPDATE)) return false;
    if (!i->job_flags && !i->remaining) return true;
    return (i->job_flags&VJ_PRODLIMIT) && p->allocation_total>0 &&
        (!(i->job_flags&VJ_EXPIRED) || p->allocation_left==0) &&
        i->remaining==(uint32_t)p->allocation_left;
}
static bool test_can_replace(const VjInfo *i,const VjParams *p) {
    if (!allocation_valid(i,p) || p->allocation_left!=0) return false;
    /* A lost or reset limit on AUTO must not look like a completed test. */
    return !test_job(i->name) || (p->allocation_total==VJ_TEST_LIMIT &&
        p->allocation_printed==VJ_TEST_LIMIT && i->has_counts && i->batch==VJ_TEST_LIMIT);
}
static bool test_verified(const VjInfo *i,const VjParams *p) {
    return i->has_state && i->has_counts && *i->selected && !strcmp(i->name,VJ_TEST_JOB) &&
        !i->fault_type && !*i->fault && !(i->flags&0x4d) && !p->line_select &&
        p->test_prefix && p->product>=11 && p->product<=15 && p->supplier==16 &&
        p->has_type && p->has_counter && *p->counter_text && test_queue_clear(p) &&
        allocation_valid(i,p) && p->allocation_total==VJ_TEST_LIMIT &&
        i->batch==(uint32_t)p->allocation_printed &&
        /* At zero allocation, the counter can already show the next value. */
        p->counter_value>=VJ_TEST_FIRST &&
        p->counter_value<=VJ_TEST_FIRST+VJ_TEST_LIMIT-1+(p->allocation_left==0) &&
        (p->allocation_left!=VJ_TEST_LIMIT || p->counter_value==VJ_TEST_FIRST);
}
/* Completion evidence only. Never consume this as ready/selected, clear a
   fault, or normalize the actual status sent to the caller. MSF_FAULT=4,
   MSF_ONLINE=2. ActiveErrorType is not the displayed numeric error code. */
static bool test_limit_verified(const VjInfo *i,const VjParams *p) {
    if ((i->flags!=4 && i->flags!=6) || i->fault_type<=0 ||
        (strcmp(i->fault,"PrintLimitReached") && strcmp(i->fault,"E1005")) ||
        p->allocation_left!=0 || p->allocation_printed!=VJ_TEST_LIMIT ||
        p->counter_value<VJ_TEST_FIRST+VJ_TEST_LIMIT-1) return false;
    VjInfo copy=*i;
    copy.flags&=~4u;
    copy.fault_type=0;
    copy.fault[0]=0;
    return test_verified(&copy,p);
}
static bool test_at_start(const VjInfo *now,const VjParams *p,int product) {
    return test_verified(now,p) && p->allocation_left==VJ_TEST_LIMIT &&
        !(now->flags&0x30) && p->product==product;
}
static bool test_started(const VjInfo *before,const VjInfo *now,const VjParams *p,int product) {
    return test_at_start(now,p,product) && !same_selection(before,now) && now->total==before->total;
}
static bool valid_job(const char *job) {
    size_t n=strlen(job);
    if (!n || n>60) return false;
    return strspn(job,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==n;
}
/* For read-only recovery there is no prior job to compare against. The
   caller checks stationary() across the entire observation instead. */
static const char *test_timeout_message(const VjInfo *before,const VjInfo *now,
                                        const VjParams *p,int product,char *buf,size_t cap) {
    if (!now->has_job || !*now->name)
        return "Не запускайте КП4. Принтер не сообщил имя задания. Проверьте очередь.";
    if (strcmp(now->name,VJ_TEST_JOB)) {
        if (valid_job(now->name)) {
            int n=snprintf(buf,cap,"Не запускайте КП4. На принтере %s %s. Проверьте совместимость AUTO и очередь.",
                           before && !strcmp(before->name,now->name)?"осталось":"выбрано",now->name);
            if (n>0 && (size_t)n<cap) return buf;
        }
        return "Не запускайте КП4. Выбор AUTO не подтверждён. Проверьте совместимость задания и очередь.";
    }
    if (strcmp(p->job,now->name) || !*now->selected || (before && same_selection(before,now)))
        return "Не запускайте КП4. Новый выбор AUTO не подтверждён. Сверьте задание и очередь.";
    if (!now->has_state || !now->has_counts || now->fault_type || *now->fault ||
        (now->flags&0x7d) || (before && now->total!=before->total) || p->line_select)
        return "Не запускайте КП4. Сверьте режим принтера, ошибки и общий счётчик.";
    if (!p->test_prefix)
        return "Не запускайте КП4. В поле 1 не подтверждён тестовый префикс [T. Проверьте оттиск на панели.";
    if (p->product!=product || p->supplier!=16)
        return "Не запускайте КП4. В AUTO не подтверждён код продукта или поставщика. Сверьте поля 2 и 4.";
    if (!test_queue_clear(p))
        return "Не запускайте КП4. Не подтверждена пустая очередь Videojet.";
    if (!allocation_valid(now,p) || p->allocation_total!=VJ_TEST_LIMIT ||
        p->allocation_left!=VJ_TEST_LIMIT || now->batch!=0)
        return "Не запускайте КП4. В AUTO не подтверждён остаток 10 из 10. Сверьте лимит и очередь.";
    if (!p->has_type || !p->has_counter)
        return "Не запускайте КП4. В поле 5 не подтверждён тип счётчика.";
    if (!*p->counter_text || p->counter_value!=VJ_TEST_FIRST)
        return "Не запускайте КП4. В поле 5 не подтверждён начальный номер 000012345.";
    return "Не запускайте КП4. Состояние AUTO не подтверждено. Проверьте панель и очередь.";
}
static bool make_selection(char *dst,size_t cap,const char *job,const char *product) {
    if (!valid_job(job) || test_job(job) || strlen(product)!=2 || decimal(product)<11 || decimal(product)>15) return false;
    /* IZBC2MasterSession.SelectJob's cMax is bytes, not a count of fields.
       Pass only the two variable-text fields, never change the counter. */
    int n=snprintf(dst,cap,"<ImageData ReferenceCiff=\"%s\"><Field Name=\"2\">%s</Field>"
        "<Field Name=\"4\">16</Field></ImageData>",job,product);
    return n>0 && (size_t)n<cap;
}
static bool make_test_selection(char *dst,size_t cap,const char *job,const char *product) {
    if (strcmp(job,VJ_TEST_JOB) || strlen(product)!=2 || decimal(product)<11 || decimal(product)>15)
        return false;
    /* Service Manual B-15: field 5, first data object, first counter. */
    int n=snprintf(dst,cap,"<ImageData ReferenceCiff=\"" VJ_TEST_JOB "\">"
        "<Field Name=\"1\">" VJ_TEST_PREFIX "</Field><Field Name=\"2\">%s</Field>"
        "<Field Name=\"4\">16</Field><Field Name=\"5-1-1\">%09d</Field></ImageData>",product,VJ_TEST_FIRST);
    return n>0 && (size_t)n<cap;
}
#endif
