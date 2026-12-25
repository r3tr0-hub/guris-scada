/* Exercise the actual SQLite parser used by the SCADA worker. No devices. */
#include "../src/app.h"
#include "../src/cdek_host.h"
#include "../src/cdek_test_run.h"
#include "../src/cdek_auto_proof.h"
#include <assert.h>

static const WfTrial trial={.id=73,.format=2,.ip="192.0.2.44",.state="selected",
    .selected="46381.5",.first=WF_TEST_FIRST};
#include "cdek_auto_status_fixture.h"
static void check(const WfTrial *t,const char *raw,int expected){
    char reason[512]="unchanged";
    int printed=999;
    int success=wf_auto_proof(t,raw,&printed,reason,sizeof reason);
    if(success!=(expected>=0)||printed!=expected){
        fprintf(stderr,"%s: got %d (success=%d), expected %d for %s\n",reason,printed,success,expected,raw?raw:"none");
        abort();
    }
    assert(success?!*reason:*reason!=0);
}
static void change(const char *raw,const char *was,const char *now,int expected){
    const char *at=strstr(raw,was);assert(at);
    char out[2048];
    int n=snprintf(out,sizeof out,"%.*s%s%s",(int)(at-raw),raw,now,at+strlen(was));
    assert(n>0&&(size_t)n<sizeof out);
    check(&trial,out,expected);
}
int main(void){
    assert(!wfc.started);
    assert(sqlite3_open(":memory:",&wf.l.db)==SQLITE_OK);
    char raw[1200];
    for(int count=0;count<=10;count++){
        sample_status(raw,sizeof raw,count,WF_TEST_FIRST+count,0);
        check(&trial,raw,count);
        sample_status(raw,sizeof raw,count,WF_TEST_FIRST+count-1,0);
        check(&trial,raw,count?count:-1);
        sample_status(raw,sizeof raw,count,WF_TEST_FIRST+count+1,0);
        check(&trial,raw,-1);
        sample_status(raw,sizeof raw,count,WF_TEST_FIRST+count,1);
        check(&trial,raw,count==10?10:-1);
    }
    sample_status(raw,sizeof raw,10,12354,1);
    check(&trial,raw,10);
    change(raw,"PrintLimitReached","E1005",10);
    change(raw,"\"flags\":4","\"flags\":6",10);
    change(raw,"PrintLimitReached","PrintLimitReached/E1241",-1);
    change(raw,"PrintLimitReached","E10050",-1);
    change(raw,"PrintLimitReached","",-1);
    change(raw,"\"flags\":4","\"flags\":12",-1);
    change(raw,"\"faultType\":1","\"faultType\":0",-1);
    change(raw,"\"limitVerified\":true","\"limitVerified\":false",-1);
    change(raw,"\"limitVerified\":true","\"limitVerified\":1",-1);
    change(raw,"\"testVerified\":false","\"testVerified\":true",-1);
    change(raw,"\"supplier\":16","\"supplier\":15",-1);
    change(raw,"\"queueEmpty\":1","\"queueEmpty\":0",-1);
    sample_status(raw,sizeof raw,10,12354,0);
    check(&trial,raw,10);
    for(int f=1;f<=5;f++){
        WfTrial variant=trial;variant.format=f;
        char reply[1200];strcpy(reply,raw);
        char *product=strstr(reply,"\"product\":12");assert(product);
        product[strlen("\"product\":1")]=(char)('0'+f);
        check(&variant,reply,10);
    }
    check(NULL,raw,-1);check(&trial,NULL,-1);check(&trial,"{",-1);check(&trial,"[]",-1);
    WfTrial t=trial;t.id=0;check(&t,raw,-1);
    t=trial;t.first=1;check(&t,raw,-1);
    t=trial;t.format=5;check(&t,raw,-1);
    t=trial;strcpy(t.state,"unknown");check(&t,raw,-1);
    t=trial;strcpy(t.selected,"46381.6");check(&t,raw,-1);
    t=trial;*t.selected=0;check(&t,raw,-1);
    t=trial;*t.ip=0;check(&t,raw,-1);
    const char *fields[]={"ok","action","job","selectedAt","error","fieldsSent","testActive",
        "testVerified","limitVerified","testPrefix","counterText","counterValue","flags","fault",
        "faultType","allocationTotal","allocationPrinted","remaining","batch","total","queueEmpty",
        "queueFull","product","supplier"};
    for(size_t i=0;i<sizeof fields/sizeof *fields;i++){
        char name[48];snprintf(name,sizeof name,"\"%s\":",fields[i]);
        change(raw,name,"\"missing\":",-1);
    }
    change(raw,"\"ok\":true","\"ok\":false",-1);
    change(raw,"\"ok\":true","\"ok\":true,\"ok\":false",-1);
    change(raw,"\"error\":\"\"","\"error\":\"failure\"",-1);
    change(raw,"\"fieldsSent\":false","\"fieldsSent\":true",-1);
    change(raw,"\"testActive\":true","\"testActive\":false",-1);
    change(raw,"\"testVerified\":true","\"testVerified\":false",-1);
    change(raw,"\"limitVerified\":false","\"limitVerified\":true",-1);
    change(raw,"\"testPrefix\":true","\"testPrefix\":false",-1);
    change(raw,"\"counterValue\":12354","\"counterValue\":12355",-1);
    change(raw,"\"000012354\"","\"12354\"",-1);
    change(raw,"\"000012354\"","\"000012354\\u0000more\"",-1);
    change(raw,"\"product\":12","\"product\":13",-1);
    change(raw,"\"product\":12","\"product\":\"12\"",-1);
    change(raw,"\"batch\":10","\"batch\":9",-1);
    change(raw,"\"total\":87800010","\"total\":0",-1);
    change(raw,"\"remaining\":0","\"remaining\":null",-1);
    change(raw,"\"remaining\":0","\"remaining\":1",-1);
    change(raw,"\"allocationTotal\":10","\"allocationTotal\":11",-1);
    change(raw,"\"allocationPrinted\":10","\"allocationPrinted\":9",-1);
    change(raw,"\"queueFull\":0","\"queueFull\":1",-1);
    change(raw,"\"flags\":2","\"flags\":10",-1);
    change(raw,"\"flags\":2","\"flags\":128",-1);
    change(raw,"\"faultType\":0","\"faultType\":1",-1);
    change(raw,"46381.5","46381.6",-1);
    change(raw,WF_TEST_JOB,"CDEK_code128",-1);
    change(raw,"\"status\"","\"testselect\"",-1);
    assert(sqlite3_close(wf.l.db)==SQLITE_OK);
    puts("PASS AUTO progress and terminal limit proof, stale selection and malformed replies rejected");
    return 0;
}
