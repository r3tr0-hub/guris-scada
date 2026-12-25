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
