/* Integration at the worker boundary. No Winspool, DLL or PLC writes.
   Use actual workflow routing, SQLite, label IPC, job selection and status
   guards. Only the child process replies and cached ADS samples are faked. */
#include "../src/app.h"
#include "../src/cdek_host.h"
#include <assert.h>
#include "cdek_auto_status_fixture.h"

enum Failure {
    NONE,BETWEEN_PRINTS,LOST_RESPONSE,BAD_STATUS,OTHER_SELECTION,OTHER_JOB,WRONG_TOTAL,OTHER_FAULT,
    LOST_ADS_DURING_READ,CANCEL_DURING_READ,LOST_ADS_DURING_CHECK,CANCEL_DURING_CHECK,
    BAD_QUEUE,LOST_SPOOL,BAD_SPOOL
};
static enum Failure failure;
static int progress,limit_error,reads,uploads,selections,checks,previews,auto_calls,demo_calls;

/* Patch one part of a complete status response, preserving actual JSON types. */
static void patch_json(char *buf,size_t cap,const char *change){
    sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT json_patch(?1,?2)");
    assert(s);
    sqlite3_bind_text(s,1,buf,-1,SQLITE_TRANSIENT);
    sqlite3_bind_text(s,2,change,-1,SQLITE_STATIC);
    assert(sqlite3_step(s)==SQLITE_ROW&&sqlite3_column_bytes(s,0)<(int)cap);
    copy_s(buf,cap,cdl_text(s,0));
    sqlite3_finalize(s);
}
static int fake_device(const char *exe,const char *action,char *dst,size_t cap,unsigned timeout){
    assert(timeout>0&&sqlite3_get_autocommit(wf.l.db));
    if(!strcmp(exe,"videojet/Videojet")){
        if(!strcmp(action,"testupload 192.0.2.44 CDEK_code128_AUTO 12")){
            ++uploads;
            copy_s(dst,cap,"{\"ok\":true,\"action\":\"testupload\",\"fileVerified\":true}");
            return 1;
        }
        if(!strcmp(action,"testselect 192.0.2.44 CDEK_code128_AUTO 12")){
            ++selections;
            sample_status(dst,cap,0,WF_TEST_FIRST,0);
            patch_json(dst,cap,"{\"action\":\"testselect\",\"fileVerified\":true,\"fieldsSent\":true}");
            return 1;
        }
        assert(!strcmp(action,"status 192.0.2.44"));
        ++reads;
        if(failure==LOST_RESPONSE)return wf_error("no answer");
        sample_status(dst,cap,progress,WF_TEST_FIRST+progress-(progress==10),limit_error);
        if(failure==BETWEEN_PRINTS)patch_json(dst,cap,"{\"allocationPrinted\":4,\"remaining\":6,\"testVerified\":false}");
        if(failure==BAD_STATUS)copy_s(dst,cap,"{\"ok\":true,");
        if(failure==OTHER_SELECTION)patch_json(dst,cap,"{\"selectedAt\":\"46381.6\"}");
        if(failure==OTHER_JOB)patch_json(dst,cap,"{\"job\":\"CDEK_code128\"}");
        if(failure==WRONG_TOTAL)patch_json(dst,cap,"{\"total\":87800011}");
        if(failure==OTHER_FAULT)patch_json(dst,cap,"{\"fault\":\"E1241\",\"flags\":4,\"faultType\":1}");
        if(failure==LOST_ADS_DURING_READ)app.connected=0;
        if(failure==CANCEL_DURING_READ)atomic_store(&wfc.abort_auto,1);
        return 1;
    }
    assert(!strcmp(exe,"labels/Label"));
    if(!strcmp(action,"queues")){
        copy_s(dst,cap,"{\"ok\":true,\"queues\":[\"TSC TE200\"]}");
        return 1;
    }
    FILE *f=fopen("local/cdek/label.bin","rb");CdekLabel label;
    assert(f&&fread(&label,1,sizeof label,f)==sizeof label&&fgetc(f)==EOF&&!ferror(f));fclose(f);
    assert(label.format==2&&label.qty==10&&label.first==12345&&label.last==12354);
    assert(!strcmp(label.printer,"TSC TE200"));
    char err[512];assert(cdlb_validate(&label,err,sizeof err));
    copy_s(dst,cap,"{\"ok\":true}");
    if(!strcmp(action,"autopreview")||!strcmp(action,"demopreview")){
        previews++;
        return 1;
    }
    if(!strcmp(action,"autocheck")||!strcmp(action,"democheck")){
        ++checks;
        if(failure==LOST_ADS_DURING_CHECK)app.connected=0;
        if(failure==CANCEL_DURING_CHECK)atomic_store(&wfc.abort_auto,1);
        return failure==BAD_QUEUE?wf_error("queue unavailable"):1;
    }
    assert(cdl_test(&wf.l,"SELECT count(*)=1 FROM wf_test_labels WHERE state='sending'"));
    if(!strcmp(action,"autoprint")){
        ++auto_calls;
        assert(progress==10);
        assert(cdl_test(&wf.l,"SELECT count(*)=1 FROM wf_test_labels WHERE state='sending'"
            " AND trial=(SELECT id FROM wf_trials WHERE closed IS NULL) AND lag=7"));
    }else{
        assert(!strcmp(action,"demoprint"));++demo_calls;
        assert(cdl_test(&wf.l,"SELECT count(*)=1 FROM wf_test_labels WHERE state='sending' AND trial=0"));
    }
    if(failure==LOST_SPOOL)return wf_error("spool response lost");
    if(failure==BAD_SPOOL)copy_s(dst,cap,"{\"ok\":true,\"spoolId\":0}");
    else copy_s(dst,cap,"{\"ok\":true,\"spoolId\":907}");
    return 1;
}

