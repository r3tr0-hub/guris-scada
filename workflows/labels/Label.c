/* One request per process. No discovery, drivers or blocking spooler calls in
   the main process. cwd is the trusted SCADA root set by its launcher. */
#include "spool.h"

int main(int argc,char **argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    SetDllDirectoryW(L"");
    char err[512]={0},queues[8192],reply[12288];
    Buffer q,r;
    binit(&q,queues,sizeof(queues));
    unsigned id=0;
    CdlbKind kind=CDLB_PRODUCT;
    CdlbOp op=argc==2?cdlb_parse(argv[1],&kind):CDLB_INVALID;
    int ok=0;
    if(argc==2 && !strcmp(argv[1],"queues")) {
        ok=cdlb_queues(&q,err,sizeof(err));
    } else if(op!=CDLB_INVALID) {
        CdekLabel v;
        FILE *f=_wfopen(L"local/cdek/label.bin",L"rb");
        int exact=f && fread(&v,1,sizeof(v),f)==sizeof(v) && fgetc(f)==EOF && !ferror(f);
        if(f) fclose(f);
        if(!exact) cdlb_fail(err,sizeof(err),"Файл параметров этикетки отсутствует или повреждён.");
        else if(op==CDLB_PREVIEW)
            ok=cdlb_preview(&v,kind,"local/cdek/label.bmp",err,sizeof(err));
        else ok=cdlb_print(&v,kind,op==CDLB_PRINT,&id,err,sizeof(err));
    } else cdlb_fail(err,sizeof(err),"Неизвестная команда печати.");
    binit(&r,reply,sizeof(reply));
    bf(&r,"{\"ok\":%s,\"queues\":%s,\"spoolId\":%u,\"error\":",
         ok?"true":"false",ok && q.used?queues:"[]",id);
    bj(&r,err);
    bf(&r,"}\n");
    if(r.failed || fwrite(reply,1,r.used,stdout)!=r.used || fflush(stdout)) return 2;
    return ok?0:1;
}
