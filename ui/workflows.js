window.SCADA_WORKFLOWS={create:function create(root,ctx) {
    'use strict';
    const {api,token,isEngineer,I18n,toast}=ctx,page=root.querySelector('.wf-cdek');
    if(!page)return;
    const el=s=>page.querySelector(s),esc=s=>String(s??'').replace(/[<>"'&]/g,k=>`&#${k.charCodeAt(0)};`);
    const pad=n=>String(n).padStart(9,'0'),range=(a,b)=>`${pad(a)}–${pad(b)}`,pre=f=>`[P1${f}]16`;
    const when=x=>x?new Date(x).toLocaleString(I18n.locale):'—';
    const date=()=>new Date().toLocaleDateString('ru-RU',{year:'numeric',month:'2-digit',day:'2-digit'});
    const btn=(id,label,style='',off=false)=>`<button type="button" class="${style}" data-wf="${id}" ${off?'disabled':''}>${esc(label)}</button>`;
    const inp=(id,title,value='',extra='')=>`<label>${esc(title)}<input name="${id}" value="${esc(value)}" ${extra}></label>`;
    const pick=(id,title,list,selected)=>`<label>${esc(title)}<select name="${id}">${list.map(([k,v])=>`<option value="${esc(k)}" ${String(k)===String(selected)?'selected':''}>${esc(v)}</option>`).join('')}</select></label>`;
    const trialFirst=12345,trialCode=(f,n)=>`[T1${f}]16${pad(n)}`;
    const fmts=[1,2,3,4,5].map(x=>[x,`А${x}  ·  [P1${x}]`]),tabs=['1. Задание и USB','2. Videojet','4. Упаковка','3. Этикетка','Журнал','База'];
    let testIp='',testView='',active=false,tab=7,fmt=2,data,rev=-1,fetching=false,sending=false,role,wait=false,interval,selectedOp,renderKey='',dialog,pendingText='';
    const name=k=>el(`[name="${k}"]`), val=k=>name(k)?.value.trim()??'';
    const p=()=>data.profiles[fmt-1], j=()=>data.ledger.active;
    const stateName=x=>({ok:'TXT проверен',pending:'Ожидает записи',writing:'Запись на USB',failed:'Ошибка записи'})[x]||'—';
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
    function jobPage(l,a,q){
        if(!l.initialized||l.review)return setup();
        const first=l.next[fmt-1], ops=l.operators.filter(x=>x.active).map(x=>[x.id,x.name]);
        const start=!a?wrap('Новое задание',
            row(pick('format','Формат',fmts,fmt),pick('operatorId','Оператор',[['','Выберите оператора'],...ops],selectedOp))+
            `<div class="wf-serial">${first<=999900000?range(first,first+99999):'Номера исчерпаны'}</div>`+
            note(`100 000 номеров  ·  Код продукта ${10+fmt}  ·  Поставщик 16`)+
            btn('open','Открыть задание','wf-primary',!ops.length||first>999900000)):
            wrap(`Задание №${a.id} · А${a.format}`,`<div class="wf-serial">${range(a.first,a.last)}</div>`+
            note(a.operator+' · '+when(a.opened))+
            note(stateName(a.status)+(a.error?' · '+a.error:''),a.status==='ok'?'good':'warn')+
            row(a.status==='ok'?btn('go1','Далее → Videojet','wf-primary'):'',btn('close','Закрыть задание','wf-danger',data.armed)));
        const usb=wrap('Запись на флешку',
            note(`КП4  ·  А${fmt}  ·  На принтере ввести ${10+fmt} и 16`)+
            (!a?note('Выберите оператора и откройте задание. Затем вставьте флешку для записи CLARiTY Data File.txt.'):
            a.status==='ok'?note('Файл проверен. Загрузите его на панели Videojet перед выбором задания. Повторная выдача файла заблокирована.','good'):
            row(btn('drives','Обновить USB'),pick('drive','Флешка',[['','Выбрать диск'],...data.drives.map((d,i)=>[i,`${d.letter}:  ·  ${d.prior==='empty'?'нет файла':'файл существует'}`])],''))+
            btn('export',a.status==='failed'?'Повторить выгрузку':'Записать на USB','wf-primary')));
        return section(start,usb,wrap('Параметры упаковки',
            row(`<strong>${q.qty} шт. в коробе</strong>`,`<strong>Поправка ${q.lag} шт.</strong>`,btn('go3','Настроить этикетку')),'wf-wide'));
    }
    function videoPage(l,a,q){
        const v=data.format===fmt&&data.videoIp===q.ip?data.video:null;
        const matched=a&&a.status==='ok'&&v?.ready&&v.job===q.job&&v.product===fmt+10&&v.supplier===16;
        const cut=matched?a.first+v.dataCount-2-q.lag:-1;
        const estimate=matched&&cut>=a.first&&cut<=a.last?note('Расчёт на выходе '+pre(fmt)+pad(cut)+' · Поправка '+q.lag+' шт.','good'):'';

        const readOnly=role?'':'readonly';
        return section(
            wrap('Videojet DataFlex 6330',
                row(inp('ip','IPv4 · ZBC2',q.ip,readOnly),inp('job','Задание · CIFF',q.job,readOnly+' list="wfJobs"')+`<datalist id="wfJobs">${(data.jobs||[]).map(x=>`<option value="${esc(x)}"></option>`).join('')}</datalist>`)+
                (role?row(btn('save','Сохранить'),btn('upload','Загрузить CIFF','',a?.status!=='ok'||data.armed),btn('select','Активировать','wf-primary',a?.status!=='ok'||data.armed)):'')+
                note(`Продукт ${10+fmt}  ·  Поставщик 16. Загрузка берёт файл из local/cdek/jobs. Активация выбирает задание в памяти принтера.`)+
                row(btn('status','Проверить связь'),btn('preview','Получить отпечаток'))),
            wrap('Фактическое задание',
                `<div class="wf-serial">${esc(v?.job||'Нет данных')}</div>`+
                (v?note(`Продукт ${v.product??'—'}  ·  Поставщик ${v.supplier??'—'}  ·  DataFile ${v.dataCount??'—'}`,v.ready?'good':'warn')+
                note(v.fault||`Счётчик партии ${v.batch??'—'} · Снимок при последнем чтении`)+estimate:note('Для работающего задания достаточно чтения.'))+
                (v&&data.bmp?preview('image','Предпросмотр Videojet'):'<div class="wf-placeholder">Отпечаток Videojet</div>')+(a&&a.status==='ok'?btn('go3','Далее → Этикетка','wf-primary'):'')));
    }
    function boxPage(l,a,q){
        const b=data.boxes.find(x=>x.job===a?.id);
        const first=data.armed?data.first:Math.max(a?.first||0,data.first,b?b.last+1:0);
        const current=data.armed?data.current:null,end=first+q.qty-1;
        const percent=100*Math.min(1,Math.max(0,((current??(first-1))-first+1)/q.qty));
        if(!a)return wrap('Нет открытого задания',btn('go0','К заданию'));
        return section(wrap(data.armed?'Автопечать включена':'Сверка первого пакета',
            `<div class="wf-serial">${pre(fmt)}</div>`+
            (data.armed?`<div class="wf-serial">${range(first,end)}</div><progress value="${percent}" max="100"></progress>`+
            note(`Расчётный номер на выходе ${pad(current)} · ${Math.max(0,current-first+1)} из ${q.qty}`)+btn('pause','Приостановить','wf-danger'):
            inp('serial','Первый номер с пакета или полный код','','maxlength="16"')+
            note(`Ожидается ${pad(first)} · Введите номер по фактическому пакету. Поправка ${q.lag} шт.`)+
            btn('arm','Включить автопечать','wf-primary',a.status!=='ok'))),
            wrap('Текущий короб',note(`${q.qty} пакетов  ·  ${q.printer||'Не выбран TE200'}`)+
            (data.armed?note('Уход со страницы не прерывает автопечать. Перед ручной коррекцией поставьте её на паузу.'):
            row(inp('end','Последний номер','','maxlength="16"'),inp('actual','В коробе, шт.',q.qty,'inputmode="numeric"'))+btn('manual','Напечатать вручную','',a.status!=='ok')+note('Для неполного короба укажите оба номера и количество.'))),
            wrap('Последняя этикетка',b?row(`<strong>№${b.id} · ${range(b.first,b.last)}</strong>`,note(b.state==='queued'?'Передано в очередь':'Результат неизвестен',b.state==='queued'?'good':'warn'),btn('repeat'+b.id,'Повторить','',data.armed)):note('Нет этикеток по этому заданию.'),'wf-wide'));
    }
    function labelPage(l,a,q){
        const choices=Array.from(new Set(['',q.printer,...data.queues])).map(k=>[k,k||'Выберите очередь']);
        return section(wrap('Короб и принтер',
            row(inp('qty','Пакетов в коробе',q.qty,'type="number" min="1" max="100000"'),inp('lag','Поправка, шт. (0–20)',q.lag,'type="number" min="0" max="20"'))+
            row(pick('printer','Очередь TE200',choices,q.printer),btn('queues','Найти принтер'))+
            row(btn('save','Сохранить для А'+fmt,'wf-primary',data.armed),a?btn('go2','Далее → Упаковка'):'')+
            '<details><summary>Реквизиты, дата и смена</summary>'+
            row(inp('sku','Артикул',q.sku),inp('lot','Партия на ярлыке',q.lot))+
            inp('title','Наименование',q.title)+inp('maker','Производитель и адрес',q.maker)+
            row(inp('packer','Упаковщик',q.packer),inp('inspector','Контролёр',q.inspector))+
            row(inp('date','Дата',q.date||date()),inp('shift','Смена',q.shift))+
            '</details>'),
            wrap('Этикетка 75 × 120 мм',
            (a?row(inp('serial','Первый номер',pad(a.first),'maxlength="16"'),btn('label','Просмотр без печати','',data.armed)):btn('sample','Образец без выдачи номеров'))+
            (data.labelbmp?preview('label','Макет этикетки'):'<div class="wf-placeholder">TSC TE200</div>')+
            note('75 мм поперёк рулона. Поправка вычитается из позиции принтера. Партия относится только к этикетке.')));
    }
    function history(l,a){
        return wrap('Найти линию по коду пакета',
            row(inp('search','Код целиком или 9 цифр',data.search,'maxlength="16"'),btn('find','Найти','wf-primary'),btn('reset','Все записи'))+
            note('Девять цифр могут встречаться у нескольких форматов. Результат показывает выдачу диапазона.')+
            `<table><thead><tr><th>№ · Линия</th><th>Оператор</th><th>Диапазон</th><th>Открыто</th><th>Закрыто</th></tr></thead><tbody>${l.history.map(x=>`<tr><td>${x.id} · КП${x.line}</td><td>${esc(x.operator)}</td><td>А${x.format} · ${range(x.first,x.last)}</td><td>${esc(when(x.opened))}</td><td>${esc(when(x.closed))}</td></tr>`).join('')}</tbody></table>`+
            row(btn('prev','← Назад','',!data.offset),btn('next','Далее →','',!l.more)))+
            wrap('Последние 50 этикеток',data.boxes.map(b=>row(`<strong>№${b.id} · А${b.format} · ${range(b.first,b.last)}</strong>`,note(when(b.created)+' · '+(b.state==='queued'?`Очередь №${b.spool}`:'Нужно проверить')+` · Попыток ${b.attempts}`),a?.id===b.job?btn('repeat'+b.id,'Повторить','',data.armed):'')).join('')||note('Журнал пуст.'));
    }
    function admin(l){
        if(!l.initialized||l.review)return setup();
        return section(wrap('Следующие свободные номера',l.next.map((v,i)=>row(`<b>А${i+1}</b>`,`<strong>${pad(v)}</strong>`)).join('')+
            (role?btn('backup','Создать резервную копию','',data.armed)+note(l.lastBackup||'local/cdek/'):'')+note('Выдавайте номера с одного компьютера. Закройте старую программу.')),
            wrap('Операторы',role?l.operators.map(x=>row(inp('op'+x.id,x.active?'':'Скрыт',x.name),btn('op'+x.id,'Сохранить'),btn('hide'+x.id,x.active?'Скрыть':'Вернуть'))).join('')+
            row(inp('op0','Новый оператор'),btn('op0','Добавить')):note('Для изменений войдите как инженер.')));
    }


    const syncLink=()=>btn('go8','Синхронизация печати и резки','wf-sync-link',!role||data.armed);
    const sync=createCutView({page,api,isEngineer,readState:ctx.readState,esc,pad,notify,
        leave:()=>{tab=data?.test?.id?6:7;renderKey='';wait=false;page.innerHTML=note('Чтение сценария…');refresh();}});
    function modes(l,a){
        function card(k,tone,icon,tag,title,body,link,disabled){
            return `<button type="button" class="wf-mode ${tone}" data-wf="go${k}" ${disabled?'disabled':''}>
              <span class="wf-type"><svg width="26" height="26" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="${icon}"/></svg>${tag}</span>
              <strong>${title}</strong><span class="wf-hint">${esc(body)}</span>
              <span class="wf-link">${link}<b>→</b></span></button>`;
        }
        const detail=a?`А${a.format} · ${range(a.first,a.last)} · ${stateName(a.status)}`:
            (l.initialized&&!l.review?'Выдача номеров, запись файла на флешку и этикетки коробов.':'Сначала перенесите базу или задайте начальные номера.');
        return section(
            card(0,'','M8 8V2h8v6M6 8h12v10l-3 4H9l-3-4zM10 5v1m4-1v1m-4 9h4','USB · 100 000 номеров',
                a?'Задание №'+a.id:'Рабочий тираж',detail,a?'Продолжить':l.initialized&&!l.review?'Открыть форму':'Настроить базу',false),
            card(6,'wf-demo','M9 3h6M10 3v6L4 19q-1 2 2 2h12q3 0 2-2L14 9V3M8 14h8','ZBC2 · Без флешки',
                'Тест 10 пакетов',a?'Доступен после закрытия рабочего задания.':!role?'Для проверки счётчика войдите как инженер.':'Отдельный код с буквой T. Рабочие номера не расходуются.',
                'Проверить счётчик',!!a||!role||data.armed)+syncLink());
    }
    function trialPage(l,a,q){
        const t=data.test,locked=!!t.id,ip=locked?t.ip:testIp||q.ip;
        const idle=t.state==='idle',loaded=t.state==='uploaded',selected=t.state==='selected';
        const pendingFile=t.state==='upload_unknown',uncertain=!idle&&!loaded&&!selected&&!pendingFile;
        const recoverable=locked&&t.state==='unknown'&&!t.selectedAt&&t.first===trialFirst;
        const v=(locked||testView===ip)&&data.videoIp===ip?data.video:null;
        const legacy=t.first!==trialFirst;
        const valid=selected&&!legacy&&v?.testVerified&&v.testPrefix===true&&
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
        const tools=row(btn('teststatus',selected?'Считать остаток':'Проверить связь',selected?'wf-primary':'',!role),
            btn('testpreview','Активный оттиск','',!role));
        const op=legacy?'':idle?btn('testupload','Загрузить тестовый шаблон','wf-primary',!role):
            pendingFile&&locked?btn('testverify','Сверить файл','wf-primary',!role):
            recoverable?btn('testrecover','Сверить активное','wf-primary',!role):
            loaded?btn('testselect','Активировать 10 отпечатков','wf-primary',!role):'';
        const done=locked?btn('testfinish',loaded||pendingFile?'Закрыть проверку':'Завершить тест','',!role):'';
        const hint=!role?'Войдите как инженер.':legacy?'Не запускайте КП4. Сверьте задание и очередь на панели. Закройте прошлую пробу.':idle?'Остановите КП4. Загрузка сохранит шаблон без запуска печати.':
            pendingFile?'Команда активации не отправлена. Остановите КП4 и нажмите «Сверить файл». SCADA прочитает AUTO без повторной загрузки.':
            loaded?'На Videojet выделите AUTO без «ОК». Проверьте образец и нажмите «Отмена». При несовместимости закройте проверку.':
            recoverable?'Не запускайте КП4. Если на панели AUTO и 0 / 10, сверьте активное задание без повторной активации.':
            uncertain?'Не отправляйте команду повторно. Проверьте задание и очередь на панели.':
            !valid?'Не запускайте КП4. Сверьте задание, префикс [T, номер и лимит на панели. Считайте остаток.':
            v.remaining===0?'Лимит исчерпан. Остановите КП4 и проверьте десятый пакет.':
            'Сверьте [T и номер на панели. Подачу запускают на станке. Контролируйте остановку КП4 на границе лимита.';
        return section(wrap(title,details+
            (selected&&valid?`<div class="wf-meter"><strong>Осталось ${v.remaining} из 10</strong> по последнему чтению</div><progress max="10" value="${10-v.remaining}"></progress>`:'')+
            note(hint,legacy||pendingFile||uncertain||selected&&!valid?'warn':'')+(selected?tools+row(done):row(op,done)+tools)+(locked&&role?syncLink():'')),
            wrap(esc(t.job),codes+note(!legacy&&!selected&&!uncertain?'В шаблоне стоит [P. При активации SCADA подставит [T. Вручную AUTO не запускайте.':'Образцы с буквой T отложите отдельно. Этикетки коробов отключены.')+
              (selected||uncertain?note('После перезагрузки Videojet не продолжайте тест. Лимит может сброситься.','warn'):'')+
              (v&&data.format===fmt?'<div class="wf-readback">'+note('На принтере · '+(v.job||'задание не выбрано')+(v.fault?' · '+v.fault:''),v.fault?'warn':'')+
              (!selected&&v.queueEmpty!=null&&v.queueFull!=null?
                (v.queueEmpty===1&&v.queueFull===0?note('Очередь пуста','good'):note('Проверьте очередь заданий Videojet','warn')):'')+
              (data.bmp?preview('image','Отпечаток Videojet'):'')+'</div>':''))
        );
    }
    function draw(){
        if(!data?.ledger){page.innerHTML=note(data?.message||'Открытие базы…','warn');return;}
        const l=data.ledger,a=j(),t=data.test;
        if(t?.id){tab=6;fmt=t.format;}
        if(a){fmt=a.format;if(tab===6)tab=0;}
        const home=tab===7,trial=tab===6;
        const q=p(),top=el('.wf-content')?.scrollTop||0;
        const back='<button type="button" data-page="workflows" title="К сценариям">‹ Сценарии</button>';
        const nav=i=>btn('go'+i,tabs[i],tab===i?'wf-active':'');
        let bar,strip;
        if(home){
            bar=back+'<strong>СДЭК · Code 128</strong>'+nav(4)+nav(5);
            strip='<b>КП4</b> <strong>Выберите режим</strong><span class="muted">Videojet DataFlex 6330</span>';
        }else if(trial){
            const step=t.state==='idle'||t.state==='upload_unknown'?0:t.state==='uploaded'?1:2;
            bar=(t.id?back:btn('go7','‹ Режимы'))+['1. Загрузка','2. Активация','3. Сверка'].map((x,i)=>`<span class="wf-stage ${step===i?'wf-current':''}">${x}</span>`).join('');
            strip='<b>КП4</b> <strong class="warn">Тест · 10 пакетов</strong><span>Счётчик Videojet · Без USB</span>';
        }else{
            bar=btn('go7','‹ Режимы')+[0,1,3,2,4,5].map(nav).join('');
            strip=`<b>КП4 · USB</b>${a?`<strong>А${fmt} · №${a.id}</strong> <span>${range(a.first,a.last)}</span>`:(tab===1||tab===3?pick('format','',fmts,fmt):'<span>Нет открытого задания</span>')}`;
        }
        if(!trial&&(!home||data.armed))strip+=`<span class="${data.armed?'good':'muted'}">${data.armed?'● Автопечать':'Автопечать выключена'}</span>${data.armed?btn('pause','Пауза','wf-danger'):''}`;
        page.innerHTML=`<div class="wf-tabs ${home?'wf-home':trial?'wf-trial':''}">${bar}</div>
          <div class="wf-strip">${strip}</div>
          <div class="wf-content">${[jobPage,videoPage,boxPage,labelPage,history,admin,trialPage,modes][tab](l,a,q)}</div>
          <div class="wf-result" aria-live="polite"></div><dialog></dialog>`;
        el('.wf-content').scrollTop=top;
        for(const canvas of page.querySelectorAll('canvas[data-pic]'))loadPreview(canvas);
        notify(data.message||(trial?'Тестовый режим. SCADA не запускает движение станка.':'КП4 · СДЭК'),!data.ok);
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
        if(!active||tab===8||fetching||sending)return;
        fetching=true;
        try{
            const r=await api('/api/cdek');
            if(!active||tab===8||sending||r.rev<rev)return;
            if(!r.data||r.busy){wait=!!r.busy;notify(tab===6?pendingText||'Дождитесь ответа Videojet. Не запускайте КП4.':'Выполняется операция…');return;}
            if(!active)return;
            const key=[r.rev,r.data.armed,tab===2?r.data.current:'',r.data.message,isEngineer(),tab===1?r.data.video?.dataCount:''].join('|');
            if(dialog?.open)return;
            if(data?.test?.id&&!r.data.test?.id)tab=7;
            role=isEngineer();data=r.data;rev=r.rev;pendingText='';
            if(wait||renderKey!==key){renderKey=key;wait=false;draw();}
        }catch(e){notify('Не удалось получить состояние. Проверьте соединение со SCADA.',true);renderKey='';}
        finally{fetching=false;}
    }
    async function watch(){
        if(active||fetching||sending||(!data?.armed&&!wait))return;
        try{
            const r=await api('/api/cdek');
            if(active||r.busy||!r.data)return;
            if(data?.armed&&!r.data.armed)toast('СДЭК. Автопечать остановлена. Проверьте текущий короб.','danger');
            data=r.data;wait=false;
        }catch{}
    }
    async function send(action,fields={}){
        if(sending||(wait&&action!=='pause'))return;
        pendingText=action==='testupload'?'Загружаем и сверяем файл на Videojet. Не запускайте КП4.':
            action==='testverify'?'Сверяем файл на Videojet без повторной загрузки. Не запускайте КП4.':
            action==='testrecover'?'Сверяем активное задание без повторной активации. Не запускайте КП4.':
            action==='testselect'?'Дождитесь подтверждения Videojet. Не запускайте КП4.':'';
        sending=true;notify(pendingText||'Выполняется операция…');
        try{await api('/api/cdek',{action,rev,format:fmt,id:j()?.id||0,...fields});wait=true;}
        catch(e){notify(e.message,true);}
        finally{sending=false;setTimeout(refresh,100);}
    }
    page.addEventListener('change',e=>{
        if(e.target.name==='format'){
            if((tab===1||tab===3)&&dirtyProfile()){
                e.target.value=fmt;
                return notify('Сохраните параметры перед сменой формата.',true);
            }
            fmt=+val('format');testView='';draw();
        }
        if(e.target.name==='operatorId')selectedOp=val('operatorId');
    });
    page.addEventListener('input',e=>{
        if(e.target.name==='testip'){
            testIp=val('testip');testView='';
            el('.wf-readback')?.remove();
        }
    });
    function dirtyProfile(){
        return [...page.querySelectorAll('input,select')].some(x=>Object.hasOwn(p(),x.name)&&x.name!=='format'&&String(p()[x.name]||(x.name==='date'?date():p()[x.name]))!==val(x.name));
    }
    page.addEventListener('click',e=>{
        const k=e.target.closest('button')?.dataset.wf;
        if(tab===8||!k||['cancel','confirm'].includes(k)||!data?.ledger)return;
        if(sending||wait&&k!=='pause')return;
        const l=data.ledger,a=j(),q=p(),f=fmt;
        const ask=(title,text,action,args={})=>confirmAction(title,text,()=>send(action,args));
        if(k==='go8'&&isEngineer()&&!data.armed){
            tab=8;sync.open(data,rev,fmt);return;
        }
        if(k==='go8')return;
        if(k.startsWith('go')){
            const navigate=()=>{tab=+k.slice(2);testView='';draw();el('.wf-content').scrollTop=0;};
            if((tab===1||tab===3)&&dirtyProfile())
                return confirmAction('Покинуть страницу?','Введённые параметры ещё не сохранены.',navigate,'','Выйти без сохранения');
            navigate();return;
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
        if(k==='open'){
            if(!val('operatorId'))return notify('Выберите оператора.',true);
            const first=l.next[f-1];
            return ask('Открыть задание?',`КП4 · А${f} · На принтере ввести ${10+f} и 16 · ${range(first,first+99999)}. Все 100 000 номеров останутся занятыми.`,k,{first,operatorId:val('operatorId')});
        }
        if(k==='close')return ask('Закрыть задание №'+a.id+'?',`${range(a.first,a.last)}. Остатки не возвращаются. Больше не используйте файл для печати.`,k);
        if(k==='export'){
            const d=val('drive')===''?null:data.drives[+val('drive')];
            if(!d)return notify('Выберите USB.',true);
            return ask(`Запись на ${d.letter}:`,`${d.prior==='empty'?'Создать':'ЗАМЕНИТЬ существующий'} CLARiTY Data File.txt. КП4 · А${f} · ${range(a.first,a.last)} · Введите ${10+f} и 16.`,k,{attempt:a.attempt,letter:d.letter,volume:d.id,prior:d.prior,overwrite:+(d.prior!=='empty')});
        }
        if(k==='queues'&&dirtyProfile())return notify('Сначала сохраните введённые данные.',true);
        if(k==='save'){
            const fields={...q};for(const x of page.querySelectorAll('input,select'))if(Object.hasOwn(q,x.name))fields[x.name]=val(x.name);
            return send(k,fields);
        }
        if(['status','preview','upload','select','label','sample'].includes(k)&&dirtyProfile())return notify('Сначала сохраните параметры.',true);
        if(k==='upload'||k==='select')return ask(k==='upload'?'Загрузить CIFF на принтер?':'Активировать задание?',`КП4 должна быть остановлена. ${q.job} · ${q.ip} · А${fmt} · ${10+fmt} и 16. Проверьте установленный TXT. Не повторяйте команду при потере связи.`,k,{confirmed:1});
        if(k==='arm')return ask('Включить автопечать?',`Первый пакет ${val('serial')} · ${q.qty} шт. · Поправка ${q.lag}. Сверьте номер на пакете, файл, положение полотна и этикетку.`,k,{serial:val('serial'),confirmed:1});
        if(k==='manual')return ask('Напечатать этикетку?',`${val('serial')}–${val('end')} · ${val('actual')} шт.`,k,{serial:val('serial'),end:val('end'),actual:val('actual')});
        if(k==='label')return send(k,{serial:val('serial')});
        if(k.startsWith('repeat'))return ask('Повторить этикетку №'+k.slice(6)+'?', 'Проверьте выход принтера и очередь Windows. Повтор не сдвинет диапазон.','reprint',{box:+k.slice(6)});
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
    return {show(next){if(tab===8){sync.close();tab=7;}active=next==='cdek';clearInterval(interval);dialog?.close();if(active){tab=data?.armed?2:7;renderKey='';refresh();interval=setInterval(refresh,750);}else if(data?.armed||wait||sending){interval=setInterval(watch,3000);}}};
}};

// BEGIN CDEK SYNC VIEW
/* Compatible with the 0.1.41 host. Reuse its cached ADS fields and serialized
   'status' operation. Rendering the screen never contacts the printer. */
function createCutView({page,api,isEngineer,readState,esc,pad,notify,leave}){
    let mounted=false,run=null,model,revision,clock,flight=false,storing=false;
    const find=s=>page.querySelector(s),field=n=>find('[name="'+n+'"]');
    const button=(key,title,kind='')=>'<button type="button" class="'+kind+'" data-cut="'+key+'">'+esc(title)+'</button>';
    const n=x=>Number.isInteger(x)?String(x):'—';
    const serial=x=>Number.isInteger(x)&&x>=0&&x<=999999999?pad(x):'—';
    const stamp=t=>t?new Date(t).toLocaleTimeString('ru-RU'):'—';
    const delay=t=>new Promise(r=>setTimeout(r,t));
    const set=(k,v)=>{const a=find('[data-cut-out="'+k+'"]');if(a&&a.textContent!==String(v))a.textContent=String(v);};
    const out=(key,tag='strong')=>'<'+tag+' data-cut-out="'+key+'">—</'+tag+'>';
    const profile=f=>model.profiles[f-1];
    const message=(x,bad=false)=>{if(mounted)notify(x,bad);};
    const own=r=>mounted&&run===r&&r.running&&isEngineer()&&!document.hidden;
    function open(data,rev,fmt){
        mounted=true;model=data;revision=rev;
        const f=data.ledger.active?.format||fmt||2;
        page.innerHTML='<div class="wf-tabs cut-tabs">'+button('back','‹ СДЭК')+
            '<strong>Синхронизация печати и резки</strong><span>КП4 · USB</span></div>'+
            '<div class="wf-strip cut-strip"></div><div class="wf-content cut-body"></div>'+
            '<div class="wf-result" aria-live="polite"></div><dialog class="cut-dialog"></dialog>';
        if(run)showSession();else setup(f);
        clearInterval(clock);clock=setInterval(tick,100);
    }
    function setup(f){
        find('.cut-strip').innerHTML='<b>Только чтение</b><span>Работающий тираж · без смены задания и печати этикеток</span>';
        find('.cut-body').innerHTML=`<article class="cut-setup"><h3>Наблюдение за USB-тиражом</h3>
            <div class="cut-settings">
            <label>Формат<select name="cutFmt">${[1,2,3,4,5].map(i=>'<option value="'+i+'" '+(i===f?'selected':'')+'>А'+i+' · [P1'+i+']</option>').join('')}</select></label>
            <label>IP Videojet<input name="cutIp" inputmode="decimal" maxlength="15"></label>
            <label>Первая строка TXT<input name="cutFirst" placeholder="Необязательно" inputmode="numeric" maxlength="9"></label>
            <label>Поправка, шт.<input name="cutLag" placeholder="0–20" inputmode="numeric" maxlength="2"></label>
            </div>
            <p>Если известно начало файла с флешки, введите все 9 цифр. Можно начать с пустым полем и привязать нумерацию по верхнему пакету.</p>
            <div class="cut-note">После выхода пачки выберите её по номеру и времени. Считайте верхний пакет до складывания. Для расчёта поправки нужны начало TXT и минимум три разные пачки.</div>
            <div class="wf-row">${button('start','Начать наблюдение','wf-primary')}${button('cancel','Отмена')}</div></article>`;
        defaults(f);
        if(!readState)message('Обновите все три файла интерфейса и перезагрузите окно.',true);
    }
    function defaults(f){
        const q=profile(f),t=model.test,a=model.ledger.active;
        field('cutIp').value=t?.id?t.ip:q.ip||'';
        field('cutIp').readOnly=!!(t?.id||a);
        field('cutFirst').value=a?.format===f&&a.status==='ok'?serial(a.first):'';
        field('cutLag').value=q.lag>0?String(q.lag):'';
        message(t?.id?'Запись теста останется открытой. Наблюдение проверит фактическое задание на Videojet.':
            a?'Сверьте номер первой строки с фактическим TXT на принтере.':'Для наблюдения не нужно открывать задание или переносить базу.');
    }
    function start(){
        if(flight||storing||!isEngineer()||!readState||model.armed||run?.running)return;
        const format=+field('cutFmt').value,ip=field('cutIp').value.trim(),a=field('cutFirst').value.trim(),b=field('cutLag').value.trim();
        if(!/^(?:\d{1,3}\.){3}\d{1,3}$/.test(ip)||ip.split('.').some(s=>+s>255||String(+s)!==s)||[0,127].includes(+ip.split('.')[0])||+ip.split('.')[0]>=224)
            return message('Проверьте IPv4 принтера.',true);
        if(a&&(!/^\d{9}$/.test(a)||+a>999900000))return message('Начало TXT должно вместить 100 000 номеров. Введите 9 цифр или оставьте поле пустым.',true);
        if(b&&(!/^\d{1,2}$/.test(b)||+b>20))return message('Укажите поправку от 0 до 20 пакетов.',true);
        const first=a?+a:null,lag=b?+b:null;
        const cfg={format,ip,first,lag};
        run={cfg,running:true,tracker:createCutTracker(cfg),started:Date.now(),next:0,errors:0,reason:'',
            signals:[],readings:[],events:[],sampleKey:'',rowsKey:'',lastAds:0,lastVideo:0,ads:null,video:null};
        showSession();tick();
    }
    function record(r,type,text){
        r.events.push({time:Date.now(),type,text});if(r.events.length>100)r.events.shift();
    }
    function stop(why){
        if(!run?.running)return;
        run.running=false;run.ended=Date.now();run.reason=why;record(run,'end',why);
        if(mounted){find('dialog')?.close();paint();}
    }
    function close(){
        stop('Наблюдение завершено при выходе.');mounted=false;clearInterval(clock);
        find('.cut-dialog')?.close();
    }
    function gap(r,reason){
        if(r.reason!==reason){r.tracker.gap(reason);r.reason=reason;record(r,'gap',reason);}
    }
    function sample(r){
        const state=readState(),now=Date.now(),fields=state?.fields;
        const keys=['total','groups','current','batch'];
        if(!state?.connected||state.adsState!==5||!Number.isInteger(state.epoch)||
           !keys.every(k=>fields?.[k]?.quality===true&&Number.isInteger(fields[k].value)&&
              Number.isFinite(fields[k].ageMs)&&fields[k].ageMs>=0&&fields[k].ageMs<=1500&&Number.isFinite(fields[k].observedMonoMs))){
            r.ads=null;gap(r,'Нет свежих данных ADS. Сверка приостановлена.');return;
        }
        const src=keys.map(k=>fields[k]),tag=[state.epoch,...src.map(f=>f.observedMonoMs)].join('/');
        if(tag===r.sampleKey){
            if(now-r.lastAds>1500){r.ads=null;gap(r,'Счётчики КП4 не обновляются.');}
            return;
        }
        // The recipe (batch) is sampled at 500 ms, the three moving counters
        // at 100 ms. The slower setting must not timestamp the cut.
        const time=now-Math.max(...src.slice(0,3).map(f=>f.ageMs));
        if(time<=r.lastAds&&r.ads?.epoch===state.epoch)return;
        const a={time,epoch:state.epoch,...Object.fromEntries(keys.map(k=>[k,fields[k].value]))};
        r.sampleKey=tag;r.lastAds=time;
        if(!r.ads||keys.some(k=>r.ads[k]!==a[k])||r.ads.epoch!==a.epoch){
            r.signals.push(a);if(r.signals.length>900)r.signals.shift();
        }
        r.ads=a;r.tracker.ads(a);
    }
    async function readPrinter(r){
        flight=true;
        const {format,ip}=r.cfg,t=model.test,q=profile(format),current=revision;
        // A running 0.1.41 instance accepts status by profile, or by trial IP
        // when there is no SCADA production job. Both map to Videojet.exe status.
        const byIp=t?.id||q.ip!==ip;
        const request=byIp?{action:'teststatus',format:t?.id?t.format:format,testId:t?.id||0,ip,rev:current}:
            {action:'status',format,rev:current};
        const from=Date.now();
        try{
            if(!own(r))return;
            await api('/api/cdek',request);
            for(;;){
                if(!own(r))return;
                await delay(110);
                if(!own(r))return;
                const z=await api('/api/cdek');
                if(!own(r))return;
                if(Date.now()-from>14500)throw Error('Превышено время чтения Videojet.');
                if(z.busy||z.rev===current)continue;
                if(z.rev!==current+1||!z.data||z.data.armed)throw Error('Состояние СДЭК изменилось. Откройте наблюдение заново.');
                revision=z.rev;model=z.data;
                const v=model.video,to=Date.now();
                if(!model.ok||!v?.ok||v.action!=='status'||model.videoIp!==ip){
                    r.video=null;gap(r,model.message||'Нет ответа Videojet.');
                    if(++r.errors>=3)stop('Три ошибки чтения. Проверьте связь с Videojet.');
                    return;
                }
                r.lastVideo=to;r.video=v;r.errors=0;r.reason='';r.roundtrip=to-from;
                const keys=['job','selectedAt','product','supplier','dataCount','batch','total','counterText','flags','ready','fault','dataState','dataStatus','exhausted','allocationTotal','allocationPrinted','remaining','transmitMode'];
                r.readings.push({from,to,...Object.fromEntries(keys.map(k=>[k,v[k]]))});
                if(r.readings.length>240)r.readings.shift();
                if(r.ads){
                    r.tracker.video(v,from,to);
                    const check=r.tracker.snapshot();
                    if(check.blocked)stop(check.reason);
                }
                return;
            }
        }catch(e){
            if(own(r)){r.video=null;gap(r,e.message);stop('Опрос завершён. '+e.message);}
        }finally{
            flight=false;r.next=Date.now()+(r.errors?4000:1800);
        }
    }
    function tick(){
        if(!mounted)return;
        if(!isEngineer()){
            close();run=null;leave();return;
        }
        const r=run;
        if(!r?.running)return;
        if(document.hidden)return stop('Окно скрыто. Начните новое наблюдение.');
        sample(r);
        const s=r.tracker.snapshot();
        if(r.segment!==s.segment){
            r.segment=s.segment;
            record(r,'segment',s.segment+' · '+s.reason);
        }
        if(s.blocked)return stop(s.reason||'Сменился тираж или сброшен счётчик.');
        if(r.lastVideo&&Date.now()-r.lastVideo>10000){
            r.video=null;gap(r,'Истекло время актуальности Videojet.');
        }
        if(!flight&&Date.now()>=r.next&&r.ads)readPrinter(r);
        if(!r.painted||Date.now()-r.painted>=240)paint();
    }
    function showSession(){
        const r=run,{format,first,ip}=r.cfg;
        find('.cut-strip').innerHTML='<b>А'+format+' · '+esc(ip)+'</b><span>Начало TXT '+serial(first)+'</span>'+
            '<span>Поправка '+out('lag')+'</span>'+button('export',model.syncLog?'Сохранить журнал':'Копировать журнал')+
            button('stop','Завершить наблюдение')+button('new','Новое наблюдение');
        find('.cut-body').innerHTML=`<div class="cut-cards">
            <section><header><b>Videojet</b>${out('job','span')}${out('time','small')}</header>
              <div><label>DataFile.Count${out('dataCount')}</label><label>Отпечатки${out('batch')}</label><label>У головки ≈${out('head')}</label></div></section>
            <section><header><b>Резка КП4</b>${out('group','span')}${out('adsTime','small')}</header>
              <div><label>Всего${out('total')}</label><label>В пачке${out('current')}</label><label>У ножа ≈${out('cut')}</label></div></section></div>
            <div class="cut-summary"><b>Пачки</b>${out('scans','span')}${out('suggest','span')}${button('apply','Применить в расчёте','wf-primary')}</div>
            <div class="cut-packs"><table><thead><tr><th>№ · Время</th><th>Первый – верхний ≈</th><th>У головки ≈</th><th>Скан верха</th><th>Сдвиг</th><th>Сверка</th></tr></thead>
             <tbody></tbody></table></div>`;
        r.rowsKey='';r.banner='';paint();
    }
    function paint(){
        const r=run,s=r.tracker.snapshot(),a=r.ads,v=r.video;
        r.painted=Date.now();
        set('job',v?.job||'Нет данных');set('time',v?stamp(r.lastVideo):'—');
        set('dataCount',n(v?.dataCount));set('batch',n(v?.batch));set('head',serial(s.printed));
        set('group',a?'Готово пачек · '+a.groups:'Нет данных');set('adsTime',a?stamp(a.time):'—');
        set('total',n(a?.total));set('current',a?a.current+' / '+a.batch:'—');set('cut',serial(s.cut));
        set('lag',n(s.lag));set('scans','Сверено · '+s.scans);
        set('suggest',s.first===null?'Привязка по скану':s.suggested===null?'Для поправки нужны 3 согласованных скана':
            'Поправка по сканам · '+s.suggested+' шт.');
        find('[data-cut="apply"]').hidden=!r.running||s.suggested===null||s.suggested===s.lag;
        find('[data-cut="stop"]').hidden=!r.running;find('[data-cut="new"]').hidden=r.running;
        const key=JSON.stringify([s.packs,r.running,s.spread>4]);
        if(key!==r.rowsKey){
            r.rowsKey=key;
            find('tbody').innerHTML=s.packs.map(p=>{
                const valid=p.valid&&p.segment===s.segment,scan=p.scan!==null;
                const action=!valid?esc(p.reason):scan?'<b class="good">Сверено</b>':r.running&&s.spread<=4?
                    button('scan'+p.id,'Сверить','wf-primary'):'—';
                return '<tr class="'+(valid?'':'muted')+'"><td>№'+p.group+' · '+stamp(p.time)+'</td><td>'+
                    (valid?serial(p.first)+' – '+serial(p.last):'—')+'</td><td>'+serial(valid?p.head:null)+'</td><td>'+
                    serial(p.scan)+'</td><td>'+n(p.lag)+'</td><td>'+action+'</td></tr>';
            }).join('')||'<tr><td class="muted" colspan="6">Ждём выход следующей пачки. Сканируйте верхний пакет до складывания.</td></tr>';
        }
        const why=r.reason||s.reason||(s.first!==null&&s.lag===null?'Расчёт по скану. Проверьте ещё несколько пачек.':
            'Только наблюдение. Номера рассчитаны по счётчикам. Сверяйте верхний пакет.');
        if(why!==r.banner){
            r.banner=why;message(why,s.blocked||!!r.reason&&r.running||!s.video&&r.running);
        }
    }
    function scan(id){
        const p=run.tracker.snapshot().packs.find(x=>x.id===id);
        if(!p?.valid||!run.running||p.scan!==null)return;
        const d=find('dialog');
        d.innerHTML='<h3>Пачка №'+p.group+' · '+stamp(p.time)+'</h3>'+
            '<p>Считайте код верхнего пакета до складывания или введите 9 цифр номера.</p>'+
            '<label>Верхний пакет · А'+run.cfg.format+'<input autocomplete="off" name="cutCode" spellcheck="false"></label>'+
            '<p class="warn" role="alert"></p><div>'+button('dismiss','Отмена')+button('confirm','Сверить','wf-primary')+'</div>';
        const input=field('cutCode');
        function submit(){
            if(!d.open||!run?.running||!isEngineer())return;
            tick();
            if(!run.running||!d.open)return;
            const result=run.tracker.scan(id,input.value);
            if(!result.ok){d.querySelector('p.warn').textContent=result.message;input.select();return;}
            record(run,'scan',result.message);d.close();paint();message(result.message);
        }
        d.querySelector('[data-cut="confirm"]').onclick=submit;
        input.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();e.stopPropagation();submit();}};
        d.showModal();input.focus();
    }
    async function saveReport(){
        if(storing)return;
        const r=run,now=Date.now();
        const report={schemaVersion:1,kind:'cdek-sync',format:r.cfg.format,
            exportedAt:new Date(now).toISOString(),started:r.started,ended:r.ended||null,
            reason:r.reason,config:r.cfg,snapshot:r.tracker.snapshot(),events:r.events,
            readings:r.readings,signals:r.signals};
        storing=true;
        try{
            if(model.syncLog){
                const result=await api('/api/cdek/sync-log',report);
                if(run===r)message('Журнал сохранён · '+result.path);
            }else{
                const text=JSON.stringify(report);
                try{
                    await navigator.clipboard.writeText(text);
                    if(run===r)message('Журнал скопирован. Вставьте в Блокнот и сохраните как Sync.json.');
                }catch{
                    if(!mounted||r!==run||!isEngineer())return;
                    const d=find('dialog');
                    d.innerHTML='<h3>Журнал наблюдения</h3><p>Нажмите Ctrl+C и вставьте в Блокнот. Сохраните как Sync.json.</p>'+
                        '<textarea readonly rows="4" aria-label="Данные журнала"></textarea><div>'+button('dismiss','Закрыть')+'</div>';
                    const area=d.querySelector('textarea');area.value=text;d.showModal();area.focus();area.select();
                }
            }
        }catch(e){if(run===r)message('Журнал не сохранён. '+e.message,true);}
        finally{storing=false;}
    }
    page.addEventListener('change',e=>{
        if(mounted&&e.target.name==='cutFmt')defaults(+e.target.value);
    });
    page.addEventListener('click',e=>{
        const key=e.target.closest('button')?.dataset.cut;
        if(!mounted||!key||!isEngineer())return;
        if(key==='back'||key==='cancel'){close();leave();return;}
        if(key==='dismiss')return find('dialog').close();
        if(key==='start')return start();
        if(!run)return;
        if(key==='stop')return stop('Наблюдение завершено. Показаны последние данные, тираж не изменён.');
        if(key==='export')return saveReport();
        if(key==='new'&&!run.running){
            if(flight||storing)return message('Дождитесь окончания чтения или записи журнала.');
            const previous=run;
            storing=true;
            api('/api/cdek').then(z=>{
                if(!mounted||run!==previous)return;
                if(z.busy||!z.data||z.data.armed)return message('Сценарий занят. Дождитесь окончания операции.',true);
                model=z.data;revision=z.rev;run=null;setup(previous.cfg.format);
            }).catch(e=>message(e.message,true)).finally(()=>{storing=false;});
            return;
        }
        if(/^scan\d+$/.test(key))return scan(+key.slice(4));
        if(key==='apply'&&run.running){
            const x=run.tracker.snapshot().suggested;
            if(run.tracker.applyLag(x)){
                record(run,'lag',String(x));paint();message('Поправка '+x+' применяется только до конца наблюдения. Профиль не изменён.');
            }
        }
    });
    document.addEventListener('visibilitychange',()=>{
        if(mounted&&document.hidden)stop('Окно скрыто. Начните новое наблюдение.');
    });
    window.addEventListener('pagehide',close);
    return {open,close};
}
// END CDEK SYNC VIEW

// BEGIN CDEK SYNC TRACKER
// Pure, passive USB diagnostics. Neither PLC totals nor a preview prove the
// printed serial. No timer, I/O, settings mutation or label command here.
function createCutTracker({format,first=null,lag=null}) {
    const uint=(n,max=2147483647)=>Number.isInteger(n)&&n>=0&&n<=max;
    if(!uint(format,5)||!format||(first!==null&&!uint(first,999900000))||(lag!==null&&!uint(lag,20)))
        throw new RangeError('Проверьте формат, первый номер TXT и поправку.');
    const inFile=n=>uint(n,999999999)&&(first===null||(n>=first&&n<first+100000));
    const packs=[],history=[],centers=[];
    let segment=1,nextId=1,plc=null,vj=null,source=null,pending=null,at=0,anchor=null;
    let low=-Infinity,high=Infinity,q=null,spread=null,edge=null,resetAt=0;
    let reason='Ждём данные КП4 и Videojet.',blocked=false;
    const median=list=>{
        const a=[...list].sort((x,y)=>x-y),i=Math.floor(a.length/2);
        return (a[i]+a[a.length-1-i])/2;
    };
    function gap(why='Нет непрерывных данных.'){
        if(plc||vj||pending){
            for(const p of packs)if(p.segment===segment){
                p.valid=false;
                p.reason='Предыдущая серия наблюдений.';
            }
            ++segment;
        }
        plc=vj=pending=q=spread=edge=anchor=null;
        at=resetAt=0;
        low=-Infinity;high=Infinity;
        history.length=centers.length=0;
        if(!blocked)reason=why;
    }
    function block(why){
        gap(why);
        blocked=true;
        reason=why+' Проверьте тираж и начните наблюдение заново.';
    }
    function atCut(total){
        const n=first!==null&&lag!==null&&q!==null?first+total+q-lag:
            anchor!==null?total+anchor:null;
        return inFile(n)?n:null;
    }
    function calculate(p){
        const n=p.head!==null&&lag!==null?p.head-lag:atCut(p.total);
        const end=inFile(n)?n:null;
        p.last=end;
        p.first=end!==null&&inFile(end-p.size+1)?end-p.size+1:null;
    }
    function updatePacks(){
        for(const p of packs)if(p.segment===segment&&p.valid)calculate(p);
    }
    // A reply takes time. The position at which the XML was sampled lies
    // between the PLC totals bracketing the request. Under 1:1 motion the
    // difference Q = TXT index minus PLC total stays approximately constant.
    function bind(){
        if(!pending||!plc||plc.time<pending.to)return;
        const {v,from,to,start}=pending;
        pending=null;
        const end=history.find(x=>x.time>=to);
        if(!end||end.time-to>1500||end.total-start.total>10)
            return gap('Большой разброс за время ответа Videojet.');
        const position=v.dataCount-2,lo=position-end.total,hi=position-start.total;
        // Batch comes from a second message, sometimes a few prints later.
        if(Math.abs(v.batch-(position+1))>end.total-start.total+1)
            return gap('Счётчик партии расходится с позицией TXT.');
        low=Math.max(low,lo);
        high=Math.min(high,hi);
        // Allow a one-pack phase change between printing and cutting.
        if(low>high+1)return gap('Подача и печать расходятся. Нужна новая сверка.');
        centers.push((lo+hi)/2);
        if(centers.length>9)centers.shift();
        spread=Math.abs(high-low);
        q=Math.round(Math.max(Math.min(low,high),Math.min(Math.max(low,high),median(centers))));
        vj=v;at=to;
        reason=spread>4?'Большой разброс. Ждём более точного совпадения.':
            first===null?(anchor===null?'Для привязки отсканируйте верх готовой пачки.':'Привязка по скану. Начало TXT неизвестно.'):
            lag===null&&anchor===null?'Для калибровки отсканируйте верх готовой пачки.':'';
        for(const p of packs){
            if(p.segment!==segment||p.time>from)continue;
            if(p.valid){
                // Narrow an uncertain projection before scanning, then keep
                // the observed estimate and the measured lag together.
                if(p.scan===null&&spread<p.spread&&uint(p.total+q,99999)){
                    p.spread=spread;
                    p.head=first===null?null:first+p.total+q;
                    calculate(p);
                }
                continue;
            }
            p.spread=spread;
            if(from-p.time>10000){p.reason='Нет близкого замера Videojet.';continue;}
            if(spread>4){p.reason='Слишком большой разброс.';continue;}
            const index=p.total+q;
            if(!uint(index,99999)){p.reason='Граница вне текущего TXT.';continue;}
            p.head=first===null?null:first+index;
            p.valid=true;p.reason='';
            calculate(p);
        }
    }
    function ads(a){
        if(!a||![a.time,a.epoch,a.total,a.current,a.groups,a.batch].every(Number.isSafeInteger)||
            a.time<0||a.epoch<0||!uint(a.total)||!uint(a.groups)||!uint(a.batch,2000)||
            !a.batch||!uint(a.current,a.batch))return gap('Нужны достоверные счётчики КП4.');
        if(blocked){plc={...a};return;}
        if(plc&&(a.time<plc.time||a.time-plc.time>1500||a.epoch!==plc.epoch||
            a.total<plc.total||a.groups<plc.groups||a.groups-plc.groups>1||a.batch!==plc.batch))
            gap('Изменились счётчики, пачка или связь с КП4.');
        if(vj&&a.time-at>10000)gap('Устарели показания Videojet.');
        if(plc&&a.time===plc.time)return;
        // A group increment marks a pack, even if polling only saw the
        // first few cuts of the following pack. Never synthesize lost groups.
        const base=a.total-a.current;
        if(plc&&a.groups===plc.groups+1){
            const boundary=a.current===a.batch?a.total:base;
            if(boundary<0||edge!==null&&boundary-edge!==a.batch)
                gap('Размер готовой пачки не совпал со счётчиками КП4.');
            else{
                edge=boundary;resetAt=0;
                packs.unshift({id:nextId++,time:a.time,group:a.groups,total:boundary,size:a.batch,
                    first:null,last:null,head:null,spread:null,scan:null,lag:null,segment,
                    valid:false,reason:'Ждём следующий замер Videojet.'});
                if(packs.length>48)packs.pop();
            }
        }else if(plc&&edge!==null&&edge!==base&&!(edge===a.total&&a.current===a.batch)){
            // The PLC may wrap current one sample before it increments groups.
            if(base-edge===a.batch&&a.current<plc.current)resetAt=a.time;
            if(!resetAt||a.time-resetAt>1500||base-edge!==a.batch)
                gap('Счётчики пачки и пакетов изменились несогласованно.');
        }
        if(!plc)edge=a.current===a.batch?null:base;
        plc={...a};
        history.push(plc);
        if(history.length>150)history.shift();
        bind();
    }
    function video(v,from,to){
        if(blocked)return;
        if(!v||v.ok!==true||v.action!=='status'||v.ready!==true||v.testActive||v.testPrefix||
           !v.job||!v.selectedAt||v.fault||v.exhausted!==0||v.dataState!==1||v.dataStatus!==2||
           !uint(v.batch,4294967295)||!uint(v.total,4294967295)||!uint(v.dataCount,100000)||!v.dataCount)
            return gap('Нужен активный USB-тираж без ошибок Videojet.');
        if(v.product!==10+format||v.supplier!==16)
            return block('Не совпадает формат или поставщик.');
        if(source&&(v.selectedAt!==source.selectedAt||v.job!==source.job||
            v.dataCount<source.dataCount||v.batch<source.batch||v.total<source.total))
            return block('Задание Videojet изменилось или счётчик сброшен.');
        if(!Number.isSafeInteger(from)||!Number.isSafeInteger(to)||from<0||
            to<from||to-from>4000||from<at||pending)
            return gap('Нельзя сопоставить время ответа Videojet с КП4.');
        source={...v};
        const start=history.slice().reverse().find(x=>x.time<=from);
        if(!start||from-start.time>1500||plc.time<to-1500)
            return gap('Нет свежего замера КП4 перед запросом.');
        pending={v:{...v},from,to,start};
        bind();
    }
    function scan(id,text){
        const fail=message=>({ok:false,message});
        const p=packs.find(row=>row.id===id);
        if(!p||!p.valid||p.segment!==segment||blocked||!vj||spread>4)
            return fail('Выберите подтверждённую пачку текущей серии.');
        if(p.scan!==null)return fail('Для этой пачки уже есть скан.');
        if(typeof text!=='string')return fail('Введите девять цифр или полный код.');
        const value=text.trim(),prefix='[P1'+format+']16';
        const digits=value.startsWith(prefix)?value.slice(prefix.length):value;
        if(!/^\d{9}$/.test(digits))return fail('Нужны девять цифр или код '+prefix+' для этого формата.');
        const top=Number(digits);
        if(!inFile(top)||!inFile(top-p.size+1))return fail('Пачка выходит за границы диапазона.');
        if(packs.some(row=>row.scan===top))return fail('Этот номер уже отсканирован.');
        if(anchor!==null&&anchor!==top-p.total)return fail('Номер расходится со счётчиками. Проверьте выбор пачки.');
        if(first!==null){
            const measured=p.head-top;
            if(!uint(measured,20))return fail('Поправка вне 0–20. Проверьте начало TXT и номер пачки.');
            p.lag=measured;
        }
        p.scan=top;anchor=top-p.total;
        updatePacks();
        reason=first===null?'Привязка по скану. Начало TXT неизвестно.':'';
        return {ok:true,message:'Верхний пакет пачки №'+p.group+' сохранён.'};
    }
    function snapshot(){
        const rows=packs.filter(p=>p.segment===segment&&p.valid&&p.scan!==null);
        const measurements=rows.map(p=>p.lag).filter(Number.isInteger);
        const suggested=measurements.length>=3&&spread!==null&&spread<=4&&
            Math.max(...measurements)-Math.min(...measurements)<=2?
            Math.round(median(measurements)):null;
        const printed=vj&&first!==null&&vj.dataCount>=2?first+vj.dataCount-2:null;
        return {format,first,lag,segment,blocked,reason,spread,scans:rows.length,suggested,
            printed,cut:plc&&vj&&spread<=4?atCut(plc.total):null,
            selectedAt:vj?.selectedAt??null,ads:plc?{...plc}:null,video:vj?{...vj}:null,
            packs:packs.map(p=>({...p}))};
    }
    function applyLag(n){
        if(!uint(n,20)||blocked||snapshot().suggested!==n)return false;
        lag=n;updatePacks();
        return true;
    }
    return {ads,video,scan,gap,snapshot,applyLag};
}
// END CDEK SYNC TRACKER
