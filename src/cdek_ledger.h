#ifndef SCADA_CDEK_LEDGER_H
#define SCADA_CDEK_LEDGER_H

#include "platform.h"
#include "json.h"
#include "../vendor/sqlite/sqlite3.h"
#ifndef _WIN32
#include <sys/file.h>
#endif

/*
 * Calls are serialized by the workflow worker/mutex. Never hold an ADS lock
 * here. An instance lock protects startup recovery from another running SCADA.
 * Main and guard are attached databases on the same volume, BOTH in DELETE
 * journal mode. SQLite's super-journal commits them together. A guard mismatch,
 * an imported backup or a missing guard requires a manual high-water review.
 */
#define CDL_ROOT "local/cdek/"
#define CDL_MAIN CDL_ROOT "ledger.sqlite3"
#define CDL_GUARD CDL_ROOT "guard.sqlite3"
#define CDL_LIMIT 1000000000
#define CDL_SIZE 100000
typedef struct {
    sqlite3 *db;
    char error[384], lastBackup[160];
#ifdef _WIN32
    HANDLE lease;
#else
    int lease;
#endif
    int locked;
} CdekLedger;
typedef struct {int id,line,format,first,last,attempt;char status[16],sha256[65];} CdekJob;
typedef struct {int initialized,review,next[5];} CdlState;

static int cdl_fail(CdekLedger *l,const char *s){
    copy_s(l->error,sizeof(l->error),s);
    return 0;
}
static int cdl_sql_error(CdekLedger *l){
    return cdl_fail(l,l->db?sqlite3_errmsg(l->db):"База СДЭК недоступна");
}
static int cdl_exec(CdekLedger *l,const char *fmt,...){
    va_list a;va_start(a,fmt);char *sql=sqlite3_vmprintf(fmt,a);va_end(a);
    if(!sql)return cdl_fail(l,"Недостаточно памяти для базы СДЭК");
    int rc=sqlite3_exec(l->db,sql,NULL,NULL,NULL);
    sqlite3_free(sql);
    return rc==SQLITE_OK||cdl_sql_error(l);
}
static sqlite3_stmt *cdl_stmt(CdekLedger *l,const char *sql){
    sqlite3_stmt *st=NULL;
    if(sqlite3_prepare_v2(l->db,sql,-1,&st,NULL)!=SQLITE_OK)cdl_sql_error(l);
    return st;
}
static const char *cdl_text(sqlite3_stmt *s,int i){
    const unsigned char *p=sqlite3_column_text(s,i);
    return p?(const char*)p:"";
}
static int cdl_test(CdekLedger *l,const char *sql){
    sqlite3_stmt *s=cdl_stmt(l,sql);if(!s)return 0;
    int rc=sqlite3_step(s);
    int ok=rc==SQLITE_ROW&&sqlite3_column_int(s,0)==1;
    if(rc!=SQLITE_ROW&&rc!=SQLITE_DONE)cdl_sql_error(l);
    sqlite3_finalize(s);return ok;
}
static int cdl_integrity(CdekLedger *l,const char *sql){
    sqlite3_stmt *s=cdl_stmt(l,sql);if(!s)return 0;
    int ok=sqlite3_step(s)==SQLITE_ROW&&!strcmp(cdl_text(s,0),"ok");
    sqlite3_finalize(s);return ok||cdl_fail(l,"Не пройдена проверка целостности базы СДЭК");
}
static int cdl_rollback(CdekLedger *l){
    if(l->db&&!sqlite3_get_autocommit(l->db))sqlite3_exec(l->db,"ROLLBACK",NULL,NULL,NULL);
    return 0;
}
static int cdl_changed(CdekLedger *l,const char *why){
    return sqlite3_changes(l->db)==1||cdl_fail(l,why);
}
static int cdl_exists(const char *path){
#ifdef _WIN32
    DWORD attr=GetFileAttributesA(path);
    if(attr!=INVALID_FILE_ATTRIBUTES)return 1;
    return GetLastError()==ERROR_FILE_NOT_FOUND?0:-1;
#else
    struct stat st;
    return !stat(path,&st)?1:errno==ENOENT?0:-1;
#endif
}
static void cdl_shutdown(CdekLedger *l){
    if(l->db)sqlite3_close_v2(l->db);
    l->db=NULL;
    if(l->locked){
#ifdef _WIN32
        CloseHandle(l->lease);
#else
        close(l->lease);
#endif
        l->locked=0;
    }
}

