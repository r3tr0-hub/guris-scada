#ifndef SCADA_CDEK_WORKFLOW_H
#define SCADA_CDEK_WORKFLOW_H
#include "cdek_host.h"
#include "cdek_test_run.h"

/* In the two commissioning snapshots Data File Count = BatchCount + 1.
   This is a candidate cut position. Never arm on counters alone. */
static int wf_cursor(const CdekJob *j,int count,int lag){
    if(count<1||count>CDL_SIZE||lag<0||lag>20)return -1;
    return j->first+count-2-lag;
}
static int wf_serial(const char *v,int fmt){
    if(fmt<1||fmt>5)return -1;
    if(v&&strlen(v)==16){
        char prefix[]="[P11]16";prefix[3]=(char)('0'+fmt);
        if(strncmp(prefix,v,7))return -1;
        v+=7;
    }
    return wf_ascii(v,9,9,0)?cdl_number(v):-1;
}
static int wf_update(WfTrack *r,WfAds a,int count,const char *sel,uint64_t when){
    if(!a.ok||!r->armed||a.epoch!=r->epoch||when-r->checked>15000||
       a.total<r->last_total||count<r->last_count||strcmp(sel,r->selection)||
       llabs((int64_t)a.total-r->base_total-(count-r->base_count))>10)return 0;
    r->last_total=a.total;r->last_count=count;r->checked=when;
    return 1;
}
static int wf_export(CdekJob *j,Pair *p,int n){
    const char *d=pair_get(p,n,"letter"),*id=pair_get(p,n,"volume"),*prior=pair_get(p,n,"prior");
    if(!d||strlen(d)!=1||*d<'D'||*d>'Z'||!wf_ascii(id,36,36,3)||!prior||
       (strcmp(prior,"empty")&&(!wf_ascii(prior,64,64,3)||cdl_number(pair_get(p,n,"overwrite"))!=1)))
        return wf_error("Выберите USB и подтвердите замену существующего файла.");
    if(cdl_number(pair_get(p,n,"attempt"))!=j->attempt||!cdl_export_begin(&wf.l,j->id,j))
        return wf_error("Выгрузка больше недоступна. Проверьте статус задания.");
    char args[256],out[1800];
    snprintf(args,sizeof(args),"write %c %s %s %d",*d,id,prior,j->first);
    int ok=wf_child("usb/Export",args,out,sizeof(out),60000)&&
        wf_json_val(out,"$.sha256",j->sha256,sizeof(j->sha256))&&wf_ascii(j->sha256,64,64,3);
    if(!ok&&!wf.message[0])wf_error("Проверка USB не завершена. Не используйте файл.");
    wf.drives[0]=0;
    if(!cdl_export_end(&wf.l,j,ok,wf.message))return wf_error(wf.l.error);
    if(ok)copy_s(wf.message,sizeof(wf.message),"100 000 строк записаны и проверены. Извлеките USB безопасно.");
    return ok;
}
static int wf_video(const char *action,WfProfile *v){
    char args[220],output[sizeof(wf.vjson)];
    if(!wf_ip(v->ip)||!wf_ascii(v->job,1,60,2))return wf_error("Задайте IPv4 и имя задания Videojet.");
    int test=!strcmp(action,"testupload")||!strcmp(action,"testselect")||
             !strcmp(action,"testverify")||!strcmp(action,"testrecover");
    if((!strcmp(action,"upload")||!strcmp(action,"select"))&&wf_test_name(v->job))
        return wf_error("Шаблон AUTO доступен только в режиме испытания.");
    if(test||!strcmp(action,"upload")||!strcmp(action,"select"))
        snprintf(args,sizeof(args),"%s %s %s %d",action,v->ip,v->job,10+v->label.format);
    else snprintf(args,sizeof(args),"%s %s",action,v->ip);
    wf.observedAt=0;
    if(strcmp(action,"status"))wf.bmp=0;
    int success=wf_child("videojet/Videojet",args,output,sizeof(output),test?75000:!strcmp(action,"status")?12000:45000);
    if(!success){wf.vjson[0]=0;wf.bmp=0;return 0;}
    char before[260],after[260];
    wf_json_val(wf.vjson,"$.job",before,sizeof(before));wf_json_val(output,"$.job",after,sizeof(after));
    if(strcmp(before,after))wf.bmp=0;
    wf_json_val(wf.vjson,"$.selectedAt",before,sizeof(before));wf_json_val(output,"$.selectedAt",after,sizeof(after));
    if(strcmp(before,after)||strcmp(wf.videoIp,v->ip))wf.bmp=0;
    copy_s(wf.videoIp,sizeof(wf.videoIp),v->ip);
    copy_s(wf.vjson,sizeof(wf.vjson),output);
    if(wf_json_num(output,"$.preview")==1)wf.bmp=++wf.shown;
    wf.observedAt=now_ms();wf.format=v->label.format;
    return 1;
}
static int wf_label_file(CdekLabel *label,const char *mode,char *result,int capacity){
    char path[2400];path_join(path,"local/cdek/label.bin");
    FILE *f=file_open(path,"wb");
    if(!f)return wf_error("Не записаны параметры этикетки.");
    int ok=fwrite(label,1,sizeof(*label),f)==sizeof(*label);
    if(fclose(f)||!ok)return wf_error("Ошибка записи этикетки.");
    if(!strcmp(mode,"preview"))wf.labelbmp=0;
    ok=wf_child("labels/Label",mode,result,capacity,30000);
    if(ok&&!strcmp(mode,"preview"))wf.labelbmp=++wf.shown;
    return ok;
}
static int wf_issue(CdekJob *j,CdekLabel l,int repeat){
    if(!cdlb_validate(&l,wf.message,sizeof(wf.message))||!l.printer[0]||
       l.format!=j->format||l.first<j->first||l.last>j->last){
        if(!wf.message[0])wf_error("Проверьте границы и принтер этикеток.");
        return 0;
    }
    char check[4096];
    if(!wf_label_file(&l,"check",check,sizeof(check)))return 0;
    if(wf.run.armed&&(atomic_load(&wfc.abort_auto)||!wf_ads().ok||now_ms()-wf.run.checked>12000))return wf_error("Перед печатью потеряна синхронизация.");
    /* Commit an immutable envelope BEFORE the spooler. Crash => unknown, never resend. */
    sqlite3_stmt *s=NULL;
    char stamp[40];utc_stamp(stamp);
    if(repeat){
        if(!cdl_exec(&wf.l,"UPDATE wf_boxes SET state='sending',attempts=attempts+1 WHERE id=%d AND job=%d AND state!='sending'",repeat,j->id)||
           !sqlite3_changes(wf.l.db))return wf_error("Проверьте запись этикетки.");
    }else{
        s=cdl_stmt(&wf.l,"INSERT INTO wf_boxes(job,first,last,created,body,state) SELECT ?,?,?,?,?,'sending' WHERE NOT EXISTS(SELECT 1 FROM wf_boxes WHERE job=? AND last>=?)");
        if(!s)return wf_error(wf.l.error);
        sqlite3_bind_int(s,1,j->id);sqlite3_bind_int(s,2,l.first);sqlite3_bind_int(s,3,l.last);
        sqlite3_bind_text(s,4,stamp,-1,SQLITE_STATIC);sqlite3_bind_blob(s,5,&l,sizeof(l),SQLITE_STATIC);
        sqlite3_bind_int(s,6,j->id);sqlite3_bind_int(s,7,l.first);
        int good=sqlite3_step(s)==SQLITE_DONE&&sqlite3_changes(wf.l.db);
        sqlite3_finalize(s);
        if(!good)return wf_error("Диапазон уже использован или недоступна запись журнала.");
    }
    int id=repeat?repeat:(int)sqlite3_last_insert_rowid(wf.l.db);
    char out[32768]={0};
    int ok=!atomic_load(&wfc.abort_auto)&&!atomic_load(&app.stop)&&wf_label_file(&l,"print",out,sizeof(out));
    int spool=wf_json_num(out,"$.spoolId");ok=ok&&spool>0;
    if(!cdl_exec(&wf.l,"UPDATE wf_boxes SET state=%Q,spool=%d WHERE id=%d",ok?"queued":"unknown",spool,id))
        return wf_error("Нет подтверждения записи в журнал. Проверьте очередь Windows.");
    if(!ok){if(!wf.message[0])wf_error("Нет подтверждения очереди. Проверьте принтер.");return 0;}
    snprintf(wf.message,sizeof(wf.message),"Этикетка №%d передана в очередь Windows. %09d–%09d",id,l.first,l.last);
    wf.ok=1;return 1;
}
static int wf_minimum(CdekJob *j){
    sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT coalesce(max(last)+1,?) FROM wf_boxes WHERE job=?");
    if(!s)return -1;
    sqlite3_bind_int(s,1,j->first);sqlite3_bind_int(s,2,j->id);
    int x=sqlite3_step(s)==SQLITE_ROW?sqlite3_column_int(s,0):-1;
    sqlite3_finalize(s);return x;
}
static int wf_tick(CdekJob *j,int arm,int first){
    WfProfile *v=&wf.profiles[j->format-1];
    if(!wf_video("status",v))return 0;
    char job[256],sel[96];
    wf_json_val(wf.vjson,"$.job",job,sizeof(job));wf_json_val(wf.vjson,"$.selectedAt",sel,sizeof(sel));
    int count=wf_json_num(wf.vjson,"$.dataCount");
    int current=wf_cursor(j,count,v->lag);
    WfAds a=wf_ads();uint64_t now=now_ms();
    if(atomic_load(&wfc.abort_auto)||atomic_load(&app.stop))return wf_error("Автопечать остановлена.");
    if(!a.ok)return wf_error("Нет свежего счётчика КП4. Нужна повторная сверка.");
    if(strcmp(j->status,"ok")||wf_json_num(wf.vjson,"$.ready")!=1||!sel[0]||strcmp(job,v->job)||
       wf_json_num(wf.vjson,"$.product")!=10+j->format||wf_json_num(wf.vjson,"$.supplier")!=16||
       current<j->first||current>j->last)return wf_error("Сверьте задание, формат, поставщика и позицию DataFile на Videojet.");
    if(arm){
        int minimum=wf_minimum(j);
        if(minimum<0||first<minimum||first>current||current-first>=v->label.qty||first+v->label.qty-1>j->last)
            return wf_error("Первый пакет вне текущего короба. Сверьте номер, файл и поправку.");
        if(!cdl_exec(&wf.l,"INSERT OR REPLACE INTO wf_position VALUES(%d,%d)",j->id,first))return wf_error(wf.l.error);
        wf.run=(WfTrack){.armed=1,.job=j->id,.first=first,.epoch=a.epoch,.base_count=count,.last_count=count,
            .base_total=a.total,.last_total=a.total,.checked=now};copy_s(wf.run.selection,sizeof(wf.run.selection),sel);
    }else if(wf.run.job!=j->id||!wf_update(&wf.run,a,count,sel,now))
        return wf_error("Счётчики разошлись, сбросились или изменилось задание. Повторите сверку.");
    wf.observed=current;
    CdekLabel l=v->label;l.first=wf.run.first;l.last=l.first+l.qty-1;
    if(current>=l.last+l.qty)return wf_error("Пропущена граница короба. Проверьте упаковку.");
    if(current>=l.last){
        if(atomic_load(&wfc.abort_auto)||!wf_issue(j,l,0))return 0;
        wf.run.first=l.last+1;
        if(!cdl_exec(&wf.l,"UPDATE wf_position SET first=%d WHERE job=%d",wf.run.first,j->id))return wf_error(wf.l.error);
        if(wf.run.first+l.qty-1>j->last)return wf_error("Следующий полный короб выйдет за пределы задания. Проверьте остаток.");
    }
    wf.poll=now_ms()+1800;return 1;
}
static int wf_action(Pair *p,int n,int engineer){
    const char *action=pair_get(p,n,"action");
    if(!action)return wf_error("Пустая команда.");
#define IS(x) (!strcmp(action,x))
#define PAR(x) pair_get(p,n,x)
#define INTVAL(x) cdl_number(PAR(x))
    if(IS("pause")){wf_stop(NULL);return 1;}
    if(IS("find")){
        int fmt,num;if(!PAR("search")||!cdl_lookup(PAR("search"),&fmt,&num))return wf_error("Нужен полный код или девять цифр.");
        copy_s(wf.search,sizeof(wf.search),PAR("search"));wf.offset=INTVAL("offset");
        if(wf.offset<0)wf.offset=0;
        return 1;
    }
    if(wf.run.armed)return wf_error("Сначала приостановите автоматическую печать.");
    WfTrial trial;
    if(!wf_trial_get(&trial))return 0;
    if(!strncmp(action,"test",4))return wf_trial_action(trial,action,p,n,engineer,wf_video);
    if(trial.id)return wf_error("Сначала завершите испытание Videojet.");
    if(IS("save"))return wf_save(p,n,engineer);
    if(IS("drives")||IS("queues")){
        char o[32768],list[32768];
        if(IS("drives"))wf.drives[0]=0;else wf.queues[0]=0;
        if(!wf_child(IS("drives")?"usb/Export":"labels/Label",IS("drives")?"list":"queues",o,sizeof(o),12000)||
           !wf_json_val(o,IS("drives")?"$.drives":"$.queues",list,IS("drives")?sizeof(wf.drives):sizeof(wf.queues)))
            return 0;
        if(IS("drives"))copy_s(wf.drives,sizeof(wf.drives),list);else copy_s(wf.queues,sizeof(wf.queues),list);
        return 1;
    }
    if(IS("setup")||IS("import")||IS("review")||IS("backup")||IS("operator")||IS("close")||IS("open")){
        if(!cdl_action(&wf.l,action,p,n,engineer))return wf_error(wf.l.error);
        if(IS("import")||IS("review")){if(!wf_init_tables())return 0;}
        if(IS("open")||IS("close")||IS("import")||IS("review")){
            wf.search[0]=0;wf.offset=0;wf.labelbmp=wf.bmp=0;wf.vjson[0]=0;wf.observedAt=0;
            memset(&wf.run,0,sizeof(wf.run));
        }
        return 1;
    }
    int f=INTVAL("format");if(f<1||f>5)return wf_error("Выберите формат.");
    WfProfile *v=&wf.profiles[f-1];
    if(IS("status")||IS("preview"))return wf_video(action,v);
    if(IS("sample")){
        CdekLabel label=v->label;
        label.first=0;label.last=label.qty-1;
        if(!cdlb_validate(&label,wf.message,sizeof(wf.message)))return 0;
        char result[4096];
        return wf_label_file(&label,"preview",result,sizeof(result));
    }
    CdekJob j={0};
    if(!cdl_active(&wf.l,&j)||j.id!=INTVAL("id")||j.format!=f)return wf_error("Обновите активное задание КП4.");
    if(IS("export"))return wf_export(&j,p,n);
    if(IS("upload")||IS("select")){
        if(!engineer)return wf_error("Изменить задание Videojet может инженер.");
        if(strcmp(j.status,"ok"))return wf_error("Сначала выгрузите TXT.");
        if(INTVAL("confirmed")!=1)return wf_error("Нужно подтверждение операции.");
        if(!wf_machine_stopped())return wf_error("Нужны свежие данные ADS и остановленная КП4.");
        int ok=wf_video(action,v);
        if(ok&&IS("select")){
            if(wf_json_num(wf.vjson,"$.fieldsSent")!=1)return wf_error("Сверьте введённые поля на панели принтера.");
            if(!wf_video("preview",v))return wf_error("Задание выбрано. Просмотр не получен, сверьте принтер.");
        }
        return ok;
    }
    if(IS("reprint")){
        int id=INTVAL("box");sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT body FROM wf_boxes WHERE id=? AND job=?");
        if(!s)return 0;
        sqlite3_bind_int(s,1,id);sqlite3_bind_int(s,2,j.id);
        CdekLabel l;int ok=sqlite3_step(s)==SQLITE_ROW&&sqlite3_column_bytes(s,0)==sizeof(l);
        if(ok)memcpy(&l,sqlite3_column_blob(s,0),sizeof(l));
        sqlite3_finalize(s);
        if(!ok)return wf_error("Нет такой этикетки открытого задания.");
        copy_s(l.printer,sizeof(l.printer),v->label.printer);
        return wf_issue(&j,l,id);
    }
    int first=wf_serial(PAR("serial"),f);
    CdekLabel l=v->label;l.first=first;l.last=first+l.qty-1;
    if(IS("manual")){
        l.last=wf_serial(PAR("end"),f);l.qty=INTVAL("actual");
        if(l.qty<1||l.qty>v->label.qty||l.qty>l.last-first+11)return wf_error("Проверьте количество пакетов в коробе.");
    }
    if(first<j.first||l.last>j.last||first>l.last)return wf_error("Границы короба вне задания.");
    if(!cdlb_validate(&l,wf.message,sizeof(wf.message)))return 0;
    if(IS("label")){
        char out[4096];return wf_label_file(&l,"preview",out,sizeof(out));
    }
    if(strcmp(j.status,"ok")||!l.printer[0])return wf_error("Проверьте выгрузку и выберите принтер.");
    if(IS("manual"))return wf_issue(&j,l,0);
    if(IS("arm")){
        if(INTVAL("confirmed")!=1)return wf_error("Подтвердите сверку первого пакета.");
        char result[4096];
        if(!wf_label_file(&l,"check",result,sizeof(result)))return 0;
        int ok=wf_tick(&j,1,first);if(!ok)wf_stop(NULL);return ok;
    }
    return wf_error("Неизвестная команда сценария.");
#undef PAR
#undef INTVAL
#undef IS
}


