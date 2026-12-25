#define CDEK_ARCHIVE_REGRESSION 1
/* SQLite integration tests. Only disposable directories, no hardware or real
 * operators, no access to the SCADA installation's ledger. */
#include "../src/platform.h"
#include "../src/json.h"
#include "../src/cdek_ledger.h"
#include <assert.h>

static CdekLedger station;
static const char zeros[]="{\"a1\":0,\"a2\":0,\"a3\":0,\"a4\":0,\"a5\":0}";
static char json[100000];
#define CHECK(x) do { if(!(x)){fprintf(stderr,"%s:%d: %s (%s)\n",__FILE__,__LINE__,#x,station.error);abort();} } while(0)

static int action(const char *verb,const char *body,int engineer){
    Pair p[16];int n=json_pairs(body,p,16);CHECK(n>=0);
    return cdl_action(&station,verb,p,n,engineer);
}
static int issue(int format,int first){
    char request[128];snprintf(request,sizeof(request),"{\"format\":%d,\"operatorId\":1,\"first\":%d}",format,first);
    return action("open",request,0);
}
static int finish(int id){
    char request[80];snprintf(request,sizeof(request),"{\"id\":%d}",id);
    return action("close",request,0);
}
static int state_json(const char *code,int skip){
    Buffer b;binit(&b,json,sizeof(json));return cdl_json(&station,&b,code,skip);
}
static void expect(int initialized,int review,int a2){
    CdlState st;CHECK(cdl_state(&station,&st));
    CHECK(st.initialized==initialized&&st.review==review&&st.next[1]==a2);
}
static void clean(void){
    cdl_shutdown(&station);
    remove(CDL_MAIN);remove(CDL_GUARD);
    remove(CDL_ROOT "ledger.lock");remove(CDL_ROOT "import.sqlite3");remove(CDL_ROOT "control.json");
}
static void setup_and_issuance(void){
    CdekJob job,attempt,second;
    CdekLedger other;
    CHECK(cdl_init(&station));CHECK(!cdl_init(&other));
    CHECK(!cdl_active(&station,&job));CHECK(!issue(2,0));expect(0,0,0);
    CHECK(!action("setup",zeros,0));CHECK(!action("setup","{\"a1\":200}",1));
    CHECK(!action("setup","{\"a1\":3,\"a2\":700,\"a3\":80,\"a4\":0,\"a5\":-1}",1));expect(0,0,0);
    CHECK(action("setup","{\"a1\":999900000,\"a2\":\"000000000\",\"a3\":0,\"a4\":999900001,\"a5\":1000000000}",1));
    CHECK(!action("setup",zeros,1));CHECK(!action("review",zeros,1));expect(1,0,0);
    CHECK(!issue(0,0)&&!issue(1,0)&&!issue(4,999900001)&&!issue(5,1000000000));
    CHECK(issue(1,999900000));CHECK(cdl_active(&station,&job)&&job.last==999999999);
    CHECK(finish(job.id));CHECK(!issue(1,1000000000)&&!issue(1,0));
    CHECK(!action("operator","{\"id\":1,\"active\":1,\"name\":\"First\"}",0));
    CHECK(action("operator","{\"id\":1,\"active\":1,\"name\":\"First\"}",1));
    CHECK(action("operator","{\"id\":0,\"active\":1,\"name\":\"Fifth\"}",1));
    CHECK(!action("operator","{\"id\":0,\"active\":1,\"name\":\"Fifth\"}",1));
    CHECK(issue(2,0));CHECK(!issue(2,0)&&!issue(2,100000)&&!issue(3,0));expect(1,0,100000);
    CHECK(cdl_active(&station,&job)&&job.line==4&&job.first==0&&job.last==99999&&!strcmp(job.status,"pending"));
    CHECK(action("operator","{\"id\":1,\"active\":0,\"name\":\"Renamed\"}",1));
    CHECK(state_json("[P12]16000000000",0)&&strstr(json,"\"operator\":\"First\""));
    CHECK(state_json("[p12]16000099999\n",0)&&strstr(json,"\"history\":[{"));
    CHECK(state_json("[P12]16000100000",0)&&strstr(json,"\"history\":[]"));
    CHECK(!state_json("[P12]17000000000",0)&&!state_json("1",0));
    CHECK(cdl_export_begin(&station,job.id,&attempt)&&attempt.attempt==1);
    CHECK(!cdl_export_begin(&station,job.id,&second)&&!finish(job.id));
    CHECK(cdl_export_end(&station,&attempt,0,"USB removed"));
    CHECK(cdl_active(&station,&job)&&!strcmp(job.status,"failed"));
    CHECK(cdl_export_begin(&station,job.id,&second)&&second.first==0&&second.attempt==2);
    CHECK(!cdl_export_end(&station,&attempt,1,NULL));
    CHECK(!cdl_export_end(&station,&second,1,NULL));
    CHECK(cdl_active(&station,&job)&&!strcmp(job.status,"failed"));
    CHECK(cdl_export_begin(&station,job.id,&second)&&second.first==0&&second.attempt==3);
    memset(second.sha256,'a',64);second.sha256[64]=0;
    CHECK(cdl_export_end(&station,&second,1,NULL));CHECK(!cdl_export_begin(&station,job.id,&attempt));
    cdl_shutdown(&station);CHECK(cdl_init(&station));expect(1,0,100000);
    CHECK(cdl_active(&station,&job)&&!strcmp(job.status,"ok")&&!strcmp(job.sha256,second.sha256));
    CHECK(finish(job.id));CHECK(!finish(job.id)&&!cdl_export_begin(&station,job.id,&attempt));
    CHECK(!issue(2,100000)); /* previously hidden */
    CHECK(action("operator","{\"id\":1,\"active\":1,\"name\":\"Renamed\"}",1));
    CHECK(issue(3,0));CHECK(state_json("000000031",0)&&strstr(json,"\"operator\":\"First\"")&&strstr(json,"\"operator\":\"Renamed\""));
    CHECK(cdl_active(&station,&job)&&job.format==3&&job.first==0);
    CHECK(cdl_export_begin(&station,job.id,&second));
    cdl_shutdown(&station);CHECK(cdl_init(&station));
    CHECK(cdl_active(&station,&job)&&!strcmp(job.status,"failed")&&job.first==0);
    CHECK(!cdl_export_end(&station,&second,1,NULL));CHECK(finish(job.id));
    CHECK(!issue(2,0)&&issue(2,100000));expect(1,0,200000);
    CHECK(cdl_active(&station,&job)&&job.first==100000&&job.last==199999);
    CHECK(finish(job.id));
    CHECK(!cdl_exec(&station,"UPDATE formats SET next=0 WHERE format=2"));
    CHECK(!cdl_exec(&station,"UPDATE jobs SET closed=NULL WHERE id=2"));
    CHECK(!cdl_exec(&station,"DELETE FROM jobs"));
    clean();
}
static void restore_and_rollback(void){
    CdekJob job;
    CHECK(cdl_init(&station));CHECK(action("setup",zeros,1));CHECK(issue(2,0));
    CHECK(cdl_exec(&station,"CREATE TABLE wf_profiles(format INTEGER PRIMARY KEY,config TEXT NOT NULL);"
        "INSERT INTO wf_profiles VALUES(2,'{\"lag\":7}');"
        "CREATE TABLE wf_boxes(id INTEGER PRIMARY KEY,job,first,last,created,body BLOB,state,spool,attempts);"
        "INSERT INTO wf_boxes VALUES(9,1,1,250,'2026-01-03',X'0000ff05','queued',99,1);"
        "CREATE TABLE wf_position(job INTEGER PRIMARY KEY,first);INSERT INTO wf_position VALUES(1,251)"));
    CHECK(action("backup","{}",1));char saved[160];copy_s(saved,sizeof(saved),station.lastBackup);
    CHECK(cdl_active(&station,&job)&&finish(job.id));CHECK(issue(2,100000));
    CHECK(cdl_active(&station,&job));int old_id=job.id;
    CHECK(cdl_exec(&station,"DELETE FROM wf_profiles;DELETE FROM wf_boxes;DELETE FROM wf_position"));
    cdl_shutdown(&station);CHECK(remove(CDL_MAIN)==0);
    CHECK(!cdl_init(&station)); /* Losing only the main file never starts a fresh station. */
    CHECK(rename(saved,CDL_MAIN)==0);CHECK(cdl_init(&station));expect(1,1,200000);
    CHECK(!cdl_active(&station,&job)&&!issue(2,100000));
    CHECK(cdl_test(&station,"SELECT json_extract(config,'$.lag')=7 FROM wf_profiles WHERE format=2"));
    CHECK(cdl_test(&station,"SELECT hex(body)='0000FF05' AND spool=99 FROM wf_boxes WHERE id=9"));
    CHECK(cdl_test(&station,"SELECT first=251 FROM wf_position WHERE job=1"));
    CHECK(!action("review",zeros,1));
    CHECK(action("review","{\"a1\":0,\"a2\":200000,\"a3\":0,\"a4\":0,\"a5\":0}",1));expect(1,0,200000);
    CHECK(!cdl_active(&station,&job));CHECK(issue(2,200000));expect(1,0,300000);
    CHECK(cdl_active(&station,&job)&&job.id>old_id&&!finish(old_id)&&finish(job.id));
    /* Failure in guard update must roll back both the new job and its number. */
    CHECK(cdl_exec(&station,"CREATE TRIGGER guard.fail BEFORE UPDATE ON floors WHEN NEW.slot=2 BEGIN SELECT RAISE(ABORT,'test'); END"));
    CHECK(!issue(2,300000));expect(1,0,300000);CHECK(!cdl_active(&station,&job));
    CHECK(cdl_exec(&station,"DROP TRIGGER guard.fail"));
    for(int i=0;i<34;i++){
        CHECK(issue(3,i*100000));CHECK(cdl_active(&station,&job)&&finish(job.id));
    }
    CHECK(state_json("",0)&&strstr(json,"\"more\":true"));
    CHECK(state_json("",30)&&strstr(json,"\"more\":false"));
    cdl_shutdown(&station);CHECK(remove(CDL_GUARD)==0);CHECK(cdl_init(&station));expect(1,1,300000);
    CHECK(!issue(2,300000));
    clean();
}

