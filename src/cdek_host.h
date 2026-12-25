#ifndef SCADA_CDEK_HOST_H
#define SCADA_CDEK_HOST_H
/* Calls in this file run only on the CDEK worker. No shell, external command
   lines, user-supplied paths or driver calls on the HTTP/ADS threads. */
#include "cdek_ledger.h"
#include "cdek_label.h"

typedef struct {
    CdekLabel label;
    char ip[16],job[61];
    int lag;
} WfProfile;
typedef struct { int total,epoch,ok; } WfAds;
typedef struct {
    int armed,first,job,base_count,last_count,base_total,last_total,epoch;
    char selection[96];
    uint64_t checked;
} WfTrack;
typedef struct {
    Mutex mutex;
    atomic_int busy,abort_auto;
    Pair p[32];
    int n,engineer;
    char cache[524288],action[40];
    unsigned tick;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
    int started;
} WfChannel;
typedef struct {
    CdekLedger l;
    WfProfile profiles[5];
    WfTrack run;
    int online,format,ok,offset,shown,observed;
    uint64_t poll,observedAt;
    char message[640],search[80],vjson[8192],videoIp[16],queues[32768],drives[8192];
    unsigned bmp,labelbmp;
} WfState;
static WfChannel wfc;
static WfState wf;
#define WF_TEST_JOB "CDEK_code128_AUTO"
#define WF_TEST_FIRST 12345
static int wf_test_name(const char *s){
    return s&&(!sqlite3_stricmp(s,WF_TEST_JOB)||!sqlite3_stricmp(s,WF_TEST_JOB ".ciff"));
}
static int wf_error(const char *msg){
    wf.ok=0;copy_s(wf.message,sizeof(wf.message),msg);return 0;
}
static void wf_stop(const char *why){
    wf.run.armed=0;
    if(why)wf_error(why);
}
static int wf_ascii(const char *x,int min,int max,int kind){
    if(!x||(int)strlen(x)<min||(int)strlen(x)>max)return 0;
    for(;*x;x++){
        if(*x>='0'&&*x<='9')continue;
        if(kind==1&&*x=='.')continue;
        if(kind==2&&((*x>='a'&&*x<='z')||(*x>='A'&&*x<='Z')||*x=='_'||*x=='-'))continue;
        if(kind==3&&((*x>='a'&&*x<='f')||(*x>='A'&&*x<='F')||*x=='-'))continue;
        return 0;
    }
    return 1;
}
static int wf_ip(const char *s){
    struct in_addr a;
    return wf_ascii(s,7,15,1)&&inet_pton(AF_INET,s,&a)==1&&a.s_addr!=0&&a.s_addr!=INADDR_NONE;
}
static int wf_json_val(const char *json,const char *path,char *dst,int cap){
    sqlite3_stmt *st=NULL; int ok=0;
    *dst=0;
    if(sqlite3_prepare_v2(wf.l.db,"SELECT json_extract(?1,?2)",-1,&st,NULL)==SQLITE_OK){
        sqlite3_bind_text(st,1,json,-1,SQLITE_STATIC);
        sqlite3_bind_text(st,2,path,-1,SQLITE_STATIC);
        if(sqlite3_step(st)==SQLITE_ROW&&sqlite3_column_type(st,0)!=SQLITE_NULL&&sqlite3_column_bytes(st,0)<cap){
            copy_s(dst,cap,(const char*)sqlite3_column_text(st,0));ok=1;
        }
    }
    sqlite3_finalize(st);return ok;
}
static int wf_json_num(const char *json,const char *path){
    char num[64];
    return wf_json_val(json,path,num,sizeof(num))?cdl_number(num):-1;
}
static int wf_machine_stopped(void){
    lock(&app.mutex);
    int ok=engineering_ready(now_ms());
    unlock(&app.mutex);
    return ok;
}
static int wf_child(const char *exe,const char *args,char *out,size_t cap,unsigned timeout){
    out[0]=0;
#ifdef _WIN32
    int trial=!strcmp(exe,"videojet/Videojet")&&
        (!strncmp(args,"testselect ",11)||!strncmp(args,"testupload ",11)||
         !strncmp(args,"testverify ",11)||!strncmp(args,"testrecover ",12));
    if(trial&&!wf_machine_stopped())return wf_error("Для испытания требуется остановленная КП4.");
    char utf[2600];wchar_t file[2600],cmd[3500],dir[2200],argv[512];
    snprintf(utf,sizeof(utf),"%s/workflows/%s.exe",app.base,exe);
    if(!MultiByteToWideChar(CP_UTF8,0,utf,-1,file,2600)||
       !MultiByteToWideChar(CP_UTF8,0,app.base,-1,dir,2200))return wf_error("Слишком длинный путь.");
    for(wchar_t *c=file;*c;c++)if(*c==L'/')*c=L'\\';
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,args,-1,argv,512))return wf_error("Недопустимые аргументы.");
    swprintf(cmd,3500,L"\"%ls\" %ls",file,argv);
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
    HANDLE rd=NULL,wr=NULL;
    if(!CreatePipe(&rd,&wr,&sa,65536))return wf_error("Нет канала связи с модулем.");
    SetHandleInformation(rd,HANDLE_FLAG_INHERIT,0);
    HANDLE nil=CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,NULL);
    STARTUPINFOW si={0};PROCESS_INFORMATION pi={0};si.cb=sizeof(si);si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdOutput=wr;si.hStdError=nil;si.hStdInput=nil;
    HANDLE group=CreateJobObjectW(NULL,NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim={0};
    lim.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    int started=group&&SetInformationJobObject(group,JobObjectExtendedLimitInformation,&lim,sizeof(lim))&&
      CreateProcessW(file,cmd,NULL,NULL,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED,NULL,dir,&si,&pi);
    CloseHandle(wr);if(nil!=INVALID_HANDLE_VALUE)CloseHandle(nil);
    if(!started){if(group)CloseHandle(group);CloseHandle(rd);return wf_error("Модуль недоступен. Проверьте комплектность папки workflows.");}
    int attached=AssignProcessToJobObject(group,pi.hProcess)&&ResumeThread(pi.hThread)!=(DWORD)-1;
    CloseHandle(pi.hThread);
    if(!attached)TerminateProcess(pi.hProcess,1);
    uint64_t until=now_ms()+timeout;
    DWORD status=WAIT_TIMEOUT;size_t used=0;int interrupted=0;
    while(attached&&!atomic_load(&app.stop)&&now_ms()<until){
        status=WaitForSingleObject(pi.hProcess,50);
        if(trial&&!wf_machine_stopped()){interrupted=1;break;}
        DWORD avail=0,got=0;
        while(PeekNamedPipe(rd,NULL,0,NULL,&avail,NULL)&&avail){
            if(avail>=cap-used||!ReadFile(rd,out+used,avail,&got,NULL)||!got){attached=0;break;}
            used+=got;
        }
        if(status!=WAIT_TIMEOUT)break;
    }
    CloseHandle(group);CloseHandle(rd);CloseHandle(pi.hProcess);out[used]=0;
    if(interrupted)return wf_error("КП4 вышла из останова или потеряна связь. Результат неизвестен. Сверьте Videojet.");
    if(!attached||status!=WAIT_OBJECT_0)return wf_error("Модуль не ответил вовремя. Результат неизвестен. Проверьте устройство перед повтором.");
    if(wf_json_num(out,"$.ok")!=1){
        char err[600];wf_json_val(out,"$.error",err,sizeof(err));return wf_error(err[0]?err:"Нет подтверждения операции. Проверьте устройство.");
    }
    return 1;
#else
    (void)exe;(void)args;(void)cap;(void)timeout;
    return wf_error("Для оборудования нужна сборка Windows.");
#endif
}
static WfAds wf_ads(void){
    WfAds x={0};lock(&app.mutex);
    Reading r=app.fields[F_TOTAL];
    x.ok=app.connected&&app.ads_status==5&&r.quality&&now_ms()-r.observed<=1500&&r.value>=0&&r.value<=INT_MAX;
    if(x.ok)x.total=(int)r.value;
    x.epoch=app.epoch;unlock(&app.mutex);return x;
}
static void wf_defaults(void){
    const int qty[]={220,250,500,500,2000};
    for(int k=0;k<5;k++){
        WfProfile *v=&wf.profiles[k];memset(v,0,sizeof(*v));
        v->label.format=k+1;v->label.qty=qty[k];
        snprintf(v->label.title,sizeof(v->label.title),"Пакет курьерский Эконом А%d (белый)",k+1);
        copy_s(v->job,sizeof(v->job),"CDEK_code128");
    }
}
/* Private deployment defaults are optional. Never overwrite imported staff or
   saved profiles and never load counters or commands from this file. */
