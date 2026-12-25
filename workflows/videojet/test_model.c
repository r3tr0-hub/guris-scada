/* Compile with a native C11 compiler. This never loads the vendor DLL. */
#include "model.h"
#include <assert.h>
#include "test_replies.h"

static void fallback_fixture(VjParams *p) {
    assert(param(p,"Imaging/Job","DEMO"));
    assert(param(p,"Imaging/UserFields/2-1/Value","12"));
    assert(param(p,"Imaging/UserFields/4-1/Value","16"));
    assert(param(p,"Imaging/UserFields/5-1-1/Value","000000000"));
    assert(param(p,"Imaging/UserFields/5-1-1/Type","5"));
    assert(param(p,"Imaging/CLARiTY Data File/Count","201"));
    assert(param(p,"Imaging/CLARiTY Data File/State","1"));
    assert(param(p,"Imaging/CLARiTY Data File/Status","2"));
    assert(param(p,"Imaging/CLARiTY Data File/Progress","100"));
    assert(param(p,"Imaging/CLARiTY Data File/Exhausted","0"));
    assert(param(p,"Imaging/CLARiTY Data File/Load","\\Hard Disk/CLARiTY Data File.txt"));
}
static void check_timeout_messages(VjInfo before,VjInfo now,VjParams p) {
    char msg[512];
    VjInfo actual=now;
    VjParams fields=p;
#define EXPECT_TIMEOUT(part) do { \
    assert(!test_started(&before,&actual,&fields,12)); \
    const char *why=test_timeout_message(&before,&actual,&fields,12,msg,sizeof msg); \
    assert(strstr(why,"Не запускайте КП4") && strstr(why,part)); \
    actual=now;fields=p; \
} while (0)
    strcpy(before.name,"CDEK_code128");
    actual=before;fields.product=14;
    EXPECT_TIMEOUT("осталось CDEK_code128");
    strcpy(actual.name,"Demo2");EXPECT_TIMEOUT("выбрано Demo2");
    strcpy(actual.name,"<unsafe>");EXPECT_TIMEOUT("совместимость");
    actual.name[0]=0;EXPECT_TIMEOUT("имя задания");
    fields.job[0]=0;EXPECT_TIMEOUT("Новый выбор");
    actual.selected[0]=0;EXPECT_TIMEOUT("Новый выбор");
    actual.total++;EXPECT_TIMEOUT("режим принтера");
    fields.product=14;EXPECT_TIMEOUT("поля 2 и 4");
    fields.supplier=15;EXPECT_TIMEOUT("поля 2 и 4");
    fields.test_prefix=false;EXPECT_TIMEOUT("поле 1");
    fields.has_type=false;EXPECT_TIMEOUT("тип счётчика");
    fields.has_counter=false;EXPECT_TIMEOUT("тип счётчика");
    fields.counter_text[0]=0;EXPECT_TIMEOUT("000012345");
    fields.counter_value=2;EXPECT_TIMEOUT("000012345");
    actual.remaining=9;EXPECT_TIMEOUT("остаток 10 из 10");
    actual.has_allocation=false;EXPECT_TIMEOUT("остаток 10 из 10");
    actual.job_flags=0;EXPECT_TIMEOUT("остаток 10 из 10");
    assert(strstr(test_timeout_message(&before,&before,&p,12,msg,8),"Не запускайте КП4"));
    before=now;EXPECT_TIMEOUT("Новый выбор");