static const char cdl_schema[]=
    "PRAGMA main.user_version=41;"
    "CREATE TABLE meta(singleton INTEGER PRIMARY KEY CHECK(singleton=1),station TEXT NOT NULL,"
        "revision INTEGER NOT NULL DEFAULT 0,initialized INTEGER NOT NULL DEFAULT 0,review INTEGER NOT NULL DEFAULT 0) STRICT;"
    "INSERT INTO meta(singleton,station) VALUES(1,lower(hex(randomblob(16))));"
    "CREATE TABLE formats(format INTEGER PRIMARY KEY CHECK(format BETWEEN 1 AND 5),"
        "next INTEGER NOT NULL CHECK(next BETWEEN 0 AND 1000000000)) STRICT;"
    "INSERT INTO formats VALUES(1,0),(2,0),(3,0),(4,0),(5,0);"
    "CREATE TABLE operators(id INTEGER PRIMARY KEY CHECK(id BETWEEN 1 AND 2147483647),"
        "name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 48 AND instr(name,char(0))=0),"
        "active INTEGER NOT NULL CHECK(active IN(0,1))) STRICT;"
    "INSERT INTO operators(name,active) VALUES('Оператор 1',1),('Оператор 2',1),('Оператор 3',1),('Оператор 4',1);"
    "CREATE TABLE jobs(id INTEGER PRIMARY KEY CHECK(id BETWEEN 1 AND 2147483647),"
        "line INTEGER NOT NULL CHECK(line BETWEEN 1 AND 5),format INTEGER NOT NULL REFERENCES formats(format),"
        "operator_id INTEGER NOT NULL REFERENCES operators(id),operator_name TEXT NOT NULL CHECK(length(operator_name) BETWEEN 1 AND 48),"
        "first INTEGER NOT NULL CHECK(first BETWEEN 0 AND 999999999),last INTEGER NOT NULL CHECK(last=first+99999 AND last<1000000000),"
        "opened TEXT NOT NULL,closed TEXT,status TEXT NOT NULL DEFAULT 'pending' CHECK(status IN('pending','writing','failed','ok')),"
        "attempt INTEGER NOT NULL DEFAULT 0 CHECK(attempt BETWEEN 0 AND 2147483647),"
        "error TEXT NOT NULL DEFAULT '',exported TEXT NOT NULL DEFAULT '',sha256 TEXT NOT NULL DEFAULT '' CHECK(sha256='' OR (status='ok' AND length(sha256)=64 AND sha256 NOT GLOB '*[^a-f0-9]*')),UNIQUE(format,first)) STRICT;"
    "CREATE UNIQUE INDEX one_per_line ON jobs(line) WHERE closed IS NULL;"
    "CREATE TABLE checks(id INTEGER PRIMARY KEY,checked_at TEXT NOT NULL,kind TEXT NOT NULL,start_numbers TEXT NOT NULL) STRICT;"
    "CREATE TRIGGER no_rewind BEFORE UPDATE OF next ON formats WHEN NEW.next<OLD.next "
        "BEGIN SELECT RAISE(ABORT,'Нельзя уменьшить счётчик'); END;"
    "CREATE TRIGGER keep_formats BEFORE DELETE ON formats BEGIN SELECT RAISE(ABORT,'format'); END;"
    "CREATE TRIGGER check_pool BEFORE INSERT ON jobs WHEN (SELECT initialized FROM meta)=1 AND ("
        "NEW.line<>4 OR NEW.first<>(SELECT next FROM formats WHERE format=NEW.format) OR EXISTS("
        "SELECT 1 FROM jobs WHERE format=NEW.format AND first<=NEW.last AND last>=NEW.first)) "
        "BEGIN SELECT RAISE(ABORT,'Диапазон уже занят или устарел'); END;"
    "CREATE TRIGGER advance_counter AFTER INSERT ON jobs WHEN (SELECT initialized FROM meta)=1 "
        "BEGIN UPDATE formats SET next=NEW.last+1 WHERE format=NEW.format; END;"
    "CREATE TRIGGER keep_job BEFORE UPDATE OF id,line,format,first,last,operator_id,operator_name,opened ON jobs "
        "BEGIN SELECT RAISE(ABORT,'immutable'); END;"
    "CREATE TRIGGER no_reopen BEFORE UPDATE ON jobs WHEN OLD.closed IS NOT NULL BEGIN SELECT RAISE(ABORT,'closed'); END;"
    "CREATE TRIGGER keep_history BEFORE DELETE ON jobs BEGIN SELECT RAISE(ABORT,'history'); END;";

