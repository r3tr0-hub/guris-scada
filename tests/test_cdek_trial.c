#define CDEK_ARCHIVE_REGRESSION 1
/* Host-level tests. Replace the OS process boundary with scripted replies.
   Use actual SQLite files, all workflow gates and the production parser. */
#include "../src/app.h"
#include "../src/cdek_host.h"
#include <assert.h>

static int uploads,selections,reads,verifications,recoveries,mode,remaining=10;
enum { NORMAL,NO_REPLY,WRONG_LIMIT,LOST_ADS,BAD_FILE,DEFAULT_PREFIX,ZERO_START,SHORT_START,
       BAD_ACTION,SENT_FIELDS,UNCONFIRMED_FIELDS,ACTIVE_AUTO,ACTIVE_ALIAS,ACTIVE_FLAG,NO_JOB,
       PRINTED,NONEMPTY,FULL_QUEUE,BAD_TOTAL,BAD_PRINTED,NO_DATE,WRONG_PRODUCT,UNVERIFIED,FAILED };
static int fake_device(const char *exe,const char *action,char *dst,size_t cap,unsigned timeout){
    assert(!strcmp(exe,"videojet/Videojet")&&timeout>0);
    int uploading=!strcmp(action,"testupload 192.0.2.44 CDEK_code128_AUTO 12");
    int a4=!strcmp(action,"testselect 192.0.2.44 CDEK_code128_AUTO 14");
    int selecting=a4||!strcmp(action,"testselect 192.0.2.44 CDEK_code128_AUTO 12");
    int recovering=!strcmp(action,"testrecover 192.0.2.44 CDEK_code128_AUTO 12");
    int verifying=!strcmp(action,"testverify 192.0.2.44 CDEK_code128_AUTO 12")||
        !strcmp(action,"testverify 192.0.2.44 CDEK_code128_AUTO 14");
    if(uploading){
        ++uploads;
        assert(cdl_test(&wf.l,"SELECT state='upload_unknown' FROM wf_trials WHERE closed IS NULL"));
    }else if(verifying){
        ++verifications;
        assert(cdl_test(&wf.l,"SELECT state='upload_unknown' AND selected='' AND start_serial=12345 FROM wf_trials WHERE closed IS NULL"));
    }else if(selecting){
        ++selections;
        assert(cdl_test(&wf.l,"SELECT state='unknown' FROM wf_trials WHERE closed IS NULL"));
    }else if(recovering){
        ++recoveries;
        assert(cdl_test(&wf.l,"SELECT state='unknown' AND selected='' AND start_serial=12345 FROM wf_trials WHERE closed IS NULL"));
    }else{
        assert(!strcmp(action,"status 192.0.2.44"));reads++;
    }
    assert(sqlite3_get_autocommit(wf.l.db));
    if(mode==NO_REPLY)return wf_error("no confirmation");
    if(mode==LOST_ADS)app.connected=0;
    if(verifying){
        snprintf(dst,cap,"{\"ok\":true,\"action\":\"%s\",\"job\":\"%s\",\"testActive\":%s,"
            "\"fileVerified\":%s,\"fieldsSent\":%s}",
            mode==BAD_ACTION?"testupload":"testverify",
            mode==ACTIVE_AUTO?WF_TEST_JOB:mode==ACTIVE_ALIAS?"cdek_code128_AUTO.CIFF":mode==NO_JOB?"":"CDEK_code128",
            mode==ACTIVE_FLAG?"true":"false",mode==BAD_FILE?"false":"true",
            mode==SENT_FIELDS?"true":mode==UNCONFIRMED_FIELDS?"null":"false");
        return 1;
    }
    snprintf(dst,cap,"{\"ok\":%s,\"action\":\"%s\",\"selectedAt\":\"%s\",\"job\":\"%s\",\"product\":%d,"
        "\"supplier\":16,\"testVerified\":%s,\"testActive\":%s,\"testPrefix\":%s,\"counterText\":\"%s\","
        "\"batch\":%d,\"queueEmpty\":%d,\"queueFull\":%d,\"allocationTotal\":%s,\"allocationPrinted\":%d,"
        "\"fieldsSent\":%s,\"fileVerified\":%s,\"remaining\":%d}",
        mode==FAILED?"false":"true",recovering&&mode!=BAD_ACTION?"testrecover":selecting?"testselect":"status",
        mode==NO_DATE?"":"46381.5",mode==NO_JOB?"CDEK_code128":WF_TEST_JOB,
        a4||mode==WRONG_PRODUCT?14:12,mode==UNVERIFIED?"false":"true",mode==ACTIVE_FLAG?"false":"true",
        mode==DEFAULT_PREFIX?"false":"true",mode==ZERO_START?"000000000":mode==SHORT_START?"12345":"000012345",
        mode==PRINTED,mode!=NONEMPTY,mode==FULL_QUEUE,mode==BAD_TOTAL?"null":"10",mode==BAD_PRINTED,
        mode==UNCONFIRMED_FIELDS?"null":!recovering||mode==SENT_FIELDS?"true":"false",
        mode==BAD_FILE?"false":"true",mode==WRONG_LIMIT?11:remaining);
    return 1;
}
#define wf_child fake_device
#include "../src/http.h"
#undef wf_child
static int action(const char *body,int engineer){
    Pair p[24];int n=json_pairs(body,p,24);assert(n>0);
    return wf_action(p,n,engineer);
}
static int trial(const char *kind,int id,int confirmed,int verified,int engineer){
    char request[512];
    snprintf(request,sizeof(request),"{\"action\":\"test%s\",\"format\":2,\"ip\":\"192.0.2.44\","
        "\"confirmed\":%d,\"verified\":%d,\"testId\":%d}",kind,confirmed,verified,id);
    return action(request,engineer);
}
static void stopped(void){
    app.connected=1;app.ads_status=5;
    app.fields[F_STATE]=(Reading){.value=5,.quality=1,.observed=now_ms()};
    app.fields[F_AUTO]=(Reading){.value=0,.quality=1,.observed=now_ms()};
}
static void restart(void){
    cdl_shutdown(&wf.l);
    memset(&wf,0,sizeof wf);
    assert(cdl_init(&wf.l)&&wf_init_tables());
}
static void state(int id,const char *phase){
    WfTrial t;
    assert(wf_trial_get(&t)&&t.id==id&&!strcmp(t.state,phase));
}
#define DO(op,num) trial(op,num,1,1,1)
int main(int argc,char **argv){
    assert(argc==2&&chdir(argv[1])==0&&getcwd(app.base,sizeof(app.base)));
    assert(make_dir("local")&&make_dir("local/cdek"));mutex_init(&app.mutex);
    /* Upgrade a real 0.1.35-shaped ledger before setup. */
    assert(cdl_init(&wf.l)&&wf_init_tables());
    assert(cdl_exec(&wf.l,"DROP TABLE wf_trials"));
    restart();state(0,"idle");
    assert(!DO("upload",0));
    stopped();
    assert(!trial("upload",0,1,1,0)&&!trial("upload",0,0,1,1));
    app.fields[F_AUTO].value=1;assert(!DO("upload",0));
    stopped();app.fields[F_STATE].observed-=2000;assert(!DO("upload",0));
    stopped();assert(!DO("select",0)&&!DO("verify",0)&&!DO("recover",0)&&!uploads&&!selections);
    assert(DO("upload",0));state(1,"uploaded");
    assert(!DO("upload",0)&&!DO("upload",1)&&!DO("select",2)&&!DO("verify",1)&&!DO("recover",1));
    assert(!trial("select",1,1,0,1)&&!trial("select",1,1,1,0));
    assert(!action("{\"action\":\"testselect\",\"testId\":1,\"ip\":\"192.0.2.45\",\"format\":2,\"confirmed\":1,\"verified\":1}",1));
    assert(!action("{\"action\":\"testselect\",\"testId\":1,\"ip\":\"192.0.2.44\",\"format\":3,\"confirmed\":1,\"verified\":1}",1));
    assert(!action("{\"action\":\"setup\",\"a1\":0,\"a2\":0,\"a3\":0,\"a4\":0,\"a5\":0}",1));
    assert(!selections&&uploads==1);
    assert(DO("select",1));state(1,"selected");
    assert(!DO("select",1)&&!DO("verify",1)&&!DO("recover",1)&&!trial("finish",1,1,0,1));
    assert(!action("{\"action\":\"export\",\"id\":1,\"format\":2}",1));
    assert(!action("{\"action\":\"arm\",\"id\":1,\"format\":2}",1));
    restart();state(1,"selected");
    assert(!DO("select",1)&&selections==1&&wf.vjson[0]==0);
    for(remaining=10;remaining>=0;--remaining){
        assert(DO("status",1)&&wf_json_num(wf.vjson,"$.remaining")==remaining);
    }
    remaining=10;
    assert(reads==11&&selections==1);
    stopped();assert(DO("finish",1));state(0,"idle");
    assert(cdl_test(&wf.l,"SELECT NOT initialized FROM meta"));
    assert(cdl_test(&wf.l,"SELECT count(*)=0 FROM jobs"));
    assert(action("{\"action\":\"setup\",\"a1\":0,\"a2\":100000,\"a3\":0,\"a4\":0,\"a5\":0}",1));
    for(int id=2;id<=4;id++){
        stopped();mode=NORMAL;assert(DO("upload",0));
        mode=id==2?NO_REPLY:id==3?WRONG_LIMIT:LOST_ADS;
        assert(!DO("select",id));state(id,"unknown");
        restart();stopped();state(id,"unknown");
        assert(!DO("select",id)&&!DO("verify",id)&&!DO("upload",0)&&selections==id);
        assert(!action("{\"action\":\"open\",\"format\":2,\"operatorId\":1,\"first\":100000}",1));
        assert(DO("finish",id));state(0,"idle");
    }
    mode=BAD_FILE;
    assert(!DO("upload",0));restart();state(5,"upload_unknown");
    stopped();assert(!DO("select",5)&&!DO("upload",5)&&!DO("verify",4)&&!DO("recover",5));
    assert(!trial("verify",5,0,0,1)&&!trial("verify",5,1,0,0));
    assert(!action("{\"action\":\"testverify\",\"testId\":5,\"ip\":\"192.0.2.45\",\"format\":2,\"confirmed\":1}",1));
    assert(!action("{\"action\":\"testverify\",\"testId\":5,\"ip\":\"192.0.2.44\",\"format\":3,\"confirmed\":1}",1));
    wf.run.armed=1;assert(!DO("verify",5));wf.run.armed=0;
    app.fields[F_AUTO].value=1;assert(!DO("verify",5));
    stopped();app.fields[F_STATE].observed-=2000;assert(!DO("verify",5));
    stopped();app.connected=0;assert(!DO("verify",5));
    assert(!verifications&&uploads==5&&selections==4);
    const int failures[]={NO_REPLY,LOST_ADS,BAD_FILE,BAD_ACTION,SENT_FIELDS,UNCONFIRMED_FIELDS,
                          ACTIVE_AUTO,ACTIVE_ALIAS,ACTIVE_FLAG,NO_JOB};
    for(size_t i=0;i<sizeof failures/sizeof *failures;i++){
        stopped();mode=failures[i];
        assert(!DO("verify",5)&&verifications==(int)i+1);
        assert(!DO("select",5)&&!DO("upload",0)&&uploads==5&&selections==4);
        restart();state(5,"upload_unknown");
    }
    stopped();mode=NORMAL;
    assert(trial("verify",5,1,0,1));restart();state(5,"uploaded");
    assert(!DO("verify",5)&&!DO("upload",0)&&uploads==5&&selections==4);
    assert(cdl_test(&wf.l,"SELECT selected='' AND ip='192.0.2.44' AND format=2 AND start_serial=12345 FROM wf_trials WHERE id=5"));
    assert(DO("finish",5));
    assert(cdl_test(&wf.l,"SELECT count(*)=5 FROM wf_trials WHERE closed IS NOT NULL"));
    for(int id=6;id<=8;id++){
        stopped();mode=NORMAL;assert(DO("upload",0));
        mode=id==6?DEFAULT_PREFIX:id==7?ZERO_START:SHORT_START;
        assert(!DO("select",id));state(id,"unknown");
        assert(!DO("select",id)&&selections==id-1);
        assert(DO("finish",id));
    }
    /* A pending 0.1.37 upload must keep its old range, including after
       migration and a restart. No selection using the new parameters. */
    assert(cdl_test(&wf.l,"SELECT count(*)=8 FROM wf_trials WHERE start_serial=12345"));
    assert(cdl_exec(&wf.l,"DELETE FROM wf_trials; ALTER TABLE wf_trials DROP COLUMN start_serial;"
        "INSERT INTO wf_trials(id,format,ip,opened,state) VALUES(9,2,'192.0.2.44','T','uploaded')"));
    restart();restart();stopped();
    WfTrial old;assert(wf_trial_get(&old)&&old.id==9&&old.first==1);
    assert(!DO("select",9)&&selections==7);
    int before=verifications;
    assert(cdl_exec(&wf.l,"UPDATE wf_trials SET state='upload_unknown' WHERE id=9"));
    restart();stopped();assert(!DO("verify",9)&&before==verifications);
    assert(cdl_exec(&wf.l,"UPDATE wf_trials SET state='unknown' WHERE id=9"));
    restart();stopped();assert(!DO("recover",9)&&!recoveries);
    assert(DO("finish",9));state(0,"idle");
    mode=NORMAL;
    assert(DO("upload",0));assert(wf_trial_get(&old)&&old.first==12345);
    assert(DO("finish",10));state(0,"idle");
    /* A4 from 0.1.38. Recheck does not choose a job. Only a separate,
       confirmed selection may issue the 10-print request after a restart. */
    assert(cdl_exec(&wf.l,"INSERT INTO wf_trials(id,format,ip,opened,state,start_serial) "
        "VALUES(11,4,'192.0.2.44','T','upload_unknown',12345)"));
    restart();stopped();
    assert(action("{\"action\":\"testverify\",\"testId\":11,\"ip\":\"192.0.2.44\",\"format\":4,\"confirmed\":1}",1));
    restart();stopped();state(11,"uploaded");
    assert(uploads==9&&selections==7&&verifications==before+1);
    assert(!action("{\"action\":\"testselect\",\"testId\":11,\"ip\":\"192.0.2.44\",\"format\":4,\"confirmed\":1}",1));
    assert(action("{\"action\":\"testselect\",\"testId\":11,\"ip\":\"192.0.2.44\",\"format\":4,\"confirmed\":1,\"verified\":1}",1));
    state(11,"selected");
    assert(action("{\"action\":\"testfinish\",\"testId\":11,\"ip\":\"192.0.2.44\",\"format\":4,\"confirmed\":1,\"verified\":1}",1));
    /* A KP4 trial selected on the printer, with lost confirmation in SCADA.
       A new process can recover only by reading exactly that unchanged trial. */
    assert(cdl_exec(&wf.l,"INSERT INTO wf_trials(id,format,ip,opened,state,start_serial) "
        "VALUES(12,2,'192.0.2.44','T','unknown',12345)"));
    restart();stopped();state(12,"unknown");
    assert(!DO("recover",11)&&!trial("recover",12,0,1,1)&&!trial("recover",12,1,0,1)&&!trial("recover",12,1,1,0));
    assert(!action("{\"action\":\"testrecover\",\"testId\":12,\"ip\":\"192.0.2.45\",\"format\":2,\"confirmed\":1,\"verified\":1}",1));
    assert(!action("{\"action\":\"testrecover\",\"testId\":12,\"ip\":\"192.0.2.44\",\"format\":4,\"confirmed\":1,\"verified\":1}",1));
    wf.run.armed=1;assert(!DO("recover",12));wf.run.armed=0;
    app.fields[F_AUTO].value=1;assert(!DO("recover",12));
    stopped();app.fields[F_STATE].observed-=2000;assert(!DO("recover",12));
    stopped();app.connected=0;assert(!DO("recover",12)&&!recoveries);
    const int rejected[]={NO_REPLY,LOST_ADS,BAD_FILE,BAD_ACTION,SENT_FIELDS,UNCONFIRMED_FIELDS,
        ACTIVE_FLAG,NO_JOB,PRINTED,NONEMPTY,FULL_QUEUE,BAD_TOTAL,BAD_PRINTED,NO_DATE,WRONG_PRODUCT,
        UNVERIFIED,FAILED,ZERO_START,SHORT_START,DEFAULT_PREFIX,WRONG_LIMIT};
    for(size_t i=0;i<sizeof rejected/sizeof *rejected;i++){
        stopped();mode=rejected[i];
        assert(!DO("recover",12)&&recoveries==(int)i+1);
        assert(!DO("select",12)&&!DO("upload",0)&&!DO("verify",12)&&uploads==9&&selections==8);
        restart();state(12,"unknown");
    }
    stopped();mode=NORMAL;remaining=0;assert(!DO("recover",12));state(12,"unknown");
    remaining=10;assert(DO("recover",12));restart();state(12,"selected");
    assert(cdl_test(&wf.l,"SELECT selected='46381.5' FROM wf_trials WHERE id=12"));
    assert(!DO("recover",12)&&!DO("select",12)&&!DO("upload",0)&&uploads==9&&selections==8);
    assert(DO("finish",12));state(0,"idle");
    assert(cdl_test(&wf.l,"SELECT next=100000 FROM formats WHERE format=2"));
    assert(cdl_test(&wf.l,"SELECT count(*)=0 FROM wf_boxes"));
    assert(cdl_test(&wf.l,"SELECT count(*)=0 FROM jobs"));
    assert(!action("{\"action\":\"open\",\"format\":2,\"operatorId\":1,\"first\":100000}",1));
    /* Simulate an existing pre-upgrade reservation. */
    Pair old_job[4];int np=json_pairs("{\"action\":\"open\",\"format\":2,\"operatorId\":1,\"first\":100000}",old_job,4);
    assert(np==4&&cdl_action(&wf.l,"open",old_job,np,1));
    stopped();assert(!DO("upload",0)&&uploads==9&&selections==8);
    CdekJob j={0};assert(cdl_active(&wf.l,&j)&&j.first==100000&&j.last==199999);
    cdl_shutdown(&wf.l);
    puts("PASS: isolated 10-print trial, read-only recheck, stopped guards, lost ACK/ADS, stale selection, no replay, USB unchanged");
    return 0;
}
