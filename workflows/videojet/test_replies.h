/* Regression: a normal nine-second confirmation poll can use >64 IDs. */
#include "replies.h"

static void check_replies(void) {
    ReplyWindow w={0};
    assert(!reply_lookup(&w,0));
    for (int32_t id=0;id<3000;++id) {
        int type=id%3==1?XML:INFO;
        reply_begin(&w,type);
        /* A late ACK during the call, then the real reply before or after
           the method returns its ID. Neither may leak to the next poll. */
        reply_lookup(&w,id-1)->seen=ACK|type;
        Reply *r=reply_lookup(&w,id);
        assert(!r->seen && !r->info.total && !r->params.product);
        r->seen|=ACK;
        r->seen|=ACK;
        if (id%2) {
            r->seen|=type;
            r->info.total=(uint32_t)id;
            r->params.product=12;
        }
        r=reply_bind(&w,id,type);
        assert(w.count==1 && !reply_lookup(&w,id-1) && !reply_lookup(&w,id+1));
        assert(reply_ready(&w,r)==(id%2!=0));
        if (!(id%2)) {
            r->reading=true;
            r->seen|=type;
            assert(!reply_ready(&w,r));
            r->info.total=(uint32_t)id;
            r->params.product=12;
            r->reading=false;
        }
        assert(reply_ready(&w,r) && r->info.total==(uint32_t)id && r->params.product==12);
        reply_end(&w);
        assert(!reply_lookup(&w,id) && !reply_ready(&w,r));
    }
    reply_begin(&w,ACK);
    reply_lookup(&w,20)->seen=ACK;
    strcpy(reply_lookup(&w,20)->problem,"protocol error");
    Reply *r=reply_bind(&w,20,ACK);
    assert(r && *r->problem && !reply_ready(&w,r));
    reply_end(&w);

    reply_begin(&w,ACK);
    r=reply_bind(&w,20,ACK);
    assert(r && !r->seen && !*r->problem && !reply_ready(&w,r));
    reply_end(&w); /* timeout */
    assert(!reply_lookup(&w,20));
    reply_begin(&w,ACK);
    assert(!reply_bind(&w,21,INFO));
    reply_lookup(&w,21)->seen=ACK;
    r=reply_bind(&w,21,ACK);
    assert(reply_ready(&w,r));
    reply_end(&w);

    reply_begin(&w,CIFF);
    for (int i=0;i<32;++i) (void)reply_lookup(&w,i);
    assert(w.overflow && !reply_bind(&w,0,CIFF));
    reply_end(&w);
    reply_begin(&w,BMP);
    r=reply_bind(&w,42,BMP);
    assert(r && !w.overflow && !reply_ready(&w,r));
    reply_end(&w);
}