/* The independent high-water marks must survive restoring just the main file. */
static int cdl_state(CdekLedger *l,CdlState *state){
    sqlite3_stmt *s=cdl_stmt(l,
        "SELECT initialized,review,format,next,coalesce(floor,0),"
        "coalesce(g.station=m.station AND g.revision=m.revision AND floor=next,0),g.slot IS NOT NULL "
        "FROM meta m CROSS JOIN formats f LEFT JOIN guard.floors g ON g.slot=f.format ORDER BY f.format");
    if(!s)return 0;
    memset(state,0,sizeof(*state));
    int n=0,rc;
    while((rc=sqlite3_step(s))==SQLITE_ROW){
        if(n>=5||sqlite3_column_int(s,2)!=n+1)break;
        int a=sqlite3_column_int(s,3),b=sqlite3_column_int(s,4);
        state->initialized=sqlite3_column_int(s,0)!=0;
        state->review |= sqlite3_column_int(s,1)!=0||
            (state->initialized?!sqlite3_column_int(s,5):sqlite3_column_int(s,6));
        state->next[n++]=a>b?a:b;
    }
    sqlite3_finalize(s);
    return (rc==SQLITE_DONE&&n==5)||cdl_fail(l,"Повреждены счётчики СДЭК");
}
static int cdl_commit(CdekLedger *l){
    if(!cdl_exec(l,"UPDATE meta SET revision=max(revision,coalesce((SELECT max(revision) FROM guard.floors),0))+1;"
        "UPDATE guard.job_seq SET high=max(high,coalesce((SELECT max(id) FROM main.jobs),0));"
        "INSERT INTO guard.floors(slot,station,revision,floor) "
        "SELECT format,station,revision,next FROM formats CROSS JOIN meta WHERE 1 "
        "ON CONFLICT(slot) DO UPDATE SET station=excluded.station,revision=excluded.revision,floor=excluded.floor "
        "WHERE excluded.floor>=floors.floor")||sqlite3_changes(l->db)!=5||!cdl_exec(l,"COMMIT")){
        if(!l->error[0])cdl_fail(l,"Контрольная копия запрещает уменьшение счётчиков");
        return cdl_rollback(l);
    }
    return 1;
}
static int cdl_begin(CdekLedger *l,CdlState *st,int ready){
    if(!l->db)return 0;
    l->error[0]=0;
    if(!cdl_exec(l,"BEGIN IMMEDIATE"))return 0;
    if(!cdl_state(l,st))return cdl_rollback(l);
    if(ready&&(!st->initialized||st->review)){
        cdl_fail(l,"Выдача заблокирована до настройки и сверки всех форматов");
        return cdl_rollback(l);
    }
    return 1;
}
static int cdl_consistent(CdekLedger *l){
    return cdl_test(l,"SELECT (SELECT count(*) FROM formats)=5 AND EXISTS(SELECT 1 FROM operators WHERE active=1)"
        " AND (SELECT count(*) FROM sqlite_schema WHERE type='trigger' AND name IN"
        " ('advance_counter','check_pool','no_rewind','keep_formats','keep_job','no_reopen','keep_history'))=7"
        " AND EXISTS(SELECT 1 FROM pragma_index_list('jobs') WHERE name='one_per_line' AND [unique]=1 AND partial=1)"
        " AND NOT EXISTS(SELECT 1 FROM jobs j LEFT JOIN formats f USING(format) WHERE f.next IS NULL OR j.last>=f.next)"
        " AND NOT EXISTS(SELECT 1 FROM (SELECT first,lag(last) OVER(PARTITION BY format ORDER BY first) AS prev FROM jobs) WHERE first<=prev)"
        " AND NOT EXISTS(SELECT 1 FROM pragma_foreign_key_check)")
        ||cdl_fail(l,"Счётчики, операторы или диапазоны в журнале повреждены. Выдача остановлена.");
}
static int cdl_init(CdekLedger *l){
    memset(l,0,sizeof(*l));
#ifdef _WIN32
    l->lease=CreateFileW(L"local\\cdek\\ledger.lock",GENERIC_READ|GENERIC_WRITE,0,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    l->locked=l->lease!=INVALID_HANDLE_VALUE;
#else
    l->lease=open(CDL_ROOT "ledger.lock",O_CREAT|O_RDWR|O_CLOEXEC,0600);
    if(l->lease>=0){l->locked=flock(l->lease,LOCK_EX|LOCK_NB)==0;if(!l->locked)close(l->lease);}
#endif
    if(!l->locked)return cdl_fail(l,"База СДЭК занята или папка local/cdek недоступна");
    int exists=cdl_exists(CDL_MAIN),guard=cdl_exists(CDL_GUARD);
    if(exists<0||guard<0||(!exists&&guard)){
        cdl_fail(l,"Нет доступа к базе СДЭК или отсутствует ledger.sqlite3. Восстановите копию, сохранив guard.sqlite3.");
        goto fail;
    }
    if(sqlite3_open_v2(CDL_MAIN,&l->db,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_URI,NULL)!=SQLITE_OK){
        cdl_sql_error(l);goto fail;
    }
    sqlite3_busy_timeout(l->db,500);
    if(!cdl_exec(l,"PRAGMA trusted_schema=OFF;PRAGMA foreign_keys=ON;PRAGMA main.journal_mode=DELETE;PRAGMA main.synchronous=FULL;"
            "ATTACH DATABASE '" CDL_GUARD "' AS guard;PRAGMA guard.journal_mode=DELETE;PRAGMA guard.synchronous=FULL;")
        ||!cdl_integrity(l,"PRAGMA main.quick_check")||!cdl_integrity(l,"PRAGMA guard.quick_check")
        ||!cdl_exec(l,"BEGIN IMMEDIATE"))goto fail;
    if(!exists&&!cdl_exec(l,"%s",cdl_schema))goto fail;
    if(!cdl_test(l,"SELECT user_version=41 FROM pragma_user_version")){
        cdl_fail(l,"Неизвестный формат ledger.sqlite3. Копии INNTEK-CDEK переносятся через импорт.");goto fail;
    }
    if(!guard&&!cdl_exec(l,"CREATE TABLE guard.floors(slot INTEGER PRIMARY KEY CHECK(slot BETWEEN 1 AND 5),"
        "station TEXT NOT NULL, revision INTEGER NOT NULL,floor INTEGER NOT NULL CHECK(floor BETWEEN 0 AND 1000000000)) STRICT"))goto fail;
    /* Stale UI actions after restore cannot address a new job under the old ID. */
    if(!cdl_exec(l,"CREATE TABLE IF NOT EXISTS guard.job_seq(singleton INTEGER PRIMARY KEY CHECK(singleton=1),high INTEGER NOT NULL) STRICT;"
        "INSERT OR IGNORE INTO guard.job_seq SELECT 1,coalesce(max(id),0) FROM main.jobs"))goto fail;
    CdlState st;
    if(!cdl_consistent(l)||!cdl_state(l,&st))goto fail;
    if(st.initialized&&!st.review){
        if(!cdl_exec(l,"UPDATE jobs SET status='failed',error='Запись прервана. Проверьте носитель перед повторной выгрузкой.' "
            "WHERE closed IS NULL AND status='writing'"))goto fail;
        if(sqlite3_changes(l->db)>0){
            if(!cdl_commit(l))goto fail;
            return 1;
        }
    }
    if(!cdl_exec(l,"COMMIT"))goto fail;
    return 1;
fail:
    cdl_rollback(l);cdl_shutdown(l);return 0;
}

/* Only the engineer can import, into an unused station. ATTACH is read-only,
 * no legacy schema, scripts or workflow settings are installed. v1 had a batch
 * column, v2 dropped it, v3 added a content digest for successful exports.
 * If a matching control.json is provided, also enforce its five minima. */
static int cdl_legacy_control(CdekLedger *l){
    int exists=cdl_exists(CDL_ROOT "control.json");
    if(!exists)return 1;
    FILE *f=fopen(CDL_ROOT "control.json","rb");
    if(!f)return cdl_fail(l,"Ошибка чтения исходного control.json");
    char raw[4097];size_t len=fread(raw,1,sizeof(raw)-1,f);
    int ok=len>0&&len<sizeof(raw)-1&&feof(f)&&!ferror(f)&&!memchr(raw,0,len);
    fclose(f);raw[len]=0;
    if(ok){
        sqlite3_stmt *s=cdl_stmt(l,
            "SELECT json_extract(?1,'$.Station')=(SELECT station FROM legacy.meta) "
            "AND json_array_length(?1,'$.Next')=5 AND NOT EXISTS("
            "SELECT 1 FROM json_each(?1,'$.Next') WHERE type<>'integer' OR value NOT BETWEEN 0 AND 1000000000)");
        if(!s)return 0;
        ok=sqlite3_bind_text(s,1,raw,(int)len,SQLITE_STATIC)==SQLITE_OK&&sqlite3_step(s)==SQLITE_ROW&&sqlite3_column_int(s,0)==1;
        sqlite3_finalize(s);
    }
    if(!ok)return cdl_fail(l,"Файл control.json испорчен или принадлежит другой базе INNTEK-CDEK");
    return cdl_exec(l,"UPDATE formats SET next=max(next,(SELECT value FROM json_each(%Q,'$.Next') WHERE key=format-1))",raw);
}
static int cdl_transfer(CdekLedger *l){
    CdlState st;
    if(!cdl_begin(l,&st,0))return 0;
    if(st.initialized||st.review||!cdl_test(l,"SELECT NOT EXISTS(SELECT 1 FROM main.jobs)")){
        cdl_fail(l,"Перенос возможен только в новую базу до настройки начальных номеров");
        return cdl_rollback(l);
    }
    sqlite3_stmt *schema=cdl_stmt(l,"PRAGMA legacy.user_version");
    if(!schema)return cdl_rollback(l);
    int version=sqlite3_step(schema)==SQLITE_ROW?sqlite3_column_int(schema,0):0;
    sqlite3_finalize(schema);
    if(version==41){
        cdl_fail(l,"Это копия SCADA. Закройте SCADA и восстановите ledger.sqlite3, сохранив guard.sqlite3");
        return cdl_rollback(l);
    }
    if(version<1||version>3||!cdl_integrity(l,"PRAGMA legacy.quick_check")||
       !cdl_test(l,"SELECT (SELECT count(*) FROM legacy.sqlite_schema WHERE type='table' AND name IN('formats','jobs','operators','meta','checks'))=5"
            " AND (SELECT count(*) FROM legacy.meta WHERE singleton=1 AND initialized=1 AND length(station)>0)=1"
            " AND (SELECT count(*) FROM legacy.formats WHERE format BETWEEN 1 AND 5)=5"
            " AND NOT EXISTS(SELECT 1 FROM legacy.jobs j LEFT JOIN legacy.formats f USING(format) WHERE f.next IS NULL OR j.last>=f.next)")){
        cdl_fail(l,"Ожидалась проверенная база INNTEK-CDEK версии схемы 1, 2 или 3 со всеми счётчиками");
        return cdl_rollback(l);
    }
    int v3=version==3;
    if(l->error[0]||!cdl_exec(l,
        "DELETE FROM main.operators;"
        "INSERT INTO main.operators(id,name,active) SELECT id,name,active FROM legacy.operators;"
        "UPDATE main.formats SET next=(SELECT next FROM legacy.formats f WHERE f.format=main.formats.format);"
        "INSERT INTO main.jobs(id,line,format,operator_id,operator_name,first,last,opened,closed,status,attempt,error,exported,sha256) "
            "SELECT id,line,format,operator_id,operator_name,first,last,opened,closed,status,attempt,error,exported,%s FROM legacy.jobs;"
        "INSERT INTO main.checks(id,checked_at,kind,start_numbers) SELECT id,checked_at,kind,start_numbers FROM legacy.checks;"
        "UPDATE main.meta SET station=(SELECT station FROM legacy.meta),revision=(SELECT revision FROM legacy.meta),initialized=1,review=1",
        v3?"sha256":"''")||!cdl_legacy_control(l)||!cdl_consistent(l))return cdl_rollback(l);
    return cdl_commit(l);
}
static int cdl_import(CdekLedger *l){
    if(cdl_exists(CDL_ROOT "import.sqlite3")!=1)
        return cdl_fail(l,"Поместите финальную копию INNTEK-CDEK в local/cdek/import.sqlite3");
    if(!cdl_exec(l,"ATTACH DATABASE 'file:" CDL_ROOT "import.sqlite3?mode=ro' AS legacy"))return 0;
    int ok=cdl_transfer(l);
    if(!cdl_exec(l,"DETACH DATABASE legacy"))return 0;
    return ok;
}
static int cdl_backup(CdekLedger *l){
    CdlState st;
    if(!cdl_begin(l,&st,1))return 0;
    if(!cdl_exec(l,"ROLLBACK"))return 0;
    unsigned nonce=0;sqlite3_randomness((int)sizeof(nonce),&nonce);
    char path[144],temp[160];
    snprintf(path,sizeof(path),CDL_ROOT "backup-%llu-%08x.sqlite3",(unsigned long long)wall_ms(),nonce);
    snprintf(temp,sizeof(temp),"%s.partial",path);
    if(cdl_exists(path)||cdl_exists(temp))return cdl_fail(l,"Не удалось создать уникальную копию");
    if(!cdl_exec(l,"VACUUM main INTO %Q",temp))return 0;
    int ok=cdl_exec(l,"ATTACH DATABASE %Q AS snapshot",temp);
    if(ok){
        ok=cdl_exec(l,"UPDATE snapshot.meta SET review=1")&&cdl_integrity(l,"PRAGMA snapshot.quick_check")
            &&cdl_test(l,"SELECT (SELECT review FROM snapshot.meta)=1"
                " AND NOT EXISTS(SELECT * FROM main.formats EXCEPT SELECT * FROM snapshot.formats)"
                " AND (SELECT count(*) FROM main.jobs)=(SELECT count(*) FROM snapshot.jobs)");
        if(!cdl_exec(l,"DETACH DATABASE snapshot"))ok=0;
    }
    if(!ok||rename(temp,path)){
        remove(temp);return cdl_fail(l,"Не удалось сохранить проверенную резервную копию СДЭК");
    }
    copy_s(l->lastBackup,sizeof(l->lastBackup),path);
    return 1;
}

static int cdl_number(const char *text){
    if(!text||!*text||strlen(text)>10)return -1;
    int v=0;
    for(const char *p=text;*p;p++){
        if(*p<'0'||*p>'9'||v>(INT_MAX-(*p-'0'))/10)return -1;
        v=v*10+(*p-'0');
    }
    return v;
}
static int cdl_setup(CdekLedger *l,const CdlState *st,Pair *p,int n,int review,const char *utc){
    if(st->review!=review||(st->initialized&&!review))
        return cdl_fail(l,"Начальные значения уже заданы либо требуется отдельная сверка");
    if(!review&&(cdl_exists(CDL_ROOT "import.sqlite3")||cdl_exists(CDL_ROOT "control.json")))
        return cdl_fail(l,"Обнаружена исходная база. Сначала выполните перенос INNTEK-CDEK");
    for(int i=1;i<=5;i++){
        char key[4]={'a',(char)('0'+i),0};
        int next=cdl_number(pair_get(p,n,key));
        if(next<st->next[i-1]||next>CDL_LIMIT){
            snprintf(l->error,sizeof(l->error),"А%d. Укажите свободный номер от %09d до 1000000000 (исчерпано)",i,st->next[i-1]);return 0;
        }
        if(!cdl_exec(l,"UPDATE formats SET next=%d WHERE format=%d",next,i))return 0;
    }
    if(review&&!cdl_exec(l,"UPDATE jobs SET closed=%Q,"
        "error=CASE WHEN status='writing' THEN 'Запись прервана при переносе или сверке' ELSE error END,"
        "status=CASE WHEN status='writing' THEN 'failed' ELSE status END WHERE closed IS NULL",utc))return 0;
    return cdl_exec(l,"INSERT INTO checks(checked_at,kind,start_numbers) SELECT %Q,%Q,json_group_array(next) "
        "FROM (SELECT next FROM formats ORDER BY format);UPDATE meta SET initialized=1,review=0",utc,review?"review":"setup");
}
static int cdl_operator(CdekLedger *l,Pair *p,int n){
    int id=cdl_number(pair_get(p,n,"id")),active=cdl_number(pair_get(p,n,"active"));
    const char *name=pair_get(p,n,"name");
    if(!name||!*name||id<0||active<0||active>1)return cdl_fail(l,"Укажите имя и состояние оператора");
    for(const unsigned char *t=(const unsigned char*)name;*t;t++)if(*t<32||*t==127)return cdl_fail(l,"Недопустимый символ в имени");
    sqlite3_stmt *s=cdl_stmt(l,"SELECT length(trim(?1)) BETWEEN 1 AND 48 AND "
        "CASE WHEN ?2 THEN NOT EXISTS(SELECT 1 FROM operators WHERE active=1 AND id<>?3 AND name=trim(?1) COLLATE NOCASE) "
        "ELSE EXISTS(SELECT 1 FROM operators WHERE active=1 AND id<>?3) END");
    if(!s)return 0;
    sqlite3_bind_text(s,1,name,-1,SQLITE_STATIC);sqlite3_bind_int(s,2,active);sqlite3_bind_int(s,3,id);
    int ok=sqlite3_step(s)==SQLITE_ROW&&sqlite3_column_int(s,0);
    sqlite3_finalize(s);
    if(!ok)return cdl_fail(l,"Проверьте имя (1–48 символов), дубликаты и наличие хотя бы одного действующего оператора");
    if(!id)return cdl_exec(l,"INSERT INTO operators(name,active) VALUES(trim(%Q),%d)",name,active);
    return cdl_exec(l,"UPDATE operators SET name=trim(%Q),active=%d WHERE id=%d",name,active,id)
        &&cdl_changed(l,"Оператор не найден");
}
static int cdl_action(CdekLedger *l,const char *action,Pair *p,int n,int engineer){
    if(!l->db)return 0;
    l->error[0]=0;
    if(!action||!*action)return cdl_fail(l,"Не указано действие СДЭК");
    int issue=!strcmp(action,"open"),close_job=!strcmp(action,"close");
    if(!engineer&&!issue&&!close_job)return cdl_fail(l,"Нужны права инженера");
    if(!strcmp(action,"backup"))return cdl_backup(l);
    if(!strcmp(action,"import"))return cdl_import(l);
    int setup=!strcmp(action,"setup"),review=!strcmp(action,"review");
    CdlState st;
    if(!cdl_begin(l,&st,!setup&&!review))return 0;
    char utc[40];utc_stamp(utc);
    int ok=0;
    if(setup||review)ok=cdl_setup(l,&st,p,n,review,utc);
    else if(!strcmp(action,"operator"))ok=cdl_operator(l,p,n);
    else if(issue){
        int fmt=cdl_number(pair_get(p,n,"format")),op=cdl_number(pair_get(p,n,"operatorId")),first=cdl_number(pair_get(p,n,"first"));
        if(fmt<1||fmt>5||op<1)cdl_fail(l,"Выберите формат и оператора");
        else if(first!=st.next[fmt-1])cdl_fail(l,"Диапазон уже изменён. Обновите окно");
        else if(first>CDL_LIMIT-CDL_SIZE)cdl_fail(l,"Осталось меньше 100 000 номеров. Выдача остановлена.");
        else ok=cdl_exec(l,"INSERT INTO jobs(id,line,format,operator_id,operator_name,first,last,opened) "
            "SELECT max((SELECT high FROM guard.job_seq),coalesce((SELECT max(id) FROM jobs),0))+1,"
            "4,%d,id,name,%d,%d,%Q FROM operators WHERE id=%d AND active=1 "
            "AND NOT EXISTS(SELECT 1 FROM jobs WHERE line=4 AND closed IS NULL)",fmt,first,first+CDL_SIZE-1,utc,op)
            &&cdl_changed(l,"На КП4 уже есть открытое задание либо оператор недоступен")
            &&cdl_test(l,"SELECT NOT EXISTS(SELECT 1 FROM jobs j JOIN formats f USING(format) WHERE j.closed IS NULL AND j.last>=f.next)");
    }else if(close_job){
        int id=cdl_number(pair_get(p,n,"id"));
        ok=cdl_exec(l,"UPDATE jobs SET closed=%Q WHERE id=%d AND line=4 AND closed IS NULL AND status<>'writing'",utc,id)
            &&cdl_changed(l,"Задание недоступно, уже закрыто или идёт запись");
    }else cdl_fail(l,"Неизвестная операция СДЭК");
    if(!ok){
        if(!l->error[0])cdl_fail(l,"Не удалось подтвердить диапазон СДЭК");
        return cdl_rollback(l);
    }
    return cdl_commit(l);
}

#ifdef CDEK_ARCHIVE_REGRESSION
static int cdl_read_job(CdekLedger *l,CdekJob *job){
    sqlite3_stmt *s=cdl_stmt(l,"SELECT id,line,format,first,last,attempt,status,sha256 FROM jobs WHERE line=4 AND closed IS NULL");
    if(!s)return 0;
    int rc=sqlite3_step(s);
    if(rc==SQLITE_ROW){
        job->id=sqlite3_column_int(s,0);job->line=sqlite3_column_int(s,1);
        job->format=sqlite3_column_int(s,2);job->first=sqlite3_column_int(s,3);job->last=sqlite3_column_int(s,4);
        job->attempt=sqlite3_column_int(s,5);
        copy_s(job->status,sizeof(job->status),cdl_text(s,6));
        copy_s(job->sha256,sizeof(job->sha256),cdl_text(s,7));
    }else if(rc!=SQLITE_DONE)cdl_sql_error(l);
    sqlite3_finalize(s);
    return rc==SQLITE_ROW;
}
static int cdl_active(CdekLedger *l,CdekJob *job){
    if(!l->db||!job)return 0;
    CdlState st;
    memset(job,0,sizeof(*job));
    return cdl_state(l,&st)&&st.initialized&&!st.review&&cdl_read_job(l,job);
}
/* Publish the writing attempt before any USB I/O. A late reply cannot
 * confirm another attempt, a closed reservation, or a different pool. */
static int cdl_export_begin(CdekLedger *l,int id,CdekJob *job){
    CdlState st;
    if(!job||!cdl_begin(l,&st,1))return 0;
    if(!cdl_exec(l,"UPDATE jobs SET status='writing',attempt=attempt+1,error='',exported='',sha256='' "
        "WHERE id=%d AND line=4 AND closed IS NULL AND status IN('pending','failed')",id)
        ||!cdl_changed(l,"Задание закрыто, уже выгружено или запись выполняется")
        ||!cdl_read_job(l,job))return cdl_rollback(l);
    return cdl_commit(l);
}
static int cdl_export_end(CdekLedger *l,const CdekJob *job,int success,const char *error){
    CdlState st;
    if(!job||!cdl_begin(l,&st,1))return 0;
    char utc[40];utc_stamp(utc);
    /* Imported pre-1.2 jobs can lack a digest. Every new successful write
     * must supply the digest returned after the device readback. */
    int invalid=success&&(job->sha256[64]||strspn(job->sha256,"0123456789abcdef")!=64);
    if(invalid){success=0;error="Нет подтверждённой контрольной суммы TXT. Проверьте носитель.";}
    if(!cdl_exec(l,"UPDATE jobs SET status=%Q,error=%Q,exported=%Q,sha256=%Q "
        "WHERE id=%d AND line=4 AND format=%d AND first=%d AND attempt=%d AND status='writing' AND closed IS NULL",
        success?"ok":"failed",success?"":(error&&*error?error:"Ошибка записи на USB"),success?utc:"",success?job->sha256:"",
        job->id,job->format,job->first,job->attempt)||!cdl_changed(l,"Состояние задания изменилось"))return cdl_rollback(l);
    if(!cdl_commit(l))return 0;
    return !invalid||cdl_fail(l,error);
}

/* Search by the complete barcode (format + supplier 16 + serial), or by
 * exactly nine digits across every format. Reservations do not prove print. */
#endif
static int cdl_lookup(const char *text,int *fmt,int *serial){
    *fmt=0;*serial=-1;
    if(!text)return 1;
    const char *s=skipspace(text);
    size_t len=strlen(s);
    while(len&&strchr(" \r\n\t",s[len-1]))len--;
    if(!len)return 1;
    if(len==16){
        if(s[0]!='['||(s[1]!='P'&&s[1]!='p')||s[2]!='1'||s[3]<'1'||s[3]>'5'||strncmp(s+4,"]16",3))return 0;
        *fmt=s[3]-'0';s+=7;len-=7;
    }
    if(len!=9)return 0;
    *serial=0;
    for(int i=0;i<9;i++){
        if(s[i]<'0'||s[i]>'9')return 0;
        *serial=*serial*10+(s[i]-'0');
    }
    return 1;
}
#define CDL_JSON_JOB "SELECT json_object('id',id,'line',line,'format',format,'operatorId',operator_id," \
    "'operator',operator_name,'first',first,'last',last,'opened',opened,'closed',closed," \
    "'status',status,'attempt',attempt,'error',error,'exported',exported,'sha256',sha256) FROM jobs "
static int cdl_json(CdekLedger *l,Buffer *b,const char *search,int offset){
    if(!l->db)return 0;
    CdlState st;int fmt,num;
    if(offset<0||!cdl_lookup(search,&fmt,&num))return cdl_fail(l,"Введите 9 цифр либо полный код вида [P12]16000123456");
    if(!cdl_state(l,&st))return 0;
    bf(b,"{\"initialized\":%s,\"review\":%s,\"next\":[%d,%d,%d,%d,%d],\"lastBackup\":",
        st.initialized?"true":"false",st.review?"true":"false",st.next[0],st.next[1],st.next[2],st.next[3],st.next[4]);
    bj(b,l->lastBackup);
    bf(b,",\"operators\":[");
    sqlite3_stmt *s=cdl_stmt(l,"SELECT id,name,active FROM operators ORDER BY id");
    if(!s)return 0;
    int count=0,rc;
    while((rc=sqlite3_step(s))==SQLITE_ROW){
        bf(b,"%s{\"id\":%d,\"name\":",count++?",":"",sqlite3_column_int(s,0));
        bj(b,cdl_text(s,1));bf(b,",\"active\":%s}",sqlite3_column_int(s,2)?"true":"false");
    }
    sqlite3_finalize(s);
    if(rc!=SQLITE_DONE)return cdl_sql_error(l);
    bf(b,"],\"active\":");
    s=cdl_stmt(l,CDL_JSON_JOB "WHERE line=4 AND closed IS NULL");
    if(!s)return 0;
    rc=sqlite3_step(s);
    bf(b,"%s",rc==SQLITE_ROW&&!st.review&&st.initialized?cdl_text(s,0):"null");
    sqlite3_finalize(s);
    if(rc!=SQLITE_DONE&&rc!=SQLITE_ROW)return cdl_sql_error(l);
    bf(b,",\"history\":[");
    s=cdl_stmt(l,CDL_JSON_JOB "WHERE (?1=0 OR format=?1) AND (?2<0 OR ?2 BETWEEN first AND last) ORDER BY id DESC LIMIT 31 OFFSET ?3");
    if(!s)return 0;
    sqlite3_bind_int(s,1,fmt);sqlite3_bind_int(s,2,num);sqlite3_bind_int(s,3,offset);
    count=0;
    while((rc=sqlite3_step(s))==SQLITE_ROW){
        if(count==30)break;
        bf(b,"%s%s",count++?",":"",cdl_text(s,0));
    }
    sqlite3_finalize(s);
    if(rc!=SQLITE_DONE&&rc!=SQLITE_ROW)return cdl_sql_error(l);
    bf(b,"],\"more\":%s}",rc==SQLITE_ROW?"true":"false");
    return !b->failed||cdl_fail(l,"Слишком большой ответ журнала СДЭК");
}
#undef CDL_JSON_JOB
#endif