static void wf_publish(int done){
    char *data=malloc(sizeof(wfc.cache));Buffer b;
    if(!data){atomic_store(&wfc.busy,0);return;}
    binit(&b,data,sizeof(wfc.cache));
    bf(&b,"{\"ok\":%s,\"message\":",wf.ok?"true":"false");bj(&b,wf.message);
    bf(&b,",\"syncLog\":true,\"ledger\":");
    if(!wf.online)bf(&b,"null");
    else if(!cdl_json(&wf.l,&b,wf.search,wf.offset))b.failed=1;
    bf(&b,",\"jobs\":");wf_jobs(&b);
    bf(&b,",\"test\":");if(wf.online)wf_trial_json(&b);else bf(&b,"null");
    bf(&b,",\"videoIp\":");bj(&b,wf.videoIp);
    bf(&b,",\"profiles\":[");
    for(int i=0;i<5;i++){if(i)bf(&b,",");wf_profile_json(&b,&wf.profiles[i]);}
    bf(&b,"],\"armed\":%s,\"first\":%d,\"current\":%d,\"format\":%d,\"offset\":%d,\"search\":",
        wf.run.armed?"true":"false",wf.run.first,wf.observed,wf.format,wf.offset);bj(&b,wf.search);
    bf(&b,",\"video\":%s,\"drives\":%s,\"queues\":%s,\"bmp\":%u,\"labelbmp\":%u,\"boxes\":[",
        wf.vjson[0]?wf.vjson:"null",wf.drives[0]?wf.drives:"[]",wf.queues[0]?wf.queues:"[]",wf.bmp,wf.labelbmp);
    if(wf.online){
        sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT b.id,b.job,b.first,b.last,b.created,b.state,b.attempts,b.spool,j.format FROM wf_boxes b JOIN jobs j ON j.id=b.job ORDER BY b.id DESC LIMIT 50");
        int x=0;
        if(s){
            while(sqlite3_step(s)==SQLITE_ROW){
                bf(&b,"%s{\"id\":%d,\"job\":%d,\"first\":%d,\"last\":%d,\"created\":",x++?",":"",
                    sqlite3_column_int(s,0),sqlite3_column_int(s,1),sqlite3_column_int(s,2),sqlite3_column_int(s,3));
                bj(&b,cdl_text(s,4));bf(&b,",\"state\":");bj(&b,cdl_text(s,5));
                bf(&b,",\"attempts\":%d,\"spool\":%d,\"format\":%d}",sqlite3_column_int(s,6),sqlite3_column_int(s,7),sqlite3_column_int(s,8));
            }
            sqlite3_finalize(s);
        }
    }
    bf(&b,"]}");
    lock(&wfc.mutex);
    copy_s(wfc.cache,sizeof(wfc.cache),b.failed?"{\"ok\":false,\"message\":\"Ошибка чтения журнала СДЭК.\"}":data);
    if(done){wfc.tick++;atomic_store(&wfc.busy,0);}
    unlock(&wfc.mutex);free(data);
}
static void wf_worker(void){
    char root[2400];path_join(root,"local/cdek");
    int dir=make_dir(root);path_join(root,"local/cdek/jobs");make_dir(root);
    wf_defaults();
    if(dir&&cdl_init(&wf.l)&&wf_init_tables()){
        wf.ok=wf.online=1;
        CdekJob j={0};
        if(cdl_active(&wf.l,&j)){
            sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT first FROM wf_position WHERE job=?");
            if(s){
                sqlite3_bind_int(s,1,j.id);
                if(sqlite3_step(s)==SQLITE_ROW){
                    int first=sqlite3_column_int(s,0),min=wf_minimum(&j);
                    if(min>=j.first&&first>=min&&first<=j.last)wf.run.first=first;
                    wf_error("После перезапуска сверьте текущий короб. Автопечать на паузе.");
                }
                sqlite3_finalize(s);
            }
        }
    }else wf_error(*wf.l.error?wf.l.error:"Недоступна база сценария СДЭК.");
    wf_publish(0);
    while(!atomic_load(&app.stop)){
        if(atomic_load(&wfc.busy)){
            wf.ok=1;wf.message[0]=0;
            if(!wf.online)wf_error("Проверьте файлы базы СДЭК и перезапустите SCADA.");
            else wf.ok=wf_action(wfc.p,wfc.n,wfc.engineer);
            if(!wf.message[0])copy_s(wf.message,sizeof(wf.message),wf.ok?"Выполнено":"Операция не подтверждена.");
            wf_publish(1);
        }else if(wf.run.armed&&now_ms()>=wf.poll){
            CdekJob j;
            if(!cdl_active(&wf.l,&j)||j.id!=wf.run.job)wf_stop("Нет подтверждения активного задания.");
            else if(!wf_tick(&j,0,0))wf_stop(NULL);
            wf_publish(0);
        }else pause_ms(50);
    }
    if(wf.l.db||wf.l.locked)cdl_shutdown(&wf.l);
}
#ifdef _WIN32
static DWORD WINAPI wf_entry(LPVOID arg){(void)arg;wf_worker();return 0;}
#else
static void *wf_entry(void *arg){(void)arg;wf_worker();return NULL;}
#endif
static void wf_start(int path_ok){
    mutex_init(&wfc.mutex);atomic_init(&wfc.busy,0);atomic_init(&wfc.abort_auto,0);
    if(!path_ok)return;
#ifdef _WIN32
    wfc.thread=CreateThread(NULL,0,wf_entry,NULL,0,NULL);wfc.started=wfc.thread!=NULL;
#else
    wfc.started=pthread_create(&wfc.thread,NULL,wf_entry,NULL)==0;
#endif
}
static void wf_join(void){
    if(!wfc.started)return;
#ifdef _WIN32
    WaitForSingleObject(wfc.thread,INFINITE);CloseHandle(wfc.thread);
#else
    pthread_join(wfc.thread,NULL);
#endif
}
static void wf_get(Socket sock){
    char *data=malloc(sizeof(wfc.cache)+160);
    if(!data){http_message(sock,503,"Недостаточно памяти.");return;}
    lock(&wfc.mutex);
    int size=snprintf(data,sizeof(wfc.cache)+160,"{\"busy\":%d,\"rev\":%u,\"data\":%s}",atomic_load(&wfc.busy),wfc.tick,
        wfc.cache[0]?wfc.cache:"null");
    unlock(&wfc.mutex);
    if(wfc.started)http_response(sock,200,"application/json; charset=utf-8",(unsigned char*)data,size);
    else http_message(sock,503,"Не запустился модуль СДЭК. Проверьте рабочую папку.");
    free(data);
}
static void wf_post(Socket sock,const char *body,int engineer){
    Pair p[32];int n=json_pairs(body,p,32);const char *action=n>0?pair_get(p,n,"action"):NULL;
    if(!wf_ascii(action,1,18,2)){http_message(sock,400,"Некорректная команда.");return;}
    int pause=!strcmp(action,"pause");
    if(pause)atomic_store(&wfc.abort_auto,1);
    lock(&wfc.mutex);
    int ok=wfc.started&&!atomic_load(&wfc.busy)&&wfc.cache[0]&&cdl_number(pair_get(p,n,"rev"))==(int)wfc.tick;
    if(ok){
        memcpy(wfc.p,p,n*sizeof(Pair));wfc.n=n;wfc.engineer=engineer;
        if(!pause)atomic_store(&wfc.abort_auto,0);
        atomic_store(&wfc.busy,1);
    }
    unlock(&wfc.mutex);
    http_message(sock,ok?202:409,ok?"Принято":"Обновите состояние сценария. Команда не повторялась.");
}
#endif
