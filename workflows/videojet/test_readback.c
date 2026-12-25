/* Standard C driver. test.py supplies the independent SHA-256 implementation. */
#include "auto_readback.h"
#include <stdio.h>
#include <assert.h>

int main(int argc,char **argv) {
    static unsigned char data[VJ_AUTO_MAX+1];
    AutoHeader h;
    if (argc==1) {
        assert(!auto_header(NULL,0,&h));
        assert(!auto_header(data,sizeof data,&h));
        assert(!auto_header(data,2,&h));
        assert(!auto_header(data,1,&h));
        assert(!auto_body_match(NULL));
        assert(!auto_body_match(VJ_AUTO_HASH));
        assert(auto_body_match(VJ_NATIVE_BODY_SHA));
        assert(auto_body_match(VJ_KP4_BODY_SHA));
        return 0;
    }
    if (argc==2) {
        puts(auto_body_match(argv[1])?"accept":"reject");
        return 0;
    }
    assert(argc==3);
    FILE *f=fopen(argv[1],"rb"); assert(f);
    size_t n=fread(data,1,sizeof data,f); assert(!ferror(f)); fclose(f);
    if (!auto_header(data,n,&h)) { puts("reject"); return 0; }
    assert(h.body_at && h.body_at<n);
    f=fopen(argv[2],"wb"); assert(f);
    assert(fwrite(data+h.body_at,1,n-h.body_at,f)==n-h.body_at); assert(!fclose(f));
    puts("body");
    return 0;
}
