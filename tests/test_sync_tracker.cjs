/* Archived 0.1.42 estimator. Not packaged in the AUTO-only kiosk. */
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const src=fs.readFileSync(process.argv[2]||path.join(__dirname,'fixtures/usb_tracker_042.js'),'utf8');
const body=src.split('// BEGIN CDEK SYNC TRACKER')[1]?.split('// END CDEK SYNC TRACKER')[0];
assert(body);
const create=new Function("'use strict';\n"+body+"\nreturn createCutTracker;")();
const start=12345;
const config={format:2,first:start,lag:null};
const plc=(time,count,extra={})=>({time,epoch:1,total:87000+count,batch:50,
    groups:400+Math.floor(count/50),current:count%50,...extra});
const status=(n,extra={})=>({ok:true,action:'status',job:'CDEK_code128',selectedAt:'46380.65',product:12,
    supplier:16,batch:n,total:87662000+n,dataCount:n+1,ready:true,dataState:1,dataStatus:2,
    exhausted:0,testActive:false,testPrefix:false,fault:'',...extra});
const code=(top,fmt=2)=>'[P1'+fmt+']16'+String(top).padStart(9,'0');
function observation(conf=config){
    const t=create(conf);
    t.ads(plc(1000,46));
    t.video(status(53),1000,1000);
    t.ads(plc(1200,49));
    t.ads(plc(1500,51)); // 50th cut fell between samples
    assert(!t.snapshot().packs[0].valid);
    assert(!t.scan(1,'000012394').ok);
    t.video(status(59),1500,1700);
    assert(!t.snapshot().packs[0].valid);
    t.ads(plc(1800,52));
    return t;
}
for(const bad of [{format:0},{format:6},{first:999900001},{first:-1},{lag:21},{lag:1.5}])
    assert.throws(()=>create({...config,...bad}),RangeError);
{
    const t=observation();
    const p=t.snapshot().packs[0];
    assert.equal(p.group,401);
    assert.equal(p.total,87050);
    assert.equal(p.head,12401);
    assert.equal(p.spread,0);
    assert.equal(p.last,null);
    assert.equal(t.snapshot().printed,12403);
    assert(!t.applyLag(7));
    for(const text of ['12394','[P13]16000012394','[P12]17000012394','[T12]16000012394','0000123x4','000012310','000012402','[P12]160000123940',''])
        assert(!t.scan(p.id,text).ok,text);
    assert(t.scan(p.id,code(12394)).ok);
    assert(!t.scan(p.id,'000012394').ok);
    assert.equal(t.snapshot().packs[0].lag,7);
    assert.equal(t.snapshot().cut,12396);
    for(let i=53;i<=153;i++){
        const ms=1800+(i-52)*200;
        t.ads(plc(ms,i));
        if(i%10===0||i===153)t.video(status(i+7),ms,ms);
        if(i===100||i===150){
            const latest=t.snapshot().packs[0];
            assert.equal(latest.first,start+i-50);
            assert.equal(latest.last,start+i-1);
            assert(!t.scan(latest.id,'000012394').ok);
            assert(!t.scan(latest.id,code(start+i+1)).ok);
            assert.equal(t.snapshot().suggested,null);
            assert(t.scan(latest.id,String(start+i-1).padStart(9,'0')).ok);
        }
    }
    assert.equal(t.snapshot().scans,3);
    assert.equal(t.snapshot().suggested,7);
    assert(!t.applyLag(6));
    assert(t.applyLag(7));
    assert.equal(t.snapshot().lag,7);
    assert.equal(t.snapshot().cut,12497);
    // Detached snapshots, no mixing of observations across interruptions.
    const copy=t.snapshot();
    copy.packs[0].scan=1;copy.ads.total=0;copy.video.batch=1;
    assert.equal(t.snapshot().packs[0].scan,12494);
    assert.equal(t.snapshot().video.batch,160);
    assert.notEqual(t.snapshot().ads.total,0);
    t.gap('Опрос прерван');
    assert.equal(t.snapshot().suggested,null);
    assert.equal(t.snapshot().scans,0);
    assert.equal(t.snapshot().cut,null);
    assert(t.snapshot().packs.every(x=>!x.valid));
    const seg=t.snapshot().segment;t.gap('Пауза');assert.equal(t.snapshot().segment,seg);
    t.ads(plc(30000,161));t.video(status(168,{selectedAt:'new'}),30000,30000);
    assert(t.snapshot().blocked);
}
{
    const t=observation({format:2,first:null,lag:7});
    assert.equal(t.snapshot().printed,null);
    assert.equal(t.snapshot().cut,null);
    assert.equal(t.snapshot().packs[0].head,null);
    assert(t.scan(1,code(12394)).ok);
    assert.equal(t.snapshot().cut,12396);
    assert.equal(t.snapshot().packs[0].first,12345);
    assert.equal(t.snapshot().packs[0].lag,null);
    assert.equal(t.snapshot().suggested,null);
    t.ads(plc(1950,53));assert.equal(t.snapshot().cut,12397);
    t.gap('Отмена');assert.equal(t.snapshot().cut,null);
}
for(const first of [0,999900000])for(const lag of [0,7,20]){
    const t=create({format:5,first,lag});
    t.ads(plc(10,49));t.ads(plc(120,50));
    t.video(status(50+lag,{product:15}),120,120);
    const p=t.snapshot().packs[0];
    assert.equal(p.first,first);
    assert.equal(p.last,first+49);
    assert(t.scan(p.id,code(first+49,5)).ok);
    assert.equal(t.snapshot().packs[0].lag,lag);
}
for(const bad of [{ready:false},{exhausted:1},{testPrefix:true},{testActive:true},{action:'preview'},
    {fault:'Paper'},{job:''},{selectedAt:''},{dataState:0},{dataStatus:0},{product:14},{supplier:15},
    {dataCount:null},{dataCount:100001},{batch:80},{total:10},{dataCount:57},{selectedAt:'other'},{job:'changed'}]){
    const t=observation();
    t.video(status(59,bad),1800,1800);
    assert(!t.scan(1,code(12394)).ok,JSON.stringify(bad));
    assert.equal(t.snapshot().cut,null);
}
for(const bad of [{time:1500},{time:3500},{epoch:2},{current:-1},{current:51},{groups:397},{groups:404},{batch:40},{total:4}]){
    const t=observation();
    t.ads(plc(1950,53,bad));
    assert(!t.scan(1,code(12394)).ok);
    assert.equal(t.snapshot().cut,null);
}
{
    // PLC may expose the final "50" for one or more cycles before clearing.
    const t=create(config);
    t.ads(plc(10,49));
    t.ads(plc(110,50,{current:50}));
    t.ads(plc(210,50,{current:50}));
    t.ads(plc(310,50));
    t.video(status(57),310,310);
    assert.equal(t.snapshot().packs[0].head,12401);
    t.ads(plc(410,51));assert(t.scan(1,'000012394').ok);
}
{
    const t=create(config);
    t.ads(plc(10,49));
    t.ads(plc(100,50,{groups:400})); // current wraps first
    t.ads(plc(210,51));
    t.video(status(58),210,210);
    assert.equal(t.snapshot().packs[0].head,12401);
}
{
    // Bracket of three cuts, a delayed scan must use the original pack edge.
    const t=create({...config,lag:7});
    t.ads(plc(10,49));t.ads(plc(110,50));t.ads(plc(410,52));
    t.video(status(61),410,900);t.ads(plc(920,55));
    assert.equal(t.snapshot().packs[0].spread,3);
    t.ads(plc(1220,57));t.video(status(64),1220,1220);
    assert(t.scan(1,code(12394)).ok);
    assert.equal(t.snapshot().spread,0);
    assert.equal(t.snapshot().packs[0].head,12401);
    assert.equal(t.snapshot().packs[0].lag,7);
}
{
    const t=create(config);t.ads(plc(10,49));t.ads(plc(100,50));
    t.video(status(60),110,950);t.ads(plc(1000,57));
    assert(t.snapshot().spread>4);
    assert(!t.scan(1,code(12394)).ok);
    t.ads(plc(1150,58));t.video(status(65),1150,1150);
    assert(t.snapshot().packs[0].valid);
    t.ads(plc(1300,59));t.video(status(71),1300,1300);
    assert(!t.snapshot().packs[0].valid);
}
{
    const t=observation();
    for(let i=1;i<=11;i++)t.ads(plc(1800+i*1000,53+i));
    assert(!t.scan(1,code(12394)).ok);
    assert.equal(t.snapshot().printed,null);
}
{
    const t=create(config);
    for(let i=0;i<3200;i++){
        const ms=i*200;
        t.ads(plc(ms,i));
        if(i%12===0)t.video(status(i+7),ms,ms);
    }
    const s=t.snapshot();assert.equal(s.packs.length,48);
    assert(!t.scan(1,code(12394)).ok);
    assert(s.packs.filter(x=>x.valid).length>=47);
}
console.log('PASS passive USB alignment, delayed scans, 3-pack lag, relative anchors, resets, drift, timeout, bounded history');
