#ifndef SCADA_CDEK_TEST_RUN_H
#define SCADA_CDEK_TEST_RUN_H
/* A trial is not a production reservation. No INSERTs in jobs, no changes
   to formats, no USB export, no spooler and no PLC writes. The worker is
   the sole writer. Commit uncertainty *before* each external side effect. */
typedef struct {
    int id,format,first;
    char ip[16],state[24],selected[96];
} WfTrial;

static int wf_trial_get(WfTrial *t){
    *t=(WfTrial){.state="idle",.first=WF_TEST_FIRST};
    sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT id,format,ip,state,selected,start_serial FROM wf_trials WHERE closed IS NULL");
    if(!s)return wf_error(wf.l.error);
    int rc=sqlite3_step(s),ok=rc==SQLITE_DONE;
    if(rc==SQLITE_ROW){
        t->id=sqlite3_column_int(s,0);
        t->format=sqlite3_column_int(s,1);
        copy_s(t->ip,sizeof(t->ip),cdl_text(s,2));
        copy_s(t->state,sizeof(t->state),cdl_text(s,3));
        copy_s(t->selected,sizeof(t->selected),cdl_text(s,4));
        t->first=sqlite3_column_int(s,5);
        ok=t->id>0&&t->format>=1&&t->format<=5&&wf_ip(t->ip)&&sqlite3_step(s)==SQLITE_DONE;
    }
    sqlite3_finalize(s);
    return ok||wf_error("Проверьте журнал испытаний.");
}
static void wf_trial_json(Buffer *b){
    WfTrial t;
    if(!wf_trial_get(&t)){b->failed=1;return;}
    bf(b,"{\"id\":%d,\"format\":%d,\"first\":%d,\"job\":\"" WF_TEST_JOB "\",\"state\":",t.id,t.format,t.first);
    bj(b,t.state);bf(b,",\"ip\":");bj(b,t.ip);bf(b,",\"selectedAt\":");bj(b,t.selected);bf(b,"}");
}
static void wf_forget_video(void){
    wf.vjson[0]=0;wf.bmp=0;wf.format=0;wf.observedAt=0;
}
/* File verification is separate from checking an active trial. Neither
   an ordinary status response nor a positive ACK resolves uncertainty. */
