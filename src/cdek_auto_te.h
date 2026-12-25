#ifndef SCADA_CDEK_AUTO_TE_H
#define SCADA_CDEK_AUTO_TE_H
#include "cdek_auto_proof.h"

/* One short [T print allocation, not a production box. Only the CDEK
   worker may poll, commit an intent or start the isolated label worker. */
typedef struct {
    WfTrial trial;
    WfAds base;
    CdekLabel label;
    int seen,lag,initial,delta,final_reads,id,preview_format,preview_auto;
    uint64_t checked,next;
} WfAuto;
static WfAuto tea;

static int te_interrupted(const char *reason){
    wf.run.armed=0;
    if(tea.id>0)cdl_exec(&wf.l,"UPDATE wf_test_labels SET state='interrupted' WHERE id=%d AND state='watching'",tea.id);
    return wf_error(reason);
}

static int te_build(CdekLabel *v,int fmt,const char *printer){
    *v=wf.profiles[fmt-1].label;
    v->format=fmt;v->first=WF_TEST_FIRST;v->last=v->first+9;v->qty=10;
    if(!printer||strlen(printer)>=sizeof(v->printer))return wf_error("Проверьте имя очереди TE200.");
    copy_s(v->printer,sizeof(v->printer),printer);
    if(!*v->sku)copy_s(v->sku,sizeof(v->sku),"ТЕСТ");
    if(!*v->title)snprintf(v->title,sizeof(v->title),"Пакет СДЭК А%d",fmt);
    if(!*v->maker)copy_s(v->maker,sizeof(v->maker),"Проверка TSC TE200");
    copy_s(v->lot,sizeof(v->lot),"ТЕСТ КП4");
    copy_s(v->packer,sizeof(v->packer),"ТЕСТ");
    copy_s(v->inspector,sizeof(v->inspector),"ТЕСТ");
    copy_s(v->shift,sizeof(v->shift),"ТЕСТ");
    time_t ts=time(NULL);struct tm tmv;
#ifdef _WIN32
    if(localtime_s(&tmv,&ts))return wf_error("Проверьте дату компьютера.");
#else
    if(!localtime_r(&ts,&tmv))return wf_error("Проверьте дату компьютера.");
#endif
    strftime(v->date,sizeof(v->date),"%d.%m.%Y",&tmv);
    return cdlb_validate(v,wf.message,sizeof(wf.message));
}
static int te_check(CdekLabel *v,int automatic){
    char res[4096];
    if(!*v->printer)return wf_error("Сначала выберите очередь TE200.");
    return wf_label_file(v,automatic?"autocheck":"democheck",res,sizeof(res));
}
static int te_register(CdekLabel *v,int trial,int lag,const char *state){
    char utc[40];utc_stamp(utc);
    if(!cdl_exec(&wf.l,"INSERT INTO wf_test_labels(trial,format,printer,created,state,lag)"
        " VALUES(%d,%d,%Q,%Q,%Q,%d)",trial,v->format,v->printer,utc,state,lag))
        return wf_error("Уже есть запись этой пробы или недоступен журнал. Проверьте очередь TE200.");
    return (int)sqlite3_last_insert_rowid(wf.l.db);
}
static int te_submit(CdekLabel *v,int id,int automatic){
    /* State 'sending' is durable before invoking the driver. A timeout,
       crash or unacknowledged spool cannot automatically repeat the label. */
    char res[4096]={0};
    int ok=!atomic_load(&app.stop)&&!atomic_load(&wfc.abort_auto)&&
        wf_label_file(v,automatic?"autoprint":"demoprint",res,sizeof(res));
    int spool=ok?wf_json_num(res,"$.spoolId"):0;
    ok=ok&&spool>0;
    if(!cdl_exec(&wf.l,"UPDATE wf_test_labels SET state=%Q,spool=%d WHERE id=%d AND state='sending'",
       ok?"queued":"unknown",ok?spool:0,id)||!sqlite3_changes(wf.l.db))
        return wf_error("Результат не записан. Не повторяйте печать, проверьте очередь TE200.");
    if(!ok)return wf_error("Результат печати неизвестен. Проверьте очередь и выход TE200. Автоповтора нет.");
    snprintf(wf.message,sizeof(wf.message),"%s · очередь Windows №%d. Проверьте выход TE200.",
             automatic?"AUTO 10/10 · тестовая этикетка":"Пробная этикетка",spool);
    return 1;
}
/* Imaging parameters and printer information are two replies. A print
   between them can advance Batch by one or two. Wait for another read of
   this same selection. A split snapshot can never count as a final read. */