static void wf_site(void){
    char json[8192],key[48],value[170];
    FILE *f=fopen("workflows/private.json","rb");if(!f)return;
    size_t n=fread(json,1,sizeof(json)-1,f);int valid=feof(f)&&!ferror(f);
    fclose(f);if(!valid)return;
    json[n]=0;
    for(int k=0;k<5;k++){
        WfProfile *v=&wf.profiles[k];
        if(wf_json_val(json,"$.ip",value,sizeof(value))&&wf_ip(value))copy_s(v->ip,sizeof(v->ip),value);
        wf_json_val(json,"$.maker",v->label.maker,sizeof(v->label.maker));
        snprintf(key,sizeof(key),"$.sku[%d]",k);
        wf_json_val(json,key,v->label.sku,sizeof(v->label.sku));
    }
    CdlState st;
    if(!cdl_state(&wf.l,&st)||st.initialized||st.review)return;
    for(int k=0;k<4;k++){
        snprintf(key,sizeof(key),"$.operators[%d]",k);
        if(wf_json_val(json,key,value,sizeof(value))&&*value)
            cdl_exec(&wf.l,"UPDATE operators SET name=%Q WHERE id=%d AND name='Оператор %d' AND length(%Q)<=48",value,k+1,k+1,value);
    }
}
static void wf_jobs(Buffer *b){
    bf(b,"[");
#ifdef _WIN32
    WIN32_FIND_DATAW f;
    HANDLE h=FindFirstFileW(L"local/cdek/jobs/*.ciff",&f);int n=0;
    if(h!=INVALID_HANDLE_VALUE){
        do{
            if(f.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
            char name[72];
            if(!WideCharToMultiByte(CP_UTF8,0,f.cFileName,-1,name,sizeof(name),NULL,NULL))continue;
            char *dot=strrchr(name,'.');if(!dot)continue;*dot=0;
            if(wf_ascii(name,1,60,2)&&!wf_test_name(name)){if(n++)bf(b,",");bj(b,name);}
        }while(n<100&&FindNextFileW(h,&f));
        FindClose(h);
    }
#endif
    bf(b,"]");
}
static int wf_trial_init(void){
    if(!cdl_exec(&wf.l,
        "CREATE TABLE IF NOT EXISTS wf_trials("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,format INTEGER NOT NULL CHECK(format BETWEEN 1 AND 5),"
        "ip TEXT NOT NULL,opened TEXT NOT NULL,closed TEXT,selected TEXT NOT NULL DEFAULT '',"
        "state TEXT NOT NULL CHECK(state IN ('upload_unknown','uploaded','unknown','selected'))) STRICT;"
        "CREATE UNIQUE INDEX IF NOT EXISTS one_trial ON wf_trials((1)) WHERE closed IS NULL;"))
        return wf_error(wf.l.error);
    /* Earlier trials always started at 1. Never reinterpret an open one
       as the new non-default counter test, even after an interrupted upload. */
    if(!cdl_test(&wf.l,"SELECT EXISTS(SELECT 1 FROM pragma_table_info('wf_trials') WHERE name='start_serial')")&&
       !cdl_exec(&wf.l,"ALTER TABLE wf_trials ADD COLUMN start_serial INTEGER NOT NULL DEFAULT 1"))
        return wf_error(wf.l.error);
    return 1;
}
static int wf_init_tables(void){
    if(!wf_trial_init())return 0;
    wf_defaults();wf_site();
    if(!cdl_exec(&wf.l,
        "CREATE TABLE IF NOT EXISTS wf_profiles(format INTEGER PRIMARY KEY,config TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS wf_boxes(id INTEGER PRIMARY KEY,job INTEGER NOT NULL,"
        "first INTEGER NOT NULL,last INTEGER NOT NULL,created TEXT NOT NULL,body BLOB NOT NULL,"
        "state TEXT NOT NULL,spool INTEGER NOT NULL DEFAULT 0,attempts INTEGER NOT NULL DEFAULT 1,"
        "UNIQUE(job,first));"
        "CREATE INDEX IF NOT EXISTS wf_job ON wf_boxes(job,last);"
        "CREATE TABLE IF NOT EXISTS wf_position(job INTEGER PRIMARY KEY,first INTEGER NOT NULL);"
        "UPDATE wf_boxes SET state='unknown' WHERE state='sending'"))return wf_error(wf.l.error);
    sqlite3_stmt *s=NULL;
    if(sqlite3_prepare_v2(wf.l.db,"SELECT format,config FROM wf_profiles",-1,&s,NULL)!=SQLITE_OK)return 0;
    while(sqlite3_step(s)==SQLITE_ROW){
        int fmt=sqlite3_column_int(s,0);if(fmt<1||fmt>5)continue;
        WfProfile *v=&wf.profiles[fmt-1];const char *j=(const char*)sqlite3_column_text(s,1);
        if(!j)continue;
        v->lag=wf_json_num(j,"$.lag");v->label.qty=wf_json_num(j,"$.qty");
        wf_json_val(j,"$.ip",v->ip,sizeof(v->ip));wf_json_val(j,"$.job",v->job,sizeof(v->job));
#define WF_READ(k) wf_json_val(j,"$." #k,v->label.k,sizeof(v->label.k))
        WF_READ(printer);WF_READ(sku);WF_READ(title);WF_READ(maker);WF_READ(lot);
        WF_READ(date);WF_READ(packer);WF_READ(inspector);WF_READ(shift);
#undef WF_READ
    }
    sqlite3_finalize(s);return 1;
}
static void wf_profile_json(Buffer *b,WfProfile *v){
    bf(b,"{\"format\":%d,\"lag\":%d,\"qty\":%d,\"ip\":",v->label.format,v->lag,v->label.qty);bj(b,v->ip);
    bf(b,",\"job\":");bj(b,v->job);
#define WF_FIELD(k) bf(b,",\"" #k "\":");bj(b,v->label.k)
    WF_FIELD(printer);WF_FIELD(sku);WF_FIELD(title);WF_FIELD(maker);WF_FIELD(lot);
    WF_FIELD(date);WF_FIELD(packer);WF_FIELD(inspector);WF_FIELD(shift);
#undef WF_FIELD
    bf(b,"}");
}
static int wf_save(Pair *p,int n,int engineer){
    int f=cdl_number(pair_get(p,n,"format"));if(f<1||f>5)return wf_error("Не указан формат.");
    WfProfile v=wf.profiles[f-1];
    const char *job=pair_get(p,n,"job"),*ip=pair_get(p,n,"ip");
    if(wf_test_name(job))return wf_error("Для AUTO откройте «Тест 10 пакетов». Это отдельный шаблон.");
    if(!wf_ascii(job,1,60,2)||!ip||(*ip&&!wf_ip(ip)))return wf_error("Проверьте IPv4 и имя CIFF без расширения.");
    if(!engineer&&(strcmp(ip,v.ip)||strcmp(job,v.job)))return wf_error("Адрес и имя задания задаёт инженер.");
    v.lag=cdl_number(pair_get(p,n,"lag"));v.label.qty=cdl_number(pair_get(p,n,"qty"));
    if(v.lag<0||v.lag>20||v.label.qty<1||v.label.qty>100000)return wf_error("Поправка 0–20, в коробе 1–100 000 пакетов.");
    copy_s(v.ip,sizeof(v.ip),ip);copy_s(v.job,sizeof(v.job),job);
#define WF_INPUT(k) do{const char *s=pair_get(p,n,#k);if(!s||strlen(s)>=sizeof(v.label.k))return wf_error("Проверьте длину полей этикетки.");copy_s(v.label.k,sizeof(v.label.k),s);}while(0)
    WF_INPUT(printer);WF_INPUT(sku);WF_INPUT(title);WF_INPUT(maker);WF_INPUT(lot);
    WF_INPUT(date);WF_INPUT(packer);WF_INPUT(inspector);WF_INPUT(shift);
#undef WF_INPUT
    char json[5000];Buffer b;binit(&b,json,sizeof(json));wf_profile_json(&b,&v);
    if(b.failed||!cdl_exec(&wf.l,"INSERT OR REPLACE INTO wf_profiles VALUES(%d,%Q)",f,json))return wf_error("Не удалось сохранить параметры.");
    if(strcmp(v.ip,wf.profiles[f-1].ip)||strcmp(v.job,wf.profiles[f-1].job)){wf.vjson[0]=0;wf.bmp=0;}
    wf.profiles[f-1]=v;wf.labelbmp=0;wf.observedAt=0;wf.format=f;return 1;
}
#endif
