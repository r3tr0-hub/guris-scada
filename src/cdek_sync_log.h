#ifndef SCADA_CDEK_SYNC_LOG_H
#define SCADA_CDEK_SYNC_LOG_H

/* Manual, passive export. One copy of the HTTP body and one socket are owned
   by the writer until its response. No workflow queue, PLC or Videojet I/O. */
typedef struct {
    Socket socket;
    size_t bytes;
    char body[];
} CdekSyncLog;
static struct {
    int started;
    atomic_int busy;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
} sync_export;

static int sync_log_valid(const CdekSyncLog *log){
    if(!manual_utf8((const unsigned char*)log->body,log->bytes))return 0;
    /* A private, transient JSON parser. Never open the numbering ledger. */
    const char *sql=
        "SELECT CASE WHEN json_valid(?1) THEN json_type(?1)='object'"
        " AND json_type(?1,'$.schemaVersion')='integer' AND json_extract(?1,'$.schemaVersion')=1"
        " AND json_extract(?1,'$.kind')='cdek-sync'"
        " AND json_type(?1,'$.format')='integer' AND json_extract(?1,'$.format') BETWEEN 1 AND 5"
        " AND NOT EXISTS (SELECT 1 FROM json_each(?1) GROUP BY key"
        " HAVING count(*)>1 OR lower(key) IN ('file','filename','path')) END";
    sqlite3 *db=NULL;sqlite3_stmt *st=NULL;int valid=0;
    if(sqlite3_open(":memory:",&db)==SQLITE_OK&&sqlite3_prepare_v2(db,sql,-1,&st,NULL)==SQLITE_OK
       &&sqlite3_bind_text(st,1,log->body,(int)log->bytes,SQLITE_STATIC)==SQLITE_OK)
        valid=sqlite3_step(st)==SQLITE_ROW&&sqlite3_column_int(st,0)==1;
    sqlite3_finalize(st);if(db)sqlite3_close(db);
    return valid;
}

static int sync_log_save(const CdekSyncLog *log,char path[2400]){
    unsigned char random[16];char hex[33],relative[140],temp[2500];
    if(!random_bytes(random,sizeof(random)))return 0;
    bytes_hex(random,sizeof(random),hex);
    path_join(path,"local/cdek");if(!make_dir(path))return 0;
    snprintf(relative,sizeof(relative),"local/cdek/Sync_%llu_%s.json",(unsigned long long)wall_ms(),hex);
    path_join(path,relative);snprintf(temp,sizeof(temp),"%s.tmp",path);
    FILE *f=file_open(temp,"wbx");if(!f)return 0;
    int ok=fwrite(log->body,1,log->bytes,f)==log->bytes&&fflush(f)==0;
#ifdef _WIN32
    if(ok)ok=_commit(_fileno(f))==0;
#else
    if(ok)ok=fsync(fileno(f))==0;
#endif
    if(fclose(f))ok=0;
    /* Publish the complete file without replacing an earlier export. */
#ifdef _WIN32
    wchar_t a[3000],b[3000];
    if(!MultiByteToWideChar(CP_UTF8,0,temp,-1,a,3000))return 0;
    ok=ok&&MultiByteToWideChar(CP_UTF8,0,path,-1,b,3000)&&MoveFileExW(a,b,MOVEFILE_WRITE_THROUGH);
    if(!ok)_wremove(a);
#else
    ok=ok&&link(temp,path)==0;
    unlink(temp);
#endif
    return ok;
}

static void sync_log_write(CdekSyncLog *log){
    char path[2400];
    if(!sync_log_valid(log))http_message(log->socket,422,"Проверьте формат отчёта синхронизации СДЭК.");
    else if(!sync_log_save(log,path))http_message(log->socket,503,"Не удалось сохранить отчёт в local/cdek.");
    else {
        char text[16000];Buffer b;binit(&b,text,sizeof(text));
        bf(&b,"{\"message\":\"Отчёт синхронизации сохранён\",\"path\":");bj(&b,path);bf(&b,"}");
        http_response(log->socket,200,"application/json; charset=utf-8",(unsigned char*)text,b.used);
    }
    sock_close(log->socket);free(log);
    atomic_store(&sync_export.busy,0);
}
#ifdef _WIN32
static DWORD WINAPI sync_log_entry(LPVOID arg){sync_log_write(arg);return 0;}
#else
static void *sync_log_entry(void *arg){sync_log_write(arg);return NULL;}
#endif
static void sync_log_join(void){
    if(!sync_export.started)return;
#ifdef _WIN32
    WaitForSingleObject(sync_export.thread,INFINITE);CloseHandle(sync_export.thread);
#else
    pthread_join(sync_export.thread,NULL);
#endif
    sync_export.started=0;
}

/* Only the HTTP thread submits and joins. On success it transfers the socket. */
static int sync_log_submit(Socket socket,const unsigned char *body,size_t bytes,int engineer){
    if(!engineer){http_message(socket,403,"Требуется вход инженера");return 0;}
    if(atomic_load(&sync_export.busy)){http_message(socket,409,"Дождитесь сохранения предыдущего отчёта.");return 0;}
    sync_log_join();
    CdekSyncLog *log=malloc(sizeof(*log)+bytes+1);
    if(!log){http_message(socket,503,"Недостаточно памяти.");return 0;}
    log->socket=socket;log->bytes=bytes;memcpy(log->body,body,bytes);log->body[bytes]=0;
    atomic_store(&sync_export.busy,1);
#ifdef _WIN32
    sync_export.thread=CreateThread(NULL,0,sync_log_entry,log,0,NULL);
    sync_export.started=sync_export.thread!=NULL;
#else
    sync_export.started=pthread_create(&sync_export.thread,NULL,sync_log_entry,log)==0;
#endif
    if(sync_export.started)return 1;
    atomic_store(&sync_export.busy,0);free(log);
    http_message(socket,503,"Не удалось запустить сохранение отчёта.");
    return 0;
}
#endif