static int te_between_prints(const WfTrial *t,const char *r){
    char selection[96],job[64],fault[32];
    int batch=wf_json_num(r,"$.batch"),xml=wf_json_num(r,"$.allocationPrinted");
    return wf.run.armed&&!tea.final_reads&&wf_auto_status_shape(r)&&
        xml>=tea.seen&&xml<10&&batch>xml&&batch<=10&&batch-xml<=2&&
        wf_json_num(r,"$.allocationTotal")==10&&wf_json_num(r,"$.remaining")==10-xml&&
        wf_json_num(r,"$.total")-batch==tea.initial&&
        wf_json_num(r,"$.testPrefix")==1&&wf_json_num(r,"$.testActive")==1&&
        wf_json_num(r,"$.supplier")==16&&wf_json_num(r,"$.product")==10+t->format&&
        wf_json_num(r,"$.queueEmpty")==1&&wf_json_num(r,"$.queueFull")==0&&
        wf_json_val(r,"$.job",job,sizeof job)&&!strcmp(job,WF_TEST_JOB)&&
        wf_json_val(r,"$.selectedAt",selection,sizeof selection)&&!strcmp(selection,t->selected)&&
        wf_json_val(r,"$.fault",fault,sizeof fault)&&(!*fault||!strcmp(fault,"PrintLimitReached")||!strcmp(fault,"E1005"));
}
static int te_read(WfTrial t,int *count){
    WfProfile v={0};v.label.format=t.format;
    copy_s(v.ip,sizeof(v.ip),t.ip);copy_s(v.job,sizeof(v.job),WF_TEST_JOB);
    char reason[512];
    if(!wf_video("status",&v))return 0;
    if(!wf_auto_proof(&t,wf.vjson,count,reason,sizeof(reason))){
        if(te_between_prints(&t,wf.vjson)){
            *count=-1;
            return 1;
        }
        return wf_error(reason);
    }
    return 1;
}
static int te_action(const char *action,WfTrial t,Pair *p,int n,int engineer){
    if(!engineer)return wf_error("Для настройки TE200 войдите как инженер.");
    int fmt=cdl_number(pair_get(p,n,"format")),lag=cdl_number(pair_get(p,n,"lag"));
    int demo=!strcmp(action,"teprint"),arm=!strcmp(action,"teauto");
    int preview=!strcmp(action,"tepreview"),check=!strcmp(action,"techeck");
    if(!preview&&!check&&!demo&&!arm)return wf_error("Неизвестная команда TE200.");
    if(fmt<1||fmt>5||lag<0||lag>20||cdl_number(pair_get(p,n,"testId"))!=t.id||(t.id&&fmt!=t.format))
        return wf_error("Сверьте формат, пробу AUTO и поправку 0–20.");
    CdekLabel label;
    if(!te_build(&label,fmt,pair_get(p,n,"printer")))return 0;
    if(preview){
        char res[4096];
        int automatic=cdl_number(pair_get(p,n,"autoView"))==1;
        if(!wf_label_file(&label,automatic?"autopreview":"demopreview",res,sizeof(res)))return 0;
        tea.preview_format=fmt;tea.preview_auto=automatic;
        copy_s(wf.message,sizeof(wf.message),"Предпросмотр тестовой этикетки. Печать не запрошена.");
        return 1;
    }
    if(!check&&cdl_number(pair_get(p,n,"confirmed"))!=1)return wf_error("Подтвердите печать.");
    if(arm&&(!t.id||strcmp(t.state,"selected")||!*t.selected||t.first!=WF_TEST_FIRST||
        cdl_number(pair_get(p,n,"verified"))!=1||!wf_machine_stopped()||
        !cdl_test(&wf.l,"SELECT NOT EXISTS(SELECT 1 FROM jobs WHERE line=4 AND closed IS NULL)")))
        return wf_error("Нужны остановленная КП4 и подтверждённая проба AUTO 0/10.");
    if(!te_check(&label,arm))return 0;
    if(check){
        copy_s(wf.message,sizeof(wf.message),"Проверены очередь, драйвер и размер. Для проверки бумаги напечатайте один образец.");
        return 1;
    }
    if(demo){
        int id=te_register(&label,0,lag,"sending");
        return id>0&&te_submit(&label,id,0);
    }
    int count=-1;
    if(!te_read(t,&count))return 0;
    WfAds base=wf_ads();
    if(count||!base.ok||!wf_machine_stopped()||atomic_load(&wfc.abort_auto))
        return wf_error("Отмена. Нужны подтверждённые 0/10, останов и свежие данные КП4.");
    int id=te_register(&label,t.id,lag,"watching");if(!id)return 0;
    tea=(WfAuto){.trial=t,.label=label,.base=base,.initial=wf_json_num(wf.vjson,"$.total"),
        .id=id,.lag=lag,.checked=now_ms(),.next=now_ms()+1000,
        .preview_format=tea.preview_format,.preview_auto=tea.preview_auto};
    wf.run.armed=1;
    copy_s(wf.message,sizeof(wf.message),"Наблюдение AUTO включено. После подтверждения 10/10 будет отправлена одна тестовая этикетка.");
    return 1;
}
static int te_valid_ads(WfAds a){
    return a.ok&&a.epoch==tea.base.epoch&&a.total>=tea.base.total&&
           a.total-tea.base.total>=tea.delta&&a.total-tea.base.total<=20;
}
static int te_poll(void){
    if(!wf.run.armed||tea.id<=0)return 0;
    WfTrial t;
    if(atomic_load(&wfc.abort_auto)||atomic_load(&app.stop))
        return te_interrupted("Автопечать тестовой этикетки отключена.");
    if(now_ms()-tea.checked>15000||!te_valid_ads(wf_ads())||
       !wf_trial_get(&t)||t.id!=tea.trial.id||strcmp(t.ip,tea.trial.ip)||t.format!=tea.trial.format||
       strcmp(t.selected,tea.trial.selected)||strcmp(t.state,"selected")||t.first!=WF_TEST_FIRST)
        return te_interrupted("Потеряны связь с КП4 или привязка к пробе. Автопечать отключена.");
    int count=-1;
    if(!te_read(t,&count)){
        char why[640];copy_s(why,sizeof why,wf.message);
        return te_interrupted(why);
    }
    WfAds a=wf_ads();
    if(count<0&&now_ms()-tea.checked<10000&&te_valid_ads(a)&&!atomic_load(&wfc.abort_auto)){
        tea.next=now_ms()+450;
        copy_s(wf.message,sizeof(wf.message),"Счётчики изменились во время чтения. Ждём согласованные данные.");
        return 1;
    }
    if(now_ms()-tea.checked>15000||!te_valid_ads(a)||count<tea.seen||
       wf_json_num(wf.vjson,"$.total")-count!=tea.initial||atomic_load(&wfc.abort_auto))
        return te_interrupted("Нарушена последовательность показаний. Этикетка не отправлена.");
    tea.checked=now_ms();tea.delta=a.total-tea.base.total;
    tea.seen=count;tea.next=now_ms()+900;
    if(count<10||++tea.final_reads<2){
        snprintf(wf.message,sizeof(wf.message),"Videojet %d/10 · прирост счётчика КП4 %d. %s",count,tea.delta,
            count==10?"Сверяем завершение.":"Ожидание лимита.");
        return 1;
    }
    /* A test print range, never a confirmation that the material has
       reached the knife. No jog, reset, select or fault-clear commands. */
    if(!te_check(&tea.label,1)){
        char why[640];copy_s(why,sizeof why,wf.message);return te_interrupted(why);
    }
    if(now_ms()-tea.checked>10000||!te_valid_ads(wf_ads())||atomic_load(&wfc.abort_auto)||
       !cdl_exec(&wf.l,"UPDATE wf_test_labels SET state='sending' WHERE id=%d AND trial=%d AND state='watching'",
           tea.id,t.id)||!sqlite3_changes(wf.l.db))
        return te_interrupted("Не удалось подтвердить отправку. Автопечать отключена.");
    wf.run.armed=0;
    return te_submit(&tea.label,tea.id,1);
}
static void te_json(Buffer *b){
    bf(b,",\"te\":{\"version\":1,\"trial\":%d,\"seen\":%d,\"cuts\":%d,\"lag\":%d,\"previewFormat\":%d,\"previewAuto\":%d,\"history\":[",
        tea.trial.id,tea.seen,tea.delta,tea.lag,tea.preview_format,tea.preview_auto);
    if(wf.online){
        sqlite3_stmt *s=cdl_stmt(&wf.l,"SELECT id,trial,format,printer,created,state,lag,spool FROM wf_test_labels ORDER BY id DESC LIMIT 50");
        if(!s){b->failed=1;return;}
        int num=0;
        while(sqlite3_step(s)==SQLITE_ROW){
            bf(b,"%s{\"id\":%d,\"trial\":%d,\"format\":%d,\"printer\":",num++?",":"",sqlite3_column_int(s,0),sqlite3_column_int(s,1),sqlite3_column_int(s,2));
            bj(b,cdl_text(s,3));bf(b,",\"created\":");bj(b,cdl_text(s,4));bf(b,",\"state\":");bj(b,cdl_text(s,5));
            bf(b,",\"lag\":%d,\"spool\":%d}",sqlite3_column_int(s,6),sqlite3_column_int(s,7));
        }
        sqlite3_finalize(s);
    }
    bf(b,"]}");
}
#endif
