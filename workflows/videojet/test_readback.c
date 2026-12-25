/* Exercise the same byte normalization as bridge.c, without a printer or DLL.
   test.py runs SHA-256 on the resulting bytes and checks the chosen pin. */
#include "auto_readback.h"
#include <stdio.h>
#include <assert.h>

int main(int argc,char **argv) {
    unsigned char data[VJ_AUTO_BYTES+1]={0xff,0xfe};
    if (argc==1) {
        /* Normalizing never accepts incomplete dates, non-ASCII UTF-16,
           invalid sizes, missing BOM or an alternative decimal separator. */
        assert(!auto_digest_target(NULL,0));
        assert(!auto_digest_target(data,VJ_KP4_BYTES));
        assert(!auto_digest_target(data,VJ_KP4_BYTES-1));
        assert(!auto_digest_target(data,VJ_AUTO_BYTES+1));
        assert(strcmp(auto_digest_target(data,VJ_AUTO_BYTES),VJ_AUTO_HASH)==0);
        const char *stamp="46381.502222";
        for (size_t i=0;i<12;i++) data[VJ_DATE_AT+2*i]=(unsigned char)stamp[i];
        assert(!strcmp(auto_digest_target(data,VJ_KP4_BYTES),VJ_KP4_SHA));
        for (size_t i=0;i<12;i++) {
            size_t pos=VJ_DATE_AT+2*i;
            assert(data[pos]==(i==5?'.':'0'));
            data[pos+1]=1;
            assert(!auto_digest_target(data,VJ_KP4_BYTES));
            data[pos+1]=0;
            data[pos]=i==5?',':'<';
            assert(!auto_digest_target(data,VJ_KP4_BYTES));
            data[pos]=i==5?'.':'0';
        }
        data[0]=0;
        assert(!auto_digest_target(data,VJ_KP4_BYTES));
        assert(!auto_digest_target(data,VJ_AUTO_BYTES));
        return 0;
    }
    assert(argc==3);
    FILE *f=fopen(argv[1],"rb"); assert(f);
    size_t n=fread(data,1,sizeof data,f); assert(!ferror(f)); fclose(f);
    const char *pin=auto_digest_target(data,n);
    if (!pin) { puts("reject"); return 0; }
    f=fopen(argv[2],"wb"); assert(f);
    assert(fwrite(data,1,n,f)==n); assert(!fclose(f));
    puts(pin);
    return 0;
}