#define wf_child fake_device
#include "../src/http.h"
#undef wf_child

static void ads(int cut,int running){
    app.connected=1;app.ads_status=5;
    app.fields[F_STATE]=(Reading){.value=running?10:5,.quality=1,.observed=now_ms()};
    app.fields[F_AUTO]=(Reading){.value=running,.quality=1,.observed=now_ms()};
    app.fields[F_TOTAL]=(Reading){.value=3000+cut,.quality=1,.observed=now_ms()};
}
static void restart(void){
    if(wf.l.db)cdl_shutdown(&wf.l);
    memset(&wf,0,sizeof wf);memset(&tea,0,sizeof tea);
    atomic_store(&wfc.abort_auto,0);failure=NONE;
    assert(cdl_init(&wf.l)&&wf_init_tables());
    wf.online=1;assert(!wf.run.armed);
}
static int request(const char *op,int id,int confirmed,int verified,int engineer,int lag){
    char json[512];Pair p[24];
    snprintf(json,sizeof json,"{\"action\":\"%s\",\"testId\":%d,\"format\":2,\"ip\":\"192.0.2.44\","
             "\"printer\":\"TSC TE200\",\"autoView\":%d,\"lag\":%d,\"confirmed\":%d,\"verified\":%d}",
             op,id,id!=0,lag,confirmed,verified);
    int n=json_pairs(json,p,24);assert(n>0);
    atomic_store(&wfc.abort_auto,!strcmp(op,"pause"));
    wf.ok=1;wf.message[0]=0;
    return wf_action(p,n,engineer);
}
#define DO(op,id) request(op,id,1,1,1,7)
static int begin(void){
    WfTrial t;
    ads(0,0);failure=NONE;progress=limit_error=0;
    assert(DO("testupload",0)&&wf_trial_get(&t)&&t.id>0);
    assert(!DO("teauto",t.id));
    assert(DO("testselect",t.id)&&wf_trial_get(&t)&&!strcmp(t.state,"selected"));
    return t.id;
}
static void finish(int id){
    failure=NONE;ads(0,0);assert(!wf.run.armed);
    assert(DO("testfinish",id));
}
static void state(int id,const char *name,int spool){
    sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT state,spool FROM wf_test_labels WHERE trial=?1 ORDER BY id DESC");
    assert(s);sqlite3_bind_int(s,1,id);
    assert(sqlite3_step(s)==SQLITE_ROW&&!strcmp(cdl_text(s,0),name)&&sqlite3_column_int(s,1)==spool);
    if(id)assert(sqlite3_step(s)==SQLITE_DONE);
    sqlite3_finalize(s);
}
static int poll_at(int printed,int fault){
    progress=printed;limit_error=fault;ads(printed,printed<10);
    return te_poll();
}
static void arm(int id){
    assert(DO("teauto",id)&&wf.run.armed&&tea.seen==0);
    state(id,"watching",0);
    assert(!DO("teauto",id)&&!DO("teprint",id)&&!DO("testfinish",id));
}
static void first_final(void){
    int before=auto_calls;
    assert(poll_at(5,0)&&wf.run.armed&&tea.seen==5);
    assert(poll_at(10,1)&&wf.run.armed&&tea.seen==10);
    assert(auto_calls==before);
}
static void reject_replay(int id,const char *phase,int spool){
    int before=auto_calls;
    state(id,phase,spool);restart();state(id,phase,spool);
    ads(0,0);progress=limit_error=0;
    assert(!DO("teauto",id)&&!wf.run.armed);
    assert(auto_calls==before);state(id,phase,spool);
    finish(id);
}
int main(int argc,char **argv){
    assert(argc==2&&chdir(argv[1])==0&&getcwd(app.base,sizeof app.base));
    assert(make_dir("local")&&make_dir("local/cdek"));
    mutex_init(&app.mutex);mutex_init(&wfc.mutex);
    atomic_init(&app.stop,0);atomic_init(&wfc.abort_auto,0);atomic_init(&wfc.busy,0);
    restart();
    /* Independent commissioning sample: no PLC connection, no active
       Videojet job and no production numbering setup. */
    const char *legacy[]={"open","drives","export","upload","select","label","sample","manual","arm","reprint"};
    for(size_t i=0;i<sizeof legacy/sizeof *legacy;++i)assert(!DO(legacy[i],0));
    assert(!request("queues",0,1,1,0,7));
    assert(DO("queues",0)&&strstr(wf.queues,"TSC TE200"));
    assert(DO("tepreview",0)&&wf.labelbmp&&previews==1&&!tea.preview_auto);
    assert(DO("techeck",0)&&checks==1);
    assert(!request("teprint",0,0,1,1,7)&&!request("teprint",0,1,1,0,7));
    assert(!DO("teauto",0));
    failure=BAD_QUEUE;assert(!DO("teprint",0)&&!demo_calls);
    failure=NONE;assert(DO("teprint",0)&&demo_calls==1);state(0,"queued",907);
    assert(!app.connected&&!uploads&&!selections&&!reads&&!auto_calls);
    assert(!wf.run.armed&&!tea.trial.id);
    /* Selected at 0/10. Check all operator and machine gates before arming. */
    int id=begin();
    assert(DO("tepreview",id)&&previews==2&&tea.preview_auto);
    assert(!request("teauto",id,0,1,1,7)&&!request("teauto",id,1,0,1,7));
    assert(!request("teauto",id,1,1,0,7)&&!request("teauto",id,1,1,1,21));
    assert(!DO("teauto",id+1));
    ads(0,1);assert(!DO("teauto",id));
    ads(0,0);app.fields[F_TOTAL].quality=0;assert(!DO("teauto",id));
    ads(0,0);failure=BAD_QUEUE;assert(!DO("teauto",id));
    failure=NONE;progress=1;assert(!DO("teauto",id));progress=0;
    assert(!wf.run.armed&&!auto_calls);
    arm(id);first_final();
    assert(poll_at(10,1)&&!wf.run.armed&&auto_calls==1);
    state(id,"queued",907);
    wf_publish(0);
    assert(wf_json_num(wfc.cache,"$.te.seen")==10&&wf_json_num(wfc.cache,"$.te.cuts")==10);
    assert(wf_json_num(wfc.cache,"$.te.history[0].spool")==907);
    assert(!DO("teauto",id)&&auto_calls==1);
    reject_replay(id,"queued",907);
    assert(uploads==1&&selections==1&&demo_calls==1);
    /* If there is no E1005 yet, a second valid final read also suffices. */
    id=begin();arm(id);
    failure=BETWEEN_PRINTS;
    assert(poll_at(5,0)&&wf.run.armed&&tea.seen==0&&auto_calls==1);
    failure=NONE;
    assert(poll_at(10,0)&&wf.run.armed&&auto_calls==1);
    assert(poll_at(10,0)&&!wf.run.armed&&auto_calls==2);
    reject_replay(id,"queued",907);

    const enum Failure faults[]={LOST_RESPONSE,BAD_STATUS,OTHER_SELECTION,OTHER_JOB,WRONG_TOTAL,
        OTHER_FAULT,LOST_ADS_DURING_READ,CANCEL_DURING_READ,LOST_ADS_DURING_CHECK,
        CANCEL_DURING_CHECK,BAD_QUEUE,LOST_SPOOL,BAD_SPOOL};
    for(size_t i=0;i<sizeof faults/sizeof *faults;i++){
        id=begin();arm(id);first_final();
        int old=auto_calls;
        failure=faults[i];
        assert(!poll_at(10,1)&&!wf.run.armed);
        int submitted=failure==LOST_SPOOL||failure==BAD_SPOOL;
        assert(auto_calls==old+submitted);
        reject_replay(id,submitted?"unknown":"interrupted",0);
    }
    int sent=auto_calls;
    /* Changed ADS epoch, stale or decreasing counters, missing heartbeat,
       rewound print and cancellation each terminate the watcher. */
    for(int k=0;k<8;k++){
        id=begin();arm(id);assert(poll_at(5,0));
        switch(k){
            case 0: ++app.epoch;break;
            case 1: app.fields[F_TOTAL].observed-=2000;break;
            case 2: ads(4,1);break;
            case 3: tea.checked-=16000;break;
            case 4: progress=4;break;
            case 5: ads(21,1);break;
            case 6: atomic_store(&wfc.abort_auto,1);break;
            case 7: assert(cdl_exec(&wf.l,"UPDATE wf_trials SET selected='other' WHERE closed IS NULL"));break;
        }
        assert(!te_poll()&&!wf.run.armed);
        reject_replay(id,"interrupted",0);
    }
    id=begin();arm(id);first_final();DO("pause",id);
    assert(!wf.run.armed);reject_replay(id,"interrupted",0);

    /* Recovery after process termination before submission, and during the
       spool operation when a print may have happened. */
    id=begin();arm(id);first_final();restart();
    reject_replay(id,"interrupted",0);
    id=begin();arm(id);first_final();
    assert(cdl_exec(&wf.l,"UPDATE wf_test_labels SET state='sending' WHERE trial=%d",id));
    restart();reject_replay(id,"unknown",0);
    assert(auto_calls==sent&&demo_calls==1&&uploads==selections);
    assert(cdl_test(&wf.l,"SELECT count(*)=0 FROM jobs"));
    assert(cdl_test(&wf.l,"SELECT count(*)=0 FROM wf_boxes"));
    assert(cdl_test(&wf.l,"SELECT NOT initialized FROM meta"));
    assert(cdl_test(&wf.l,"SELECT count(*)=0 FROM wf_test_labels WHERE state IN ('sending','watching')"));
    cdl_shutdown(&wf.l);
    puts("PASS TE200 standalone and AUTO, exact 10/10, E1005, cancellation, lost status/spool, restart, no duplicate");
    return 0;
}
