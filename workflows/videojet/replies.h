/* One in-flight ZBC2 call at a time. Access under the bridge's mutex.
   Replies can arrive synchronously, before ZBC2 returns the message ID.
   Retain early candidates for this call only, then bind to that exact ID. */
#ifndef VIDEOJET_REPLIES_H
#define VIDEOJET_REPLIES_H
#include "model.h"

enum ReplyType { ACK=1, INFO=2, XML=4, BMP=8, CIFF=16 };
typedef struct {
    int32_t id;
    int seen;
    bool reading;
    char problem[256];
    VjInfo info;
    VjParams params;
} Reply;

typedef struct {
    int expected; /* zero outside a request */
    unsigned generation, count;
    bool bound, overflow;
    Reply slots[8];
} ReplyWindow;

static void reply_begin(ReplyWindow *w,int expected) {
    ++w->generation;
    w->count=0;
    w->bound=w->overflow=false;
    w->expected=expected;
}

static Reply *reply_lookup(ReplyWindow *w,int32_t id) {
    if (!w->expected || w->overflow) return NULL;
    for (unsigned i=0;i<w->count;++i)
        if (w->slots[i].id==id) return &w->slots[i];
    if (w->bound) return NULL; /* delayed response to a different request */
    if (w->count==sizeof w->slots/sizeof w->slots[0]) {
        w->overflow=true; /* ambiguous burst during one VCALL: fail closed */
        return NULL;
    }
    Reply *r=&w->slots[w->count++];
    *r=(Reply){.id=id};
    return r;
}

static Reply *reply_bind(ReplyWindow *w,int32_t id,int expected) {
    if (w->expected!=expected) return NULL;
    Reply *r=reply_lookup(w,id);
    if (!r) return NULL;
    if (r!=w->slots) w->slots[0]=*r;
    w->bound=true;
    w->count=1;
    return &w->slots[0];
}

static bool reply_ready(const ReplyWindow *w,const Reply *r) {
    /* ACK alone does not satisfy a data request. A rejection takes priority. */
    return r && w->bound && !r->reading && !*r->problem && (r->seen & w->expected);
}

static void reply_end(ReplyWindow *w) {
    w->expected=0;
    w->count=0;
    w->bound=false;
}
#endif