static void legacy(int version){
    sqlite3 *db=NULL;CHECK(sqlite3_open(CDL_ROOT "import.sqlite3",&db)==SQLITE_OK);
    char *sql=sqlite3_mprintf(
        "PRAGMA user_version=%d;"
        "CREATE TABLE meta(singleton,station,revision,initialized,review);INSERT INTO meta VALUES(1,'old-01',123,1,1);"
        "CREATE TABLE formats(format,next);INSERT INTO formats VALUES(1,11),(2,200000),(3,33),(4,44),(5,55);"
        "CREATE TABLE operators(id,name,active);INSERT INTO operators VALUES(1,'Current',1),(2,'Hidden',0);"
        "CREATE TABLE jobs(id,line,format,operator_id,operator_name,first,last,opened,closed,status,attempt,error,exported%s);"
        "INSERT INTO jobs(id,line,format,operator_id,operator_name,first,last,opened,closed,status,attempt,error,exported)"
        " VALUES(12,5,2,2,'Old Name',0,99999,'2026-01-03','2026-01-04','ok',1,'','2026-01-03'),"
        "(15,4,2,1,'Current',100000,199999,'2026-02-01',NULL,'writing',1,'','');"
        "CREATE TABLE checks(id,checked_at,kind,start_numbers);INSERT INTO checks VALUES(1,'2026-01-01','setup','[0,0,0,0,0]');",
        version,version==1?",batch":version==3?",sha256 TEXT DEFAULT ''":"");
    CHECK(sqlite3_exec(db,sql,NULL,NULL,NULL)==SQLITE_OK);sqlite3_free(sql);
    if(version==3)CHECK(sqlite3_exec(db,"UPDATE jobs SET sha256=lower(hex(zeroblob(32))) WHERE id=12",NULL,NULL,NULL)==SQLITE_OK);
    sqlite3_close(db);
}
static void transfer(int version){
    CHECK(cdl_init(&station));CHECK(!action("import","{}",1));legacy(version);
    CHECK(cdl_exec(&station,"CREATE TABLE wf_profiles(format INTEGER PRIMARY KEY,config TEXT NOT NULL);"
        "INSERT INTO wf_profiles VALUES(2,'unchanged')"));
    CHECK(!action("setup",zeros,1));
    if(version==3){
        FILE *f=fopen(CDL_ROOT "control.json","wb");CHECK(f);
        fputs("{\"Station\":\"wrong\",\"Revision\":124,\"Next\":[11,300000,33,44,55]}",f);fclose(f);
        CHECK(!action("import","{}",1));expect(0,0,0);
        f=fopen(CDL_ROOT "control.json","wb");CHECK(f);
        fputs("{\"Station\":\"old-01\",\"Revision\":124,\"Next\":[11,300000,33,44,55]}",f);fclose(f);
    }
    CHECK(action("import","{}",1));
    expect(1,1,version==3?300000:200000);
    CHECK(!issue(2,200000)&&!action("import","{}",1));
    CHECK(state_json("[P12]16000000012",0)&&strstr(json,"\"line\":5")&&strstr(json,"Old Name")&&strstr(json,"Hidden"));
    if(version==3)CHECK(strstr(json,"0000000000000000000000000000000000000000000000000000000000000000"));
    CHECK(!action("review",zeros,1));
    CHECK(action("review","{\"a1\":11,\"a2\":300000,\"a3\":33,\"a4\":44,\"a5\":55}",1));
    CHECK(!action("import","{}",1));CHECK(issue(2,300000));
    CHECK(cdl_test(&station,"SELECT count(*)=1 FROM jobs WHERE id=15 AND closed IS NOT NULL AND status='failed'"));
    CHECK(cdl_test(&station,"SELECT count(*)=2 FROM checks"));
    CHECK(cdl_test(&station,"SELECT config='unchanged' FROM wf_profiles WHERE format=2"));
    clean();
}
static void damaged(void){
    CHECK(cdl_init(&station));legacy(3);
    sqlite3 *db=NULL;CHECK(sqlite3_open(CDL_ROOT "import.sqlite3",&db)==SQLITE_OK);
    CHECK(sqlite3_exec(db,"UPDATE jobs SET first=90000,last=189999 WHERE id=15",NULL,NULL,NULL)==SQLITE_OK);
    sqlite3_close(db);
    CHECK(!action("import","{}",1));expect(0,0,0);
    CHECK(cdl_test(&station,"SELECT count(*)=0 FROM jobs"));
    CHECK(cdl_test(&station,"SELECT count(*)=4 FROM operators"));
    clean();
    CHECK(cdl_init(&station));CHECK(action("setup",zeros,1));
    CHECK(cdl_exec(&station,"DROP TRIGGER advance_counter"));
    CHECK(!issue(2,0));expect(1,0,0);
    cdl_shutdown(&station);CHECK(!cdl_init(&station));clean();
}
int main(void){
    char root[]="/tmp/scada-cdek-XXXXXX";
    CHECK(mkdtemp(root));CHECK(!chdir(root));CHECK(!mkdir("local",0700)&&!mkdir("local/cdek",0700));
    setup_and_issuance();restore_and_rollback();
    for(int v=1;v<=3;v++)transfer(v);
    damaged();
    CHECK(!rmdir("local/cdek")&&!rmdir("local")&&!chdir("/")&&!rmdir(root));
    puts("CDEK ledger, transfer, guard and USB lifecycle OK");
    return 0;
}
