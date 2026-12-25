#ifndef SCADA_CDEK_AUTO_PROOF_H
#define SCADA_CDEK_AUTO_PROOF_H
/* Evidence for the ten-print [T trial only. Call immediately after successful
   status on the trial IP, never on a cached acknowledgement. The caller owns
   freshness, ADS/session continuity, monotonic totals and the one-shot latch.
   Nothing here authorizes machine motion, clears a fault or proves a cut. */
static int wf_auto_status_shape(const char *raw){
    /* wf_json_num also understands decimal strings, so validate the types
       of the fields that gate a label before extracting their values. */
    const char *sql=
        "SELECT CASE WHEN json_valid(?1) THEN json_type(?1)='object' AND "
        "NOT EXISTS(SELECT 1 FROM json_each(?1) GROUP BY key HAVING count(*)>1) AND "
        "NOT EXISTS(SELECT 1 FROM json_each(?1) WHERE instr(key,char(0)) OR "
        "(type='text' AND instr(value,char(0))) OR CASE "
        "WHEN key IN ('ok','fieldsSent','testActive','testVerified','limitVerified','testPrefix') "
        "THEN type NOT IN ('true','false') "
        "WHEN key IN ('action','job','selectedAt','counterText','fault','error') THEN type!='text' "
        "WHEN key IN ('batch','total','flags','faultType','counterValue','product','supplier',"
        "'allocationTotal','allocationPrinted','remaining','queueEmpty','queueFull') THEN type!='integer' "
        "ELSE 0 END) END";
    sqlite3_stmt *st=NULL;
    int ok=wf.l.db && raw && sqlite3_prepare_v2(wf.l.db,sql,-1,&st,NULL)==SQLITE_OK &&
        sqlite3_bind_text(st,1,raw,-1,SQLITE_STATIC)==SQLITE_OK &&
        sqlite3_step(st)==SQLITE_ROW && sqlite3_column_int(st,0)==1;
    sqlite3_finalize(st);
    return ok;
}
static int wf_auto_proof(const WfTrial *t,const char *raw,int *printed,char *reason,size_t cap){
    if(printed)*printed=-1;
    if(!reason||!cap||!printed)return 0;
    *reason=0;
#define AUTO_REJECT(msg) do{copy_s(reason,cap,msg);return 0;}while(0)
    if(!t||t->id<=0||strcmp(t->state,"selected")||!*t->selected||t->format<1||t->format>5||
       t->first!=WF_TEST_FIRST||!wf_ip(t->ip))
        AUTO_REJECT("Нужна подтверждённая активация текущего теста AUTO.");
    if(!wf_auto_status_shape(raw))
        AUTO_REJECT("Некорректный ответ модуля Videojet. Проверьте комплект SCADA.");
    char action[32],job[100],selected[96],counter[10],fault[384],error[32];
#define AUTO_NUM(key) wf_json_num(raw,"$." #key)
#define AUTO_TEXT(key,dest) wf_json_val(raw,"$." #key,dest,sizeof(dest))
    if(AUTO_NUM(ok)!=1||AUTO_NUM(fieldsSent)!=0||!AUTO_TEXT(action,action)||strcmp(action,"status")||
       !AUTO_TEXT(error,error)||*error)
        AUTO_REJECT("Нет успешного ответа на чтение состояния Videojet.");
    if(AUTO_NUM(testActive)!=1||!AUTO_TEXT(job,job)||strcmp(job,WF_TEST_JOB)||
       !AUTO_TEXT(selectedAt,selected)||strcmp(selected,t->selected))
        AUTO_REJECT("Сменилось задание AUTO или время его активации.");
    if(AUTO_NUM(testPrefix)!=1||AUTO_NUM(product)!=10+t->format||AUTO_NUM(supplier)!=16)
        AUTO_REJECT("Не совпадают тестовый префикс [T, формат или поставщик 16.");
    if(AUTO_NUM(queueEmpty)!=1||AUTO_NUM(queueFull)!=0)
        AUTO_REJECT("Пустая очередь Videojet не подтверждена.");
    const int count=AUTO_NUM(allocationPrinted);
    if(AUTO_NUM(allocationTotal)!=10||count<0||count>10||AUTO_NUM(remaining)!=10-count||
       AUTO_NUM(batch)!=count||AUTO_NUM(total)<count)
        AUTO_REJECT("Не согласованы лимит 10, остаток и счётчики Videojet.");
    /* Some snapshots expose the last printed value, others the next value.
       In neither case is the next value part of the issued range. */
    const int next=t->first+count,v=AUTO_NUM(counterValue);
    if(!AUTO_TEXT(counterText,counter)||!wf_ascii(counter,9,9,0)||cdl_number(counter)!=v||
       (v!=next&&!(count>0&&v==next-1)))
        AUTO_REJECT("Значение счётчика поля 5 расходится с числом отпечатков.");
    const int flags=AUTO_NUM(flags),type=AUTO_NUM(faultType);
    if(!AUTO_TEXT(fault,fault)||flags<0||type<0||type>32767)
        AUTO_REJECT("Не подтверждено состояние Videojet.");
    if(*fault||type||(flags&4)){
        if(count!=10||AUTO_NUM(limitVerified)!=1||AUTO_NUM(testVerified)!=0||
           (flags!=4&&flags!=6)||type==0||(strcmp(fault,"PrintLimitReached")&&strcmp(fault,"E1005")))
            AUTO_REJECT("Ошибка Videojet или не подтверждено завершение AUTO при E1005.");
    }else if((flags&~0x32)||AUTO_NUM(testVerified)!=1||AUTO_NUM(limitVerified)!=0)
        AUTO_REJECT("Не подтверждены поля, лимит или состояние AUTO. Сверьте панель Videojet.");
    *printed=count;
    return 1;
#undef AUTO_TEXT
#undef AUTO_NUM
#undef AUTO_REJECT
}
#endif
