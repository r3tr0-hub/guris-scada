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
    const fmts=[1,2,3,4,5].map(x=>[x,`А${x}  ·  [P1${x}]`]),tabs=['Задание','Videojet','Короб','Этикетка','Журнал','База'];
    let active=false,tab=0,fmt=2,data,rev=-1,fetching=false,sending=false,role,wait=false,interval,selectedOp,renderKey='',dialog;
    const name=k=>el(`[name="${k}"]`), val=k=>name(k)?.value.trim()??'';
    const p=()=>data.profiles[fmt-1], j=()=>data.ledger.active;
    const stateName=x=>({ok:'TXT проверен',pending:'Ожидает записи',writing:'Запись на USB',failed:'Ошибка записи'})[x]||'—';
    const wrap=(h,body,wide='')=>`<article class="${wide}"><h3>${h}</h3>${body}</article>`;
    const row=(...body)=>`<div class="wf-row">${body.join('')}</div>`;
    const note=(x,tone='')=>`<p class="${tone}">${esc(x)}</p>`;
    const section=(...parts)=>`<div class="wf-panels">${parts.join('')}</div>`;
    function confirmAction(title,text,yes) {
        if(dialog?.open)return;
        dialog=el('dialog');
        dialog.innerHTML=`<h3>${esc(title)}</h3><p>${esc(text)}</p><div>${btn('cancel','Отмена')}${btn('confirm','Подтвердить','wf-primary')}</div>`;
        dialog.querySelector('[data-wf=cancel]').onclick=()=>dialog.close();
        dialog.querySelector('[data-wf=confirm]').onclick=()=>{dialog.close();yes();};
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
        const start=!a?wrap('Выдача на КП4',
            row(pick('format','Формат',fmts,fmt),pick('operatorId','Оператор',[['','Выберите оператора'],...ops],selectedOp))+
            `<div class="wf-serial">${first<=999900000?range(first,first+99999):'Номера исчерпаны'}</div>`+
            note(`100 000 номеров  ·  Код продукта ${10+fmt}  ·  Поставщик 16`)+
            btn('open','Открыть задание','wf-primary',!ops.length||first>999900000)):
            wrap(`Задание №${a.id} · А${a.format}`,`<div class="wf-serial">${range(a.first,a.last)}</div>`+
            note(a.operator+' · '+when(a.opened))+
            note(stateName(a.status)+(a.error?' · '+a.error:''),a.status==='ok'?'good':'warn')+
            row(btn('go1','К принтеру','wf-primary'),btn('close','Закрыть задание','wf-danger',data.armed)));
        const usb=wrap('CLARiTY Data File.txt',
            note(`КП4  ·  А${fmt}  ·  На принтере ввести ${10+fmt} и 16`)+
            (!a?note('Сначала откройте задание. Выданный диапазон сохранится до записи на USB.'):
            a.status==='ok'?note('Файл проверен. Загрузите его на панели Videojet перед выбором задания. Повторная выдача файла заблокирована.','good'):
            row(btn('drives','Обновить USB'),pick('drive','Флешка',[['','Выбрать диск'],...data.drives.map((d,i)=>[i,`${d.letter}:  ·  ${d.prior==='empty'?'нет файла':'файл существует'}`])],''))+
            btn('export',a.status==='failed'?'Повторить выгрузку':'Записать на USB','wf-primary')));
        return section(start,usb,wrap('Параметры упаковки',
            row(`<strong>${q.qty} шт. в коробе</strong>`,`<strong>Поправка ${q.lag} шт.</strong>`,btn('go3','Настроить этикетку')),'wf-wide'));
    }
    function videoPage(l,a,q){
        const v=data.format===fmt?data.video:null;
        const matched=a&&a.status==='ok'&&v?.ready&&v.job===q.job&&v.product===fmt+10&&v.supplier===16;
        const cut=matched?a.first+v.dataCount-2-q.lag:-1;
        const estimate=matched&&cut>=a.first&&cut<=a.last?note('Расчёт на выходе '+pre(fmt)+pad(cut)+' · Поправка '+q.lag+' шт.','good'):'';

        const readOnly=role?'':'readonly';
        return section(
            wrap('Videojet DataFlex 6330',
                row(inp('ip','IPv4 · ZBC2',q.ip,readOnly),inp('job','Задание · CIFF',q.job,readOnly+' list="wfJobs"')+`<datalist id="wfJobs">${(data.jobs||[]).map(x=>`<option value="${esc(x)}"></option>`).join('')}</datalist>`)+
                (role?row(btn('save','Сохранить'),btn('upload','Загрузить CIFF','',!a||data.armed),btn('select','Активировать','wf-primary',!a||data.armed)):'')+
                note(`Продукт ${10+fmt}  ·  Поставщик 16. Загрузка берёт файл из local/cdek/jobs. Активация выбирает задание в памяти принтера.`)+
                row(btn('status','Прочитать состояние'),btn('preview','Получить отпечаток'))),
            wrap('Фактическое задание',
                `<div class="wf-serial">${esc(v?.job||'—')}</div>`+
                (v?note(`Продукт ${v.product??'—'}  ·  Поставщик ${v.supplier??'—'}  ·  DataFile ${v.dataCount??'—'}`,v.ready?'good':'warn')+
                note(v.fault||`Счётчик партии ${v.batch??'—'} · Снимок при последнем чтении`)+estimate:note('Для работающего задания достаточно чтения.'))+
                (v&&data.bmp?preview('image','Предпросмотр Videojet'):'<div class="wf-placeholder">BMP · Videojet</div>')));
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
            row(inp('sku','Артикул',q.sku),inp('lot','Партия на ярлыке',q.lot))+
            inp('title','Наименование',q.title)+inp('maker','Производитель и адрес',q.maker)+
            row(inp('packer','Упаковщик',q.packer),inp('inspector','Контролёр',q.inspector))+
            row(inp('date','Дата',q.date||date()),inp('shift','Смена',q.shift))+
            btn('save','Сохранить для А'+fmt,'wf-primary',data.armed)),
            wrap('Этикетка 75 × 120 мм',
            (data.labelbmp?preview('label','Макет этикетки'):'<div class="wf-placeholder">TSC TE200</div>')+
            note('Поперёк рулона 75 мм. Поправка вычитается из позиции принтера. Партия печатается только на этикетке.')+
            (a?inp('serial','Первый номер для просмотра',pad(a.first),'maxlength="16"')+btn('label','Предпросмотр без печати','',data.armed):btn('sample','Образец без выдачи номеров'))));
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
            (role?btn('backup','Создать резервную копию','',data.armed)+note(l.lastBackup||'local/cdek/'):'')+note('Выдача разрешена только на одном компьютере. Старая программа должна быть отключена.')),
            wrap('Операторы',role?l.operators.map(x=>row(inp('op'+x.id,x.active?'':'Скрыт',x.name),btn('op'+x.id,'Сохранить'),btn('hide'+x.id,x.active?'Скрыть':'Вернуть'))).join('')+
            row(inp('op0','Новый оператор'),btn('op0','Добавить')):note('Для изменений войдите как инженер.')));
    }


    function draw(){
        if(!data?.ledger){page.innerHTML=note(data?.message||'Открытие базы…','warn');return;}
        const l=data.ledger,a=j();
        if(a)fmt=a.format;
        const q=p(),top=el('.wf-content')?.scrollTop||0;
        page.innerHTML=`<div class="wf-tabs"><button type="button" data-page="workflows" title="Сценарии">‹</button>${tabs.map((x,i)=>btn('go'+i,x,tab===i?'wf-active':'')).join('')}</div>
          <div class="wf-strip"><b>КП4</b>${a?`<strong>А${fmt} · №${a.id}</strong> <span>${range(a.first,a.last)}</span>`:(tab===1||tab===3?pick('format','',fmts,fmt):'<span>Нет открытого задания</span>')}
          <span class="${data.armed?'good':'muted'}">${data.armed?'● Автопечать':'Автопечать выключена'}</span>${data.armed?btn('pause','Пауза','wf-danger'):''}</div>
          <div class="wf-content">${[jobPage,videoPage,boxPage,labelPage,history,admin][tab](l,a,q)}</div>
          <div class="wf-result" aria-live="polite"></div><dialog></dialog>`;
        el('.wf-content').scrollTop=top;
        for(const canvas of page.querySelectorAll('canvas[data-pic]'))loadPreview(canvas);
        notify(data.message||'КП4 · CDEK',!data.ok);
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
            if(!r.data||r.busy){wait=!!r.busy;notify('Выполняется операция…');return;}
            if(!active)return;
            const key=[r.rev,r.data.armed,tab===2?r.data.current:'',r.data.message,isEngineer(),tab===1?r.data.video?.dataCount:''].join('|');
            if(dialog?.open)return;
            role=isEngineer();data=r.data;rev=r.rev;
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
        sending=true;notify('Выполняется операция…');
        try{await api('/api/cdek',{action,rev,format:fmt,id:j()?.id||0,...fields});wait=true;}
        catch(e){notify(e.message,true);}
        finally{sending=false;setTimeout(refresh,100);}
    }
    page.addEventListener('change',e=>{
        if(e.target.name==='format'){fmt=+val('format');draw();}
        if(e.target.name==='operatorId')selectedOp=val('operatorId');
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
        if(k.startsWith('go')){tab=+k.slice(2);draw();el('.wf-content').scrollTop=0;return;}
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
    return {show(next){active=next==='cdek';clearInterval(interval);dialog?.close();if(active){renderKey='';refresh();interval=setInterval(refresh,750);}else if(data?.armed||wait||sending){interval=setInterval(watch,3000);}}};
}};
