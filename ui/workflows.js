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
                'Проверить счётчик',!!a||!role||data.armed));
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
            'Сверьте [T и номер на панели. Подачу запускают на станке. После 10 оттисков остановите КП4.';
        return section(wrap(title,details+
            (selected&&valid?`<div class="wf-meter"><strong>Осталось ${v.remaining} из 10</strong> по последнему чтению</div><progress max="10" value="${10-v.remaining}"></progress>`:'')+
            note(hint,legacy||pendingFile||uncertain||selected&&!valid?'warn':'')+(selected?tools+row(done):row(op,done)+tools)),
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
        if(!active||fetching||sending)return;
        fetching=true;
        try{
            const r=await api('/api/cdek');
            if(!active||sending||r.rev<rev)return;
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
        if(!k||['cancel','confirm'].includes(k)||!data?.ledger)return;
        if(sending||wait&&k!=='pause')return;
        const l=data.ledger,a=j(),q=p(),f=fmt;
        const ask=(title,text,action,args={})=>confirmAction(title,text,()=>send(action,args));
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
            if(k==='testselect'&&t.first===trialFirst)return confirmAction('Активировать тестовый тираж?',who+`. От ${trialCode(f,t.first)} до ${trialCode(f,t.first+9)}. До подачи сверьте [T, первый номер и лимит 10. Лимит принтера не останавливает КП4.`,()=>send(k,{...args,verified:1}),'КП4 остановлена. На панели виден образец AUTO без ошибки. Очередь пуста. Образцы пойдут отдельно.','Активировать');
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
    return {show(next){active=next==='cdek';clearInterval(interval);dialog?.close();if(active){tab=data?.armed?2:7;renderKey='';refresh();interval=setInterval(refresh,750);}else if(data?.armed||wait||sending){interval=setInterval(watch,3000);}}};
}};
