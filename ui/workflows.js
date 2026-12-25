window.SCADA_WORKFLOWS={create:function create(root,ctx) {
    'use strict';
    const {api,token,isEngineer,I18n,toast}=ctx,page=root.querySelector('.wf-cdek');
    if(!page)return;
    const el=s=>page.querySelector(s),esc=s=>String(s??'').replace(/[<>"'&]/g,k=>`&#${k.charCodeAt(0)};`);
    const pad=n=>String(n).padStart(9,'0'),range=(a,b)=>`${pad(a)}–${pad(b)}`;
    const when=x=>x?new Date(x).toLocaleString(I18n.locale):'—';
    const btn=(id,label,style='',off=false)=>`<button type="button" class="${style}" data-wf="${id}" ${off?'disabled':''}>${esc(label)}</button>`;
    const inp=(id,title,value='',extra='')=>`<label>${esc(title)}<input name="${id}" value="${esc(value)}" ${extra}></label>`;
    const pick=(id,title,list,selected)=>`<label>${esc(title)}<select name="${id}">${list.map(([k,v])=>`<option value="${esc(k)}" ${String(k)===String(selected)?'selected':''}>${esc(v)}</option>`).join('')}</select></label>`;
    const trialFirst=12345,trialCode=(f,n)=>`[T1${f}]16${pad(n)}`;
    const fmts=[1,2,3,4,5].map(x=>[x,`А${x} · [T1${x}]`]),lags={};
    let testIp='',testView='',active=false,tab=6,fmt=2,data,rev=-1,fetching=false,sending=false,role,wait=false,interval,renderKey='',dialog,pendingText='',queue='';
    const name=k=>el(`[name="${k}"]`), val=k=>name(k)?.value.trim()??'';
    const p=()=>data.profiles[fmt-1], j=()=>data.ledger.active;
    const wrap=(h,body,wide='')=>`<article class="${wide}"><h3>${h}</h3>${body}</article>`;
    const row=(...body)=>`<div class="wf-row">${body.join('')}</div>`;
    const note=(x,tone='')=>`<p class="${tone}">${esc(x)}</p>`;
    const section=(...parts)=>`<div class="wf-panels">${parts.join('')}</div>`;
    function confirmAction(title,text,yes,check='',caption='Подтвердить') {
        if(dialog?.open)return;
        dialog=el('dialog');
        dialog.innerHTML=`<h3>${esc(title)}</h3><p>${esc(text)}</p>
          ${check?`<label class="wf-check"><input type="checkbox" name="verified">${esc(check)}</label>`:''}
          <div>${btn('cancel','Отмена')}${btn('confirm',caption,'wf-primary',!!check)}</div>`;
        const confirm=dialog.querySelector('[data-wf=confirm]');
        if(check)dialog.querySelector('input').onchange=e=>{confirm.disabled=!e.target.checked;};
        dialog.querySelector('[data-wf=cancel]').onclick=()=>dialog.close();
        confirm.onclick=()=>{if(!dialog.open||confirm.disabled)return;confirm.disabled=true;dialog.close();yes();};
        dialog.showModal();
    }
    function setup(){
        const l=data.ledger;
        if(!role)return wrap('Требуется инженер',note('Войдите под профилем инженера для переноса базы или первого запуска.'));
        return section(
            !l.review?wrap('Перенос INNTEK-CDEK',
                note('Закройте задания и остановите выдачу на старом ноутбуке. Скопируйте его последнюю резервную копию как local/cdek/import.sqlite3 и положите рядом control.json.')+
                btn('import','Перенести базу','wf-primary'),'wf-wide'):'',
            wrap(l.review?'Сверка после переноса':'Новая база',
                note(l.review?'Сверьте все пять следующих номеров с последними выданными диапазонами. Задания из копии будут закрыты.':'Если номера уже выдавались, сначала перенесите базу. Ноль допустим только для нового формата.','warn')+
                row(...l.next.map((x,i)=>inp('a'+(i+1),'А'+(i+1)+' · следующий',l.review?pad(x):'','inputmode="numeric" maxlength="10"')))+
                btn(l.review?'review':'setup',l.review?'Подтвердить сверку':'Задать начальные номера',l.review?'wf-primary':''),'wf-wide'));
    }
    function history(l,a){
        return wrap('Найти линию по коду пакета',
            row(inp('search','Код целиком или 9 цифр',data.search,'maxlength="16"'),btn('find','Найти','wf-primary'),btn('reset','Все записи'))+
            note('Девять цифр могут встречаться у нескольких форматов. Результат показывает выдачу диапазона.')+
            `<table><thead><tr><th>№ · Линия</th><th>Оператор</th><th>Диапазон</th><th>Открыто</th><th>Закрыто</th></tr></thead><tbody>${l.history.map(x=>`<tr><td>${x.id} · КП${x.line}</td><td>${esc(x.operator)}</td><td>А${x.format} · ${range(x.first,x.last)}</td><td>${esc(when(x.opened))}</td><td>${esc(when(x.closed))}</td></tr>`).join('')}</tbody></table>`+
            row(btn('prev','← Назад','',!data.offset),btn('next','Далее →','',!l.more)))+
            wrap('Ранее выданные этикетки',data.boxes.map(b=>row(`<strong>№${b.id} · А${b.format} · ${range(b.first,b.last)}</strong>`,note(when(b.created)+' · '+(b.state==='queued'?`Очередь №${b.spool}`:'Нужно проверить')+` · Попыток ${b.attempts}`))).join('')||note('Журнал пуст.'));
    }
    function admin(l){
        if(!l.initialized||l.review)return setup();
        return section(wrap('Следующие свободные номера',l.next.map((v,i)=>row(`<b>А${i+1}</b>`,`<strong>${pad(v)}</strong>`)).join('')+
            (role?btn('backup','Создать резервную копию','',data.armed)+note(l.lastBackup||'local/cdek/'):'')+note('Выдавайте номера с одного компьютера. Закройте старую программу.')),
            wrap('Операторы',role?l.operators.map(x=>row(inp('op'+x.id,x.active?'':'Скрыт',x.name),btn('op'+x.id,'Сохранить'),btn('hide'+x.id,x.active?'Скрыть':'Вернуть'))).join('')+
            row(inp('op0','Новый оператор'),btn('op0','Добавить')):note('Для изменений войдите как инженер.')));
    }


    function trialPage(l,a,q){
        const t=data.test,locked=!!t.id,ip=locked?t.ip:testIp||q.ip;
        const idle=t.state==='idle',loaded=t.state==='uploaded',selected=t.state==='selected';
        const pendingFile=t.state==='upload_unknown',uncertain=!idle&&!loaded&&!selected&&!pendingFile;
        const recoverable=locked&&t.state==='unknown'&&!t.selectedAt&&t.first===trialFirst;
        const v=(locked||testView===ip)&&data.videoIp===ip?data.video:null;
        const legacy=t.first!==trialFirst;
        const valid=selected&&!legacy&&(v?.testVerified||v?.limitVerified&&v.remaining===0)&&v.testPrefix===true&&
            typeof v.counterText==='string'&&/^\d{9}$/.test(v.counterText)&&
            +v.counterText>=trialFirst&&+v.counterText<=trialFirst+(v.remaining===0?10:9)&&
            (v.remaining!==10||v.counterText===pad(trialFirst))&&v.job===t.job&&v.selectedAt===t.selectedAt&&
            v.product===10+fmt&&v.supplier===16&&Number.isInteger(v.remaining)&&v.remaining>=0&&v.remaining<=10;
        const first=trialCode(fmt,t.first),last=trialCode(fmt,t.first+9);
        const codes=`<div class="wf-codes"><span>Первый</span><strong>${first}</strong><span>Десятый</span><strong>${last}</strong></div>`;
        const title=legacy?'Проба из прошлой версии':idle?'Подготовка принтера':pendingFile?'Проверьте файл на принтере':
            loaded?'Активация задания':selected?'Контроль тиража':'Нужна сверка на принтере';
        const details=locked?row(`<strong>А${fmt}</strong><span>${esc(t.ip)}</span>`):
            row(pick('format','Формат',fmts.map(([f])=>[f,`А${f} · [T1${f}]`]),fmt),inp('testip','IP Videojet',ip,'inputmode="decimal" maxlength="15"'));
        const tools=row(btn('teststatus',selected?'Считать остаток':'Проверить связь','',!role),
            btn('testpreview','Активный оттиск','',!role));
        const op=legacy?'':idle?btn('testupload','Загрузить тестовый шаблон','wf-primary',!role):
            pendingFile&&locked?btn('testverify','Сверить файл','wf-primary',!role):
            recoverable?btn('testrecover','Сверить активное','wf-primary',!role):
            loaded?btn('testselect','Активировать 10 отпечатков','wf-primary',!role):'';
        const done=locked&&!data.armed?btn('testfinish',loaded||pendingFile?'Закрыть проверку':'Завершить тест','',!role):'';
        const hint=data.armed?'Автопечать включена. Смотрите вкладку «Контроль».':!role?'Войдите как инженер.':legacy?'Не запускайте КП4. Сверьте задание и очередь на панели. Закройте прошлую пробу.':idle?'Остановите КП4. Загрузка сохранит шаблон без запуска печати.':
            pendingFile?'Команда активации не отправлена. Остановите КП4 и нажмите «Сверить файл». SCADA прочитает AUTO без повторной загрузки.':
            loaded?'На Videojet выделите AUTO без «ОК». Проверьте образец и нажмите «Отмена». При несовместимости закройте проверку.':
            recoverable?'Не запускайте КП4. Если на панели AUTO и 0 / 10, сверьте активное задание без повторной активации.':
            uncertain?'Не отправляйте команду повторно. Проверьте задание и очередь на панели.':
            !valid?'Не запускайте КП4. Сверьте задание, префикс [T, номер и лимит на панели. Считайте остаток.':
            v.remaining===0?'Лимит исчерпан. Остановите КП4 и проверьте десятый пакет.':
            'Для этикетки включите автопечать до подачи при 0/10. Запуск КП4 выполняет оператор.';
        return section(wrap(title,details+
            (selected&&valid?`<div class="wf-meter"><strong>Осталось ${v.remaining} из 10</strong> по последнему чтению</div><progress max="10" value="${10-v.remaining}"></progress>`:'')+
            note(hint,legacy||pendingFile||uncertain||selected&&!valid?'warn':'')+(data.armed?row(btn('go2','Открыть контроль','wf-primary'),btn('pause','Отключить автопечать','wf-danger')):
              selected?tools+row(btn('go2','К автопечати','wf-primary'),done):row(op,done)+tools)),
            wrap(esc(t.job),codes+note(!legacy&&!selected&&!uncertain?'В шаблоне стоит [P. При активации SCADA подставит [T. Вручную AUTO не запускайте.':'Образцы с буквой T отложите отдельно. Рабочие номера не расходуются.')+
              (selected||uncertain?note('После перезагрузки Videojet не продолжайте тест.','warn'):'')+
              (v&&data.format===fmt?'<div class="wf-readback">'+note('На принтере · '+(v.job||'задание не выбрано')+(v.fault?' · '+v.fault:''),v.fault?'warn':'')+
              (!selected&&v.queueEmpty!=null&&v.queueFull!=null?
                (v.queueEmpty===1&&v.queueFull===0?note('Очередь пуста','good'):note('Проверьте очередь заданий Videojet','warn')):'')+
              (data.bmp?preview('image','Отпечаток Videojet'):'')+'</div>':''))
        );
    }
    const te=()=>data.te||{history:[]};
    const lastTrial=()=>data.test.id?te().history.find(x=>x.trial===data.test.id):null;
    const validQueue=()=>!!queue&&data.queues.includes(queue);
    const testNames={queued:'Передано в очередь',unknown:'Проверьте очередь',watching:'Идёт контроль',interrupted:'Контроль прерван',sending:'Отправка'};
    const codes=f=>'<div class="wf-codes"><span>Первый</span><strong>'+trialCode(f,trialFirst)+'</strong><span>Десятый</span><strong>'+trialCode(f,trialFirst+9)+'</strong></div>';
    function oldJob(a){
        return wrap('На КП4 открыто прежнее задание №'+a.id,
            '<div class="wf-serial">А'+a.format+' · '+range(a.first,a.last)+'</div>'+note(a.operator+' · '+when(a.opened))+
            note('AUTO доступен только после завершения этого задания. Если тираж ещё идёт, оставьте его открытым. Ранее выданные номера останутся занятыми.','warn')+
            row(btn('close','Закрыть прежнее задание','wf-danger',!role),btn('go3','Проверить TE200')),'wf-wide');
    }
    function tePage(){
        const t=data.test,armed=data.armed,items=te().history,latest=items[0],found=validQueue();
        const choices=[['','Выберите TE200'],...data.queues.map(x=>[x,x])];
        const shown=data.labelbmp&&te().previewFormat===fmt;
        const left=wrap('TSC TE200 · 75 × 120 мм',
            row(pick('printer','Очередь печати Windows',choices,found?queue:''),btn('queues','Найти TE200','',!role||armed))+
            row(t.id?'<strong>А'+t.format+' · 10 шт.</strong>':pick('format','Формат',fmts,fmt),
                inp('lag','До ножа, шт. (0–20)',String(lags[fmt]??p().lag),'inputmode="numeric" maxlength="2" '+(armed?'readonly':'')))+
            row(btn('techeck','Проверить очередь','',!found||!role||armed),btn('teprint','Печать образца','wf-primary',!found||!role||armed))+
            note('Один образец с пометкой «ТЕСТ». Videojet и КП4 не задействованы.')+
            (latest?note((latest.trial?'AUTO №'+latest.trial:'Образец')+' · '+testNames[latest.state]+(latest.spool?' №'+latest.spool:''),latest.state==='queued'?'good':'warn'):'')+
            row(btn(t.state==='selected'?'go2':'go6',t.state==='selected'?'К автопечати →':'К Videojet →')));
        const right=wrap(shown?(te().previewAuto?'Макет · Тираж AUTO':'Макет · Образец TE200'):'Макет этикетки',
            row(btn('tepreview','Образец TE200','',!role||armed),btn('teview','Этикетка AUTO','',!role||armed))+
            (shown?preview('label','Тестовая этикетка короба'):codes(fmt)+note('75 мм поперёк рулона, 120 мм по подаче. Предпросмотр доступен без подключённого принтера.')));
        return section(left,right);
    }
    function monitor(){
        const t=data.test,z=te(),armed=data.armed,entry=lastTrial(),live=z.trial===t.id&&!!t.id,printer=entry?.printer||queue;
        if(!t.id||t.state!=='selected'||t.first!==trialFirst)return wrap('Контроль тестового тиража',
            note('Сначала проверьте образец на TE200. Для автопечати активируйте AUTO и оставьте счётчик на 0/10 до включения контроля.')+
            row(btn('go3','Проверить TE200'),btn('go6','К Videojet','wf-primary')));
        const n=live?z.seen:null,lag=live?z.lag:(lags[fmt]??p().lag);
        const estimate=Number.isInteger(n)&&n>lag?pad(trialFirst+n-1-lag):'—';
        const first=entry?testNames[entry.state]+(entry.spool?' №'+entry.spool:''):'Автопечать тестовой этикетки';
        const left=wrap(first,
            note(printer?'TE200 · '+printer:'Выберите принтер на вкладке TE200.',printer?'':'warn')+
            (live?'<div class="wf-meter"><strong>Videojet '+n+' / 10</strong> · КП4 +'+z.cuts+'</div><progress max="10" value="'+n+'"></progress>':'')+
            (armed?row(btn('pause','Отключить автопечать','wf-danger')):
             entry?note(entry.state==='queued'?'Проверьте этикетку на выходе TE200. Номер очереди не подтверждает выход бумаги.':'Повторная отправка этой пробы заблокирована. Проверьте очередь и состояние принтера.','warn'):
             row(btn('go3','К TE200'),btn('teauto','Включить автопечать','wf-primary',!validQueue()||!role)))+
            note(armed?'Контроль продолжается и при выходе из сценария. Отключение не отменяет отправленную этикетку.':
              'Одна тестовая этикетка по двум подтверждениям 10/10. Станок запускает оператор. E1005 может остановить КП4 через реле.')+
            row(btn('report','Сохранить отчёт','',!role),btn('go6','К Videojet')));
        const right=wrap('Печать и резка · А'+fmt,codes(fmt)+
            '<div class="wf-row"><span>Поправка '+esc(lag)+' шт.</span><strong>У ножа ≈ '+estimate+'</strong></div>'+
            note('Диапазон этикетки относится к печати. При остановке часть образцов может оставаться между головкой и ножом.','warn')+
            (live?note('Сверьте первый и десятый оттиски сканером. Проверьте, не вышел ли пакет без кода.'):''));
        return section(left,right);
    }
    function labelHistory(){
        return wrap('Проверки TE200',te().history.length?
            '<table><thead><tr><th>Время</th><th>Проба</th><th>Принтер</th><th>Результат</th></tr></thead><tbody>'+
            te().history.map(r=>'<tr><td>'+esc(when(r.created))+'</td><td>А'+r.format+' · '+(r.trial?'AUTO №'+r.trial:'Образец')+
                '</td><td>'+esc(r.printer)+'</td><td>'+esc(testNames[r.state])+(r.spool?' №'+r.spool:'')+'</td></tr>').join('')+
            '</tbody></table>':note('Здесь будут последние 50 попыток печати тестовых этикеток.'));
    }
    function draw(){
        if(!data?.ledger){page.innerHTML=note(data?.message||'Открытие базы…','warn');return;}
        const l=data.ledger,a=j(),t=data.test;
        if(t?.id)fmt=t.format;
        const top=el('.wf-content')?.scrollTop||0;
        const back='<button type="button" data-page="workflows">‹ Сценарии</button>';
        const nav=(i,title)=>btn('go'+i,title,tab===i?'wf-active':'');
        const bar=back+nav(6,'Videojet AUTO')+nav(3,'TSC TE200')+nav(2,data.armed?'● Контроль':'Контроль')+nav(4,'Журнал')+nav(5,'База');
        const step=t.state==='idle'||t.state==='upload_unknown'?0:t.state==='uploaded'?1:2;
        const strip='<b>КП4 · Тест 10 пакетов</b>'+(tab===6&&!a?
            ['1. Загрузка','2. Активация','3. Сверка'].map((x,i)=>'<span class="wf-stage '+(step===i?'wf-current':'')+'">'+x+'</span>').join(''):
            '<span>А'+fmt+' · '+esc(t.job)+'</span>')+(data.armed?'<strong class="good">Контроль включён</strong>':'');
        const view=tab===2?monitor():tab===3?tePage():tab===4?labelHistory()+history(l,a):tab===5?admin(l):
            a?oldJob(a):l.review?wrap('Нужна сверка истории',note('Проверьте номера после восстановления базы. Проверка самого TE200 доступна отдельно.')+row(btn('go5','К базе'),btn('go3','TE200'))):trialPage(l,a,p());
        page.innerHTML='<div class="wf-tabs wf-auto">'+bar+'</div><div class="wf-strip wf-auto-strip">'+strip+
            '</div><div class="wf-content">'+view+'</div><div class="wf-result" aria-live="polite"></div><dialog></dialog>';
        el('.wf-content').scrollTop=top;
        for(const canvas of page.querySelectorAll('canvas[data-pic]'))loadPreview(canvas);
        notify(data.message||'Рабочие номера не расходуются.',!data.ok);
    }
    // Keep image URLs and interactive image targets out of the kiosk DOM.
    function preview(kind,title){
        return `<div class="wf-preview" draggable="false"><canvas data-pic="${kind}" role="img" aria-label="${esc(title)}" draggable="false"></canvas></div>`;
    }
    for(const type of ['contextmenu','dragstart','selectstart']){
        page.addEventListener(type,e=>{
            if(e.target.closest?.('.wf-preview'))e.preventDefault();
        });
    }
    async function loadPreview(canvas){
        let bitmap;
        try {
            const r=await fetch('/api/cdek/'+canvas.dataset.pic,{headers:{'X-SCADA-Token':token},cache:'no-store'});
            if(!r.ok)throw Error();
            const file=await r.blob();
            if(!canvas.isConnected)return;
            bitmap=await createImageBitmap(file);
            if(!canvas.isConnected)return;
            canvas.width=bitmap.width;
            canvas.height=bitmap.height;
            canvas.getContext('2d').drawImage(bitmap,0,0);
        }catch{
            if(canvas.isConnected){
                const panel=canvas.parentElement;
                panel.className='wf-placeholder';
                panel.textContent='Изображение недоступно';
            }
        }finally{bitmap?.close();}
    }
    function notify(s,error){
        const label=el('.wf-result');if(!label)return;label.textContent=s;label.classList.toggle('warn',!!error);
    }
    async function refresh(){
        if(!active||fetching||sending)return;
        fetching=true;
        try{
            const r=await api('/api/cdek');
            if(!active||sending||r.rev<rev)return;
            if(!r.data||r.busy){wait=!!r.busy;notify(pendingText||'Выполняется операция…');return;}
            if(!active)return;
            const key=[r.rev,r.data.armed,r.data.te?.seen,r.data.te?.cuts,r.data.te?.history?.[0]?.state,r.data.message,isEngineer(),r.data.video?.allocationPrinted,r.data.video?.fault].join('|');
            if(dialog?.open)return;
            if(data?.test?.id&&!r.data.test?.id)tab=6;
            if(!data&&r.data.armed)tab=2;
            role=isEngineer();data=r.data;rev=r.rev;pendingText='';observe();
            if(wait||renderKey!==key){renderKey=key;wait=false;draw();}
        }catch(e){notify('Не удалось получить состояние. Проверьте соединение со SCADA.',true);renderKey='';}
        finally{fetching=false;}
    }
    async function watch(){
        if(active||fetching||sending||(!data?.armed&&!wait))return;
        try{
            const r=await api('/api/cdek');
            if(active||r.busy||!r.data)return;
            if(data?.armed&&!r.data.armed)toast(r.data.message||'Проверьте TE200.',r.data.ok?'success':'danger');
            data=r.data;wait=false;observe();
        }catch{}
    }
    async function send(action,fields={}){
        if(sending||(wait&&action!=='pause'))return;
        pendingText=action==='testupload'?'Загружаем и сверяем файл на Videojet. Не запускайте КП4.':
            action==='testverify'?'Сверяем файл на Videojet без повторной загрузки. Не запускайте КП4.':
            action==='testrecover'?'Сверяем активное задание без повторной активации. Не запускайте КП4.':
            action==='testselect'?'Дождитесь подтверждения Videojet. Не запускайте КП4.':'';
        if(action==='teprint')pendingText='Передаём образец в очередь TE200. Дождитесь ответа.';
        if(action==='teauto')pendingText='Сверяем задание AUTO и 0/10. Не запускайте КП4.';
        sending=true;notify(pendingText||'Выполняется операция…');
        try{await api('/api/cdek',{action,rev,format:fmt,id:j()?.id||0,...fields});wait=true;}
        catch(e){notify(e.message,true);}
        finally{sending=false;setTimeout(refresh,100);}
    }
    const records=[];
    let sampleKey='';
    function observe(){
        const z=te(),v=data.video;
        if(!data.test.id||(!v&&!z.trial))return;
        const key=[data.test.id,v?.selectedAt,v?.total,v?.batch,v?.fault,z.cuts,z.seen,data.message].join('|');
        if(key===sampleKey)return;
        sampleKey=key;
        const s=ctx.readState?.(),ads={};
        for(const k of ['total','current','groups','batch']){
            const field=s?.fields?.[k];
            if(field?.quality&&field.ageMs<=1500)ads[k]=field.value;
        }
        records.push({time:Date.now(),testId:data.test.id,ads,epoch:s?.epoch,armed:data.armed,
            printed:z.seen,cutDelta:z.cuts,video:v||null,message:data.message});
        if(records.length>100)records.shift();
    }
    async function report(){
        if(!role||!data.syncLog)return;
        const t=data.test;
        try{
            const r=await api('/api/cdek/sync-log',{schemaVersion:1,kind:'cdek-sync',mode:'AUTO',format:fmt,
                exportedAt:new Date().toISOString(),trial:t,te:te(),observations:records.filter(x=>x.testId===t.id),
                video:data.video,armed:data.armed});
            if(active)notify('Отчёт сохранён · '+r.path);
        }catch(e){if(active)notify(e.message,true);}
    }
    page.addEventListener('change',e=>{
        if(e.target.name==='format'&&!data.test.id){
            fmt=+val('format');testView='';draw();
        }
        if(e.target.name==='printer'){queue=e.target.value;draw();}
    });
    page.addEventListener('input',e=>{
        if(e.target.name==='lag')lags[fmt]=e.target.value;
        if(e.target.name==='testip'){
            testIp=val('testip');testView='';el('.wf-readback')?.remove();
        }
    });
    page.addEventListener('click',e=>{
        const k=e.target.closest('button')?.dataset.wf;
        if(!k||['cancel','confirm'].includes(k)||!data?.ledger||sending||(wait&&k!=='pause'))return;
        const l=data.ledger,a=j(),f=fmt,t=data.test;
        const ask=(title,text,action,args={})=>confirmAction(title,text,()=>send(action,args));
        if(/^go[23456]$/.test(k)){
            tab=+k.slice(2);draw();el('.wf-content').scrollTop=0;return;
        }
        if(k==='report')return report();
        if(k==='pause')return send('pause');
        if(data.armed)return;
        if(k==='queues')return send('queues');
        if(['teview','tepreview','techeck','teprint','teauto'].includes(k)){
            if(!isEngineer())return;
            const lag=String(lags[fmt]??p().lag);
            if(!/^\d{1,2}$/.test(lag)||+lag>20)return notify('Укажите поправку от 0 до 20 на вкладке TE200.',true);
            const fields={testId:t.id,printer:validQueue()?queue:'',lag:+lag};
            if(k==='teview'||k==='tepreview')return send('tepreview',{...fields,autoView:+(k==='teview')});
            if(!validQueue())return notify('Выберите очередь TE200.',true);
            if(k==='techeck')return send(k,fields);
            if(k==='teprint')return confirmAction('Напечатать один образец?',queue+' · А'+f+' · 75 × 120 мм. Тестовые номера. Команд Videojet и КП4 не будет.',
                ()=>send(k,{...fields,confirmed:1}),'Этикетка будет использована только для проверки.','Напечатать');
            const desc=queue+' · А'+f+' · '+trialCode(f,trialFirst)+' – '+trialCode(f,trialFirst+9)+'. После двух подтверждений 10/10 выйдет одна тестовая этикетка. E1005 может остановить КП4.';
            return confirmAction('Включить автопечать AUTO?',desc,()=>send(k,{...fields,confirmed:1,verified:1}),
                'КП4 стоит. На Videojet AUTO, 0/10, префикс [T. Пробную этикетку проверил.','Включить');
        }
        if(k.startsWith('test')){
            const t=data.test,ip=t.id?t.ip:val('testip'),args={testId:t.id,ip,confirmed:1};
            const who=`КП4 · А${f} · ${ip} · ${t.job}`;
            if(!ip)return notify('Укажите IP Videojet.',true);
            testView=ip;
            if(k==='teststatus'||k==='testpreview')return send(k,args);
            if(k==='testverify'&&t.id&&t.state==='upload_unknown'&&t.first===trialFirst)
                return confirmAction('Сверить файл на Videojet?',who+'. КП4 должна стоять. SCADA только прочитает файл. Повторной загрузки и активации не будет.',()=>send(k,args),'','Сверить файл');
            if(k==='testrecover'&&t.id&&t.state==='unknown'&&!t.selectedAt&&t.first===trialFirst)
                return confirmAction('Сверить активное задание?',who+'. SCADA только прочитает данные. Повторной активации не будет.',
                    ()=>send(k,{...args,verified:1}),`КП4 стоит. На Videojet выбран AUTO, 0 / 10, код ${trialCode(f,t.first)}. Очередь пуста. С момента активации не было подачи, смены задания или перезагрузки принтера.`,'Сверить активное');
            if(k==='testupload')return confirmAction('Загрузить тестовый шаблон?',who+'. Остановите машину. Одноимённый неактивный шаблон на принтере будет заменён.',()=>send(k,args),'','Загрузить');
            if(k==='testselect'&&t.first===trialFirst)return confirmAction('Активировать тестовый тираж?',who+`. От ${trialCode(f,t.first)} до ${trialCode(f,t.first+9)}. До подачи сверьте [T, первый номер и лимит 10. На КП4 ошибка лимита может остановить линию через реле.`,()=>send(k,{...args,verified:1}),'КП4 остановлена. На панели виден образец AUTO без ошибки. Очередь пуста. Образцы пойдут отдельно.','Активировать');
            if(k==='testfinish'){
                const sent=['selected','unknown'].includes(t.state);
                return confirmAction('Закрыть запись испытания?',who+'. Закрытие записи не останавливает КП4 и не снимает задание на принтере.',
                    ()=>send(k,{...args,verified:+sent}),sent?'КП4 остановлена, тестовое задание снято, очередь Videojet пуста.':'','Закрыть запись');
            }
            return;
        }
        if(k==='close'&&a)return ask('Закрыть прежнее задание №'+a.id+'?',range(a.first,a.last)+'. Весь диапазон остаётся занятым. Закрывайте только после окончания этого тиража.',k);
        if(k==='import')return ask('Перенести историю?', 'Подтвердите, что выдача на ноутбуке прекращена и взята последняя копия.',k);
        if(k==='review'||k==='setup')return ask('Подтвердить следующие номера?', 'Сверьте все пять форматов. Снижение номеров заблокировано. Открытые задания из копии закроются.',k,Object.fromEntries(fmts.map(([x])=>['a'+x,val('a'+x)])));
        if(/^(op|hide)\d+$/.test(k)){
            const id=+k.replace(/\D/g,''),op=l.operators.find(x=>x.id===id);
            return send('operator',{id,name:val('op'+id),active:+(k.startsWith('hide')?!op.active:(op?.active??true))});
        }
        if(['find','reset','next','prev'].includes(k))return send('find',{search:k==='reset'?'':val('search'),offset:k==='next'?data.offset+30:k==='prev'?Math.max(0,data.offset-30):0});
        send(k);
    });
    page.addEventListener('keydown',e=>{if(e.key==='Enter'&&e.target.name==='search')el('[data-wf=find]')?.click();});
    return {show(next){active=next==='cdek';clearInterval(interval);dialog?.close();if(active){tab=data?.armed?2:6;renderKey='';refresh();interval=setInterval(refresh,750);}else if(data?.armed||wait||sending){interval=setInterval(watch,3000);}}};
}};