static int wf_trial_rechecked(const char *raw){
    char action[32],job[256];
    return wf_json_num(raw,"$.ok")==1&&wf_json_val(raw,"$.action",action,sizeof action)&&
        !strcmp(action,"testverify")&&wf_json_num(raw,"$.fileVerified")==1&&
        wf_json_num(raw,"$.fieldsSent")==0&&wf_json_num(raw,"$.testActive")==0&&
        wf_json_val(raw,"$.job",job,sizeof job)&&*job&&!wf_test_name(job);
}
static int wf_trial_confirmed(const char *raw,int f,int recovering,char *selected,int cap){
    char job[100],counter[10],expected[10];
    snprintf(expected,sizeof expected,"%09d",WF_TEST_FIRST);
    char action[32];
    if(wf_json_num(raw,"$.ok")!=1||!wf_json_val(raw,"$.action",action,sizeof action)||
       strcmp(action,recovering?"testrecover":"testselect")||wf_json_num(raw,"$.testActive")!=1||
       wf_json_num(raw,"$.allocationTotal")!=10||wf_json_num(raw,"$.allocationPrinted")!=0||
       wf_json_num(raw,"$.batch")!=0||wf_json_num(raw,"$.queueEmpty")!=1||
       wf_json_num(raw,"$.queueFull")!=0)return 0;
    return wf_json_num(raw,"$.fileVerified")==1&&wf_json_num(raw,"$.fieldsSent")==(recovering?0:1)&&
        wf_json_num(raw,"$.testPrefix")==1&&wf_json_val(raw,"$.counterText",counter,sizeof(counter))&&
        !strcmp(counter,expected)&&
        wf_json_num(raw,"$.testVerified")==1&&wf_json_num(raw,"$.remaining")==10&&
        wf_json_num(raw,"$.supplier")==16&&wf_json_num(raw,"$.product")==10+f&&
        wf_json_val(raw,"$.job",job,sizeof(job))&&!strcmp(job,WF_TEST_JOB)&&
        wf_json_val(raw,"$.selectedAt",selected,cap)&&*selected;
}
static int wf_trial_action(WfTrial t,const char *action,Pair *p,int n,int engineer,
                           int (*video)(const char *,WfProfile *)){
    int upload=!strcmp(action,"testupload"),selecting=!strcmp(action,"testselect");
    int finish=!strcmp(action,"testfinish"),verifying=!strcmp(action,"testverify");
    int recovering=!strcmp(action,"testrecover");
    int status=!strcmp(action,"teststatus"),preview=!strcmp(action,"testpreview");
    if(!engineer)return wf_error("Для испытания войдите как инженер.");
    if((!upload&&!selecting&&!verifying&&!recovering&&!finish&&!status&&!preview)||wf.run.armed||
       !cdl_test(&wf.l,"SELECT NOT EXISTS(SELECT 1 FROM jobs WHERE line=4 AND closed IS NULL)"))
        return wf_error("Испытание доступно только без рабочего задания КП4.");
    const char *ip=pair_get(p,n,"ip");
    int f=cdl_number(pair_get(p,n,"format"));
    if(f<1||f>5||!wf_ip(ip))return wf_error("Укажите формат и IPv4 принтера.");
    if(t.id!=cdl_number(pair_get(p,n,"testId"))||(t.id&&(f!=t.format||strcmp(t.ip,ip))))
        return wf_error("Обновите данные испытания. Адрес и формат зафиксированы.");
    WfProfile v={0};v.label.format=f;
    copy_s(v.ip,sizeof(v.ip),ip);copy_s(v.job,sizeof(v.job),WF_TEST_JOB);
    if(status||preview)return video(status?"status":"preview",&v);
    if((selecting||verifying||recovering)&&t.first!=WF_TEST_FIRST)
        return wf_error("Проба из предыдущей версии. Сверьте панель и закройте запись без активации.");
    if(cdl_number(pair_get(p,n,"confirmed"))!=1)return wf_error("Подтвердите действие.");
    if((upload&&t.id)||(selecting&&(!t.id||strcmp(t.state,"uploaded")))||
       (recovering&&(!t.id||strcmp(t.state,"unknown")||*t.selected))||
       (verifying&&(!t.id||strcmp(t.state,"upload_unknown")||*t.selected))||(finish&&!t.id))
        return wf_error("Команда недоступна на этом шаге. Проверьте панель Videojet.");
    int sent=!strcmp(t.state,"unknown")||!strcmp(t.state,"selected");
    if((selecting||recovering||(finish&&sent))&&cdl_number(pair_get(p,n,"verified"))!=1)
        return wf_error("Подтвердите проверку задания и очереди на панели принтера.");
    if((!finish||sent)&&!wf_machine_stopped())
        return wf_error("Остановите КП4. Нужна свежая связь с ПЛК и выключенный автоматический режим.");
    char stamp[40];utc_stamp(stamp);
    if(finish){
        if(!cdl_exec(&wf.l,"UPDATE wf_trials SET closed=%Q WHERE id=%d AND closed IS NULL",stamp,t.id)||
           !cdl_changed(&wf.l,"Испытание уже закрыто."))return wf_error(wf.l.error);
        wf_forget_video();
        copy_s(wf.message,sizeof(wf.message),"Запись испытания закрыта. Команды на принтер не отправлялись.");
        return 1;
    }
    wf_forget_video();
    if(upload){
        if(!cdl_exec(&wf.l,"INSERT INTO wf_trials(format,ip,opened,state,start_serial) VALUES(%d,%Q,%Q,'upload_unknown',%d)",f,ip,stamp,WF_TEST_FIRST))
            return wf_error(wf.l.error);
        t.id=(int)sqlite3_last_insert_rowid(wf.l.db);
    }else if(selecting&&(!cdl_exec(&wf.l,"UPDATE wf_trials SET state='unknown' WHERE id=%d AND state='uploaded' AND closed IS NULL",t.id)
            ||!cdl_changed(&wf.l,"Активация уже запрошена.")))return wf_error(wf.l.error);
    if(!video(action,&v))return 0;
    if(!wf_machine_stopped())return wf_error("Состояние КП4 изменилось. Сверьте принтер и очередь.");
    if(verifying){
        if(!wf_trial_rechecked(wf.vjson))
            return wf_error("Сверка файла не подтверждена. Проверьте активное задание и очередь на Videojet.");
        if(!cdl_exec(&wf.l,"UPDATE wf_trials SET state='uploaded' WHERE id=%d AND format=%d AND ip=%Q "
                "AND start_serial=%d AND state='upload_unknown' AND selected='' AND closed IS NULL",
                t.id,f,ip,WF_TEST_FIRST)||!cdl_changed(&wf.l,"Запись испытания изменилась. Проверьте панель Videojet."))
            return wf_error(wf.l.error);
        copy_s(wf.message,sizeof(wf.message),"Файл на принтере проверен без повторной загрузки. Перед активацией сверьте образец и очередь.");
        return 1;
    }
    char selection[96]="";
    if(upload?wf_json_num(wf.vjson,"$.fileVerified")!=1:!wf_trial_confirmed(wf.vjson,f,recovering,selection,sizeof(selection)))
        return wf_error("Нет подтверждения от принтера. Сверьте задание и очередь, повтор заблокирован.");
    if(!cdl_exec(&wf.l,"UPDATE wf_trials SET state=%Q,selected=%Q WHERE id=%d AND format=%d AND ip=%Q "
                 "AND start_serial=%d AND state=%Q AND selected='' AND closed IS NULL",
                 upload?"uploaded":"selected",selection,t.id,f,ip,WF_TEST_FIRST,upload?"upload_unknown":"unknown")||
       !cdl_changed(&wf.l,"Нет записи о подтверждении."))
        return wf_error(wf.l.error);
    copy_s(wf.message,sizeof(wf.message),upload?
        "Файл на принтере проверен. Проверьте очередь перед активацией.":
        recovering?"Сверено без повторной активации. На Videojet выбран AUTO, подтверждён остаток 10.":
        "Videojet подтвердил [T, начальный номер и лимит 10. До подачи сверьте код на панели.");
    return 1;
}
#endif