#undef EXPECT_TIMEOUT
}
static void check_test_run(void) {
    char xml[256];
    assert(!make_selection(xml,sizeof xml,VJ_TEST_JOB,"12"));
    assert(!make_selection(xml,sizeof xml,"cdek_CODE128_auto","15"));
    assert(!make_test_selection(xml,sizeof xml,"CDEK_code128","12"));
    assert(!make_test_selection(xml,sizeof xml,VJ_TEST_JOB,"16"));
    assert(!make_test_selection(xml,sizeof xml,VJ_TEST_JOB,"00"));
    assert(!make_test_selection(xml,10,VJ_TEST_JOB,"12"));
    assert(make_test_selection(xml,sizeof xml,VJ_TEST_JOB,"12"));
    assert(!strcmp(xml,"<ImageData ReferenceCiff=\"CDEK_code128_AUTO\"><Field Name=\"1\">[T</Field>"
        "<Field Name=\"2\">12</Field><Field Name=\"4\">16</Field>"
        "<Field Name=\"5-1-1\">000012345</Field></ImageData>"));
    assert(VJ_PRODLIMIT==1 && VJ_TEST_LIMIT==10);
    VjParams p;
    reset_params(&p);
    assert(param(&p,"Imaging/Job",VJ_TEST_JOB));
    assert(param(&p,"Imaging/Preview/Allocation","10") && p.allocation_total==-1);
    assert(param(&p,"Imaging/TotalPrintAllocation","10"));
    assert(param(&p,"Imaging/PrintAllocationPrinted","0"));
    assert(param(&p,"Imaging/PrintAllocationRemaining","10"));
    assert(!param(&p,"Imaging/PrintAllocationRemaining","10"));
    assert(param(&p,"Imaging/UserFields/2-1/Value","12"));
    assert(param(&p,"Imaging/UserFields/4-1/Value","16"));
    assert(param(&p,"Imaging/Line Selection/EnableLineSelection","0"));
    assert(!test_queue_clear(&p));
    assert(param(&p,"Imaging/UpdateQueue/QueueEmpty","1") && !test_queue_clear(&p));
    assert(param(&p,"Imaging/UpdateQueue/QueueFull","0") && test_queue_clear(&p));
    assert(param(&p,"Imaging/ResetPrintLimitOnStartup","1") && p.reset_limit==1);
    VjParams queued=p;
    queued.queue_empty=0;assert(!test_queue_clear(&queued));
    queued.queue_empty=1;queued.queue_full=1;assert(!test_queue_clear(&queued));
    VjInfo before={.has_state=true,.has_job=true,.has_counts=true,.flags=2,.has_allocation=true,.total=50};
    strcpy(before.name,"Demo");strcpy(before.selected,"1.0");
    VjInfo now=before;
    strcpy(now.name,VJ_TEST_JOB);strcpy(now.selected,"1.1");
    now.remaining=10;now.job_flags=VJ_PRODLIMIT;
    assert(param(&p,"Imaging/Preview/UserFields/1-1/Value","[T") && !p.test_prefix);
    VjParams fields=p;
    assert(param(&fields,"Imaging/UserFields/5-1-1/Value","000012345"));
    assert(param(&fields,"Imaging/UserFields/5-1-1/Type","5"));
    assert(!test_started(&before,&now,&fields,12));
    assert(param(&fields,"Imaging/UserFields/1-1/Value","[P"));
    assert(!fields.test_prefix && !test_verified(&now,&fields));
    assert(!param(&fields,"Imaging/UserFields/1-1/Value","[T"));
    assert(param(&p,"Imaging/UserFields/1-1/Value","[T") && p.test_prefix);
    fields=p;
    assert(param(&fields,"Imaging/UserFields/5-1-1/Value","000012345"));
    assert(!test_verified(&now,&fields));
    assert(param(&fields,"Imaging/UserFields/5-1-1/Type","4"));
    assert(!test_verified(&now,&fields));
    assert(param(&p,"Imaging/UserFields/5-1-1/Type","5"));
    assert(!test_verified(&now,&p));
    const char *invalid[]={"","12345","0000012345","00001234x","000000000","000012346"};
    for (unsigned j=0;j<sizeof invalid/sizeof *invalid;++j) {
        fields=p;
        assert(param(&fields,"Imaging/UserFields/5-1-1/Value",invalid[j]));
        assert(!test_verified(&now,&fields));
        if (j<4) assert(!*fields.counter_text);
    }
    assert(param(&p,"Imaging/UserFields/5-1-1/Value","000012345"));
    assert(!strcmp(p.counter_text,"000012345") && p.counter_value==12345);
    assert(test_started(&before,&now,&p,12));
    check_timeout_messages(before,now,p);
    assert(!test_started(&before,&now,&p,13));
    assert(!test_started(&now,&now,&p,12));
    assert(!ready(&now,&p) && !data_loaded(&p));
    VjParams stale;
    reset_params(&stale);fallback_fixture(&stale);strcpy(stale.job,VJ_TEST_JOB);
    assert(data_loaded(&stale) && !ready(&now,&stale));
    assert(!test_started(&before,&now,&stale,12));
    assert(!changing_format(&now,&stale,13));
    VjParams previous;
    reset_params(&previous);
    strcpy(previous.job,before.name);
    assert(!test_can_replace(&before,&previous));
    previous.allocation_total=previous.allocation_printed=previous.allocation_left=0;
    assert(test_can_replace(&before,&previous));
    previous.allocation_total=previous.allocation_left=4;
    assert(!test_can_replace(&before,&previous));
    assert(!test_can_replace(&now,&p));
    VjInfo bad=now;
    bad.job_flags=0;
    assert(!test_started(&before,&bad,&p,12) && !test_can_replace(&bad,&p));
    /* KP4 0.1.40 trace: active, tag fields 0/0. Only consistent live
       XML may prove that ten impressions are still available. */
    bad.remaining=0;
    assert(test_started(&before,&bad,&p,12) && test_at_start(&bad,&p,12));
    assert(!test_at_start(&bad,&p,14) && !test_can_replace(&bad,&p));
    fields=p;fields.allocation_total=-1;assert(!test_verified(&bad,&fields));
    fields=p;fields.allocation_left=-1;assert(!test_verified(&bad,&fields));
    fields=p;fields.allocation_printed=-1;assert(!test_verified(&bad,&fields));
    fields=p;fields.allocation_total=11;assert(!test_verified(&bad,&fields));
    fields=p;fields.allocation_printed=1;assert(!test_verified(&bad,&fields));
    fields=p;fields.allocation_left=0;fields.allocation_total=0;
    assert(!test_verified(&bad,&fields) && !test_can_replace(&bad,&fields));
    fields=p;fields.queue_empty=0;assert(!test_at_start(&bad,&fields,12));
    bad.batch=1;assert(!test_at_start(&bad,&p,12));
    bad=now;bad.job_flags|=VJ_LINEUPDATE;
    assert(!test_verified(&bad,&p) && !test_can_replace(&bad,&p));
    bad=now;bad.has_allocation=false;
    assert(!test_started(&before,&bad,&p,12) && !test_can_replace(&bad,&p));
    bad=now;bad.remaining=11;
    assert(!test_verified(&bad,&p) && !test_can_replace(&bad,&p));
    bad=now;bad.remaining=9;
    assert(!test_verified(&bad,&p)); /* tag conflicts with XML */
    fields=p;fields.allocation_left=9;fields.allocation_printed=1;bad.batch=1;
    assert(!test_started(&before,&bad,&fields,12) && test_verified(&bad,&fields));
    assert(!stationary(&now,&bad) && !test_can_replace(&bad,&fields));
    bad=now;bad.remaining=0;bad.job_flags|=VJ_EXPIRED;
    assert(!test_started(&before,&bad,&p,12) && !test_can_replace(&bad,&p));
    fields=p;fields.allocation_left=0;fields.allocation_printed=10;bad.batch=10;
    assert(test_can_replace(&bad,&fields));
    bad=now;bad.fault_type=1;
    assert(!test_verified(&bad,&p));
    bad=now;bad.total++;
    assert(!test_started(&before,&bad,&p,12));
    VjParams q=p;
    q.line_select=true;
    assert(!test_verified(&now,&q));
    q=p;q.has_counter=false;
    assert(!test_verified(&now,&q));
    q=p;q.counter_value=2;
    assert(!test_started(&before,&now,&q,12));
    q=p;q.supplier=17;
    assert(!test_verified(&now,&q));
    for (unsigned left=10;left>0;--left) {
        assert(now.remaining==left && test_verified(&now,&p));
        q=p;q.test_prefix=false;assert(!test_verified(&now,&q));
        q=p;q.counter_value=12355;assert(!test_verified(&now,&q));
        VjInfo placeholder=now;
        placeholder.job_flags=placeholder.remaining=0;
        assert(test_verified(&placeholder,&p) && !test_can_replace(&placeholder,&p));
        now.total++;now.remaining--;now.batch++;p.allocation_printed++;p.allocation_left--;
        if (left>1) {
            ++p.counter_value;
            snprintf(p.counter_text,sizeof p.counter_text,"%09u",12356u-left);
        }
    }
    assert(p.counter_value==12354 && !strcmp(p.counter_text,"000012354"));
    assert(test_verified(&now,&p) && test_can_replace(&now,&p));
    assert(!test_limit_verified(&now,&p));
    bad=now;bad.flags=4;bad.fault_type=1;
    strcpy(bad.fault,"PrintLimitReached");
    assert(test_limit_verified(&bad,&p) && !test_verified(&bad,&p));
    assert(bad.flags==4 && bad.fault_type==1 && !strcmp(bad.fault,"PrintLimitReached"));
    q=p;q.line_select=true;assert(!test_limit_verified(&bad,&q));
    q=p;q.has_counter=false;assert(!test_limit_verified(&bad,&q));
    q=p;q.test_prefix=false;assert(!test_limit_verified(&bad,&q));
    q=p;q.queue_empty=0;assert(!test_limit_verified(&bad,&q));
    q=p;q.counter_value=12353;assert(!test_limit_verified(&bad,&q));
    q=p;q.allocation_left=1;q.allocation_printed=9;assert(!test_limit_verified(&bad,&q));
    strcpy(bad.fault,"E1005 (other)");assert(!test_limit_verified(&bad,&p));
    strcpy(bad.fault,"E1241");assert(!test_limit_verified(&bad,&p));
    strcpy(bad.fault,"E1005");bad.flags=6;assert(test_limit_verified(&bad,&p));
    bad.flags=14;assert(!test_limit_verified(&bad,&p));
    bad.flags=6;bad.fault_type=0;assert(!test_limit_verified(&bad,&p));
    bad.fault_type=1;
    p.counter_value=12355;strcpy(p.counter_text,"000012355");
    assert(test_verified(&now,&p) && test_limit_verified(&bad,&p));
    p.counter_value=12356;strcpy(p.counter_text,"000012356");
    assert(!test_verified(&now,&p) && !test_limit_verified(&bad,&p));
}
static void check_transmit_mode(void) {
    VjParams sample;
    const char *path="Imaging/TransmittedField/TriggerMode";
    const char *values[]={"0","1","2","3","-1","12","01"," 2","2x","","?"};
    for (unsigned i=0;i<sizeof values/sizeof *values;++i) {
        reset_params(&sample);
        fallback_fixture(&sample);
        assert(param(&sample,"Imaging/Preview/TransmittedField/TriggerMode","1"));
        assert(sample.transmit_mode==-1);
        assert(param(&sample,path,values[i]));
        assert(sample.transmit_mode==(i<3?(int)i:-1));
        assert(param(&sample,path,"0") && sample.transmit_mode==-1);
        assert(data_loaded(&sample));
    }
}
int main(int argc,char **argv) {
    check_replies();
    check_test_run();
    check_transmit_mode();
    VjParams p;
    reset_params(&p);
    if (argc==2) {
        FILE *f=fopen(argv[1],"r");
        assert(f);
        char s[4096];
        while (fgets(s,sizeof s,f)) {
            s[strcspn(s,"\r\n")]=0;
            char *v=strchr(s,'\t');
            assert(v); *v++=0;
            assert(param(&p,s,v));
        }
        assert(feof(f)); fclose(f);
        printf("queue %d %d %d\n",p.queue_empty,p.queue_full,p.reset_limit);
        printf("allocation %d %d %d\n",p.allocation_total,p.allocation_printed,p.allocation_left);
        printf("transmit %d\n",p.transmit_mode);
    } else fallback_fixture(&p);
    VjInfo i={0};
    strcpy(i.name,p.job);
    i.has_job=i.has_state=i.has_counts=true;
    strcpy(i.selected,"1.0"); i.flags=2;
    assert(ready(&i,&p));
    printf("ready %s %d %d %d\n",i.name,p.product,p.supplier,p.count);
    assert(param(&p,"Imaging/Preview/UserFields/2-1/Value","00"));
    assert(ready(&i,&p));
    assert(!param(&p,"Imaging/UserFields/2-1/Value","11"));
    assert(!changing_format(&i,&p,p.product));
    assert(!changing_format(&i,&p,10));
    assert(changing_format(&i,&p,p.product==15?14:15));
    VjParams bad=p;
    bad.progress=99; assert(!ready(&i,&bad));
    bad=p; bad.count=-1; assert(!ready(&i,&bad));
    bad=p; bad.count=100001; assert(!ready(&i,&bad));
    bad=p; bad.supplier=15; assert(!ready(&i,&bad));
    bad=p; bad.has_counter=false; assert(!ready(&i,&bad));
    bad=p; bad.file=false; assert(!ready(&i,&bad));
    bad=p; bad.exhausted=1; assert(!ready(&i,&bad));
    bad=p; bad.status=0; assert(!ready(&i,&bad));
    bad=p; bad.state=0; assert(!ready(&i,&bad));
    bad=p; strcpy(bad.job,"Other"); assert(!ready(&i,&bad));
    VjInfo next=i;
    assert(stationary(&i,&next));
    next.fault_type=1; assert(!stationary(&i,&next)); assert(!ready(&next,&p));
    next=i; next.total++; assert(!stationary(&i,&next));
    next=i; next.flags=0x22; assert(!stationary(&i,&next)); assert(ready(&next,&p));
    next=i; strcpy(next.selected,"1.1"); assert(!same_selection(&i,&next));
    next=i; next.selected[0]=0; assert(!ready(&next,&p));
    next=i; next.flags=0; assert(!ready(&next,&p));
    next=i; next.flags=6; assert(!ready(&next,&p));
    next=i; next.has_job=false; assert(!ready(&next,&p));
    assert(decimal("120abc")==-1);
    assert(decimal("")==-1);
    char xml[256];
    assert(make_selection(xml,sizeof xml,"Demo_ABC-2","14"));
    assert(!strcmp(xml,"<ImageData ReferenceCiff=\"Demo_ABC-2\"><Field Name=\"2\">14</Field>"
        "<Field Name=\"4\">16</Field></ImageData>"));
    assert(!make_selection(xml,10,"Demo","14"));
    assert(!make_selection(xml,sizeof xml,"Demo","16"));
    assert(!make_selection(xml,sizeof xml,"Demo","10"));
    assert(!make_selection(xml,sizeof xml,"Demo","012"));
    assert(!make_selection(xml,sizeof xml,"Demo","1;"));
    assert(!make_selection(xml,sizeof xml,"../Demo","14"));
    assert(!make_selection(xml,sizeof xml,"Demo\"","14"));
    assert(!make_selection(xml,sizeof xml,"Demo.ciff","14"));
    assert(!make_selection(xml,sizeof xml,"","14"));
    return 0;
}
