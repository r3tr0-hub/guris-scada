/* tests/run_browser.py supplies an isolated loopback host and a mock PLC.
   Replay cached KP4 counters and Videojet status. Never send a device request. */
'use strict';
const assert=require('node:assert/strict');
const {isDeepStrictEqual}=require('node:util');
const {chromium}=require('playwright');
const [url,token,,out]=process.argv.slice(2);
const base=new URL(url).origin,headers={'X-SCADA-Token':token};
// Repeat with SCADA_SYNC_RELATIVE=1 to cover unknown TXT + an old AUTO
// entry for a different format in the SCADA journal.
const relative=process.env.SCADA_SYNC_RELATIVE==='1';
const first=100000,lag=7,batch=50;
const pad=n=>String(n).padStart(9,'0');
const code=n=>'[P12]16'+pad(n);
const video=n=>({
 ok:true,action:'status',job:'CDEK_code128',selectedAt:'2026-12-25T10:12:34',
 product:12,supplier:16,ready:true,fault:'',dataState:1,dataStatus:2,exhausted:0,
 testActive:false,testPrefix:false,batch:n,total:87620000+n,dataCount:n+1
});
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.SCADA_BROWSER,headless:true,args:['--disable-gpu']});
 try{
  const page=await browser.newPage({viewport:{width:1024,height:600},hasTouch:true});
  page.setDefaultTimeout(15000);
  const errors=[],writes=[],commands=[],exports=[];
  page.on('pageerror',err=>errors.push(String(err)));
  const setup=await page.request.post(base+'/api/auth/setup',{headers,data:{password:String(Math.floor(Math.random()*800000)+100000)}});
  assert.equal(setup.status(),200);
  const get=async path=>(await page.request.get(base+path,{headers})).json();
  const model=await get('/api/cdek'),data=model.data,state=await get('/api/state');
  assert.equal(data.ledger.initialized,false);
  assert.equal(data.ledger.active,null);
  assert.equal(data.test.state,'idle');
  assert.equal(data.armed,false);
  assert.equal(state.auth.role,'engineer');
  const before=JSON.stringify(data);
  const ip=data.profiles[1].ip||'192.0.2.44';
  if(relative)data.test={...data.test,state:'selected',id:111,first:12345,ip,format:4,
   selectedAt:'2026-01-02T03:04:05',job:'CDEK_code128_AUTO'};
  if(!data.syncLog)await page.context().grantPermissions(['clipboard-write','clipboard-read'],{origin:base});
  let cuts=38247,target=cuts,lastPost=0,stopped=false,exporting=false;
  await page.route('**/api/**',async route=>{
   const r=route.request(),path=new URL(r.url()).pathname,method=r.method();
   const reject=()=>{
    writes.push([method,path,r.postData()]);
    return route.fulfill({status:403,json:{message:'Blocked by passive test'}});
   };
   if(new URL(r.url()).origin!==base)return reject();
   if(path==='/api/state'&&method==='GET'){
    // Accelerated replay. Hold each boundary through a full status exchange.
    const now=Date.now();
    if(now-lastPost>450)cuts=Math.min(target,cuts+2);
    const values={total:8700000+cuts,current:cuts%batch,groups:1000+Math.floor(cuts/batch),batch};
    for(const [k,value] of Object.entries(values))
     state.fields[k]={...state.fields[k],value,observedMonoMs:k==="batch"?now-now%500:now,quality:true,ageMs:k==="batch"?now%500:0};
    Object.assign(state,{epoch:1,connected:true,adsState:5});
    return route.fulfill({json:state});
   }
   if(path==='/api/cdek'){
    if(r.headers()['x-scada-token']!==token)return reject();
    if(method==='GET')return route.fulfill({json:model});
    if(method!=='POST'||stopped)return reject();
    const body=r.postDataJSON();
    const expected=relative?{action:'teststatus',format:4,testId:111,ip,rev:model.rev}:data.profiles[1].ip===ip?{action:'status',format:2,rev:model.rev}:
     {action:'teststatus',format:2,testId:0,ip,rev:model.rev};
    if(!isDeepStrictEqual(body,expected))return reject();
    lastPost=Date.now();commands.push(body);model.rev++;
    Object.assign(data,{format:2,videoIp:ip,ok:true,message:'Выполнено',video:video(cuts+lag)});
    return route.fulfill({status:202,json:{message:'Принято'}});
   }
   if(path==='/api/cdek/sync-log'&&method==='POST'&&exporting&&data.syncLog){
    exports.push(r.postDataJSON());
    return route.continue();
   }
   if(method==='GET'||(method==='POST'&&['/api/ui-ready','/api/ui-lifecycle'].includes(path)))return route.continue();
   return reject();
  });
  const scope=page.locator('.wf-cdek'),dialog=scope.locator('dialog[open]');
  const button=k=>scope.locator('[data-cut="'+k+'"]');
  const field=k=>scope.locator('[name="'+k+'"]');
  const output=k=>scope.locator('[data-cut-out="'+k+'"]');
  async function frame(name){
   assert(await scope.evaluate(s=>[s,...s.querySelectorAll('.wf-content,.wf-tabs,dialog[open]')]
    .every(e=>e.scrollWidth<=e.clientWidth+1)),'horizontal clipping at 1024×600 ('+name+')');
   if(out)await page.screenshot({path:out+'/sync'+name+'.png'});
  }
  await page.goto(url);
  await page.locator('.sc-nav-button[data-page="menu"]').click();
  await page.locator('[data-page="workflows"]').click();
  await page.locator('[data-page="cdek"]').click();
  await scope.locator('[data-wf="go8"]:enabled').first().tap();
  await field('cutFmt').selectOption('2');
  if(relative)assert.equal(await field('cutIp').inputValue(),ip);else await field('cutIp').fill(ip);
  await field('cutFirst').fill(relative?'':pad(first));
  await field('cutLag').fill('');
  await field('cutLag').blur();
  await frame('Setup');
  assert.deepEqual(commands,[],'opening setup must be passive');
  await button('start').tap();
  await output('job').filter({hasText:'CDEK_code128'}).waitFor();
  if(relative)assert.equal(await output('head').innerText(),'—');else await output('head').filter({hasText:pad(first+cuts+lag-1)}).waitFor();
  assert(commands.length>0);
  for(let id=1;id<=3;id++){
   const boundary=38200+batch*id,top=first+boundary-1;
   target=boundary+2;
   await scope.locator('[data-cut="scan'+id+'"]:enabled').waitFor();
   assert(await button('apply').isHidden());
   if(id===3)await frame('Run');
   await button('scan'+id).tap();
   await dialog.waitFor();
   const scan=dialog.locator('[name="cutCode"]');
   if(id===1){
    await scan.fill('[P13]16'+pad(top));await scan.press('Enter');
    assert(await dialog.isVisible(),'wrong format accepted');
    assert.match(await dialog.locator('[role="alert"]').innerText(),/\[P12\]16/);
   }
   await scan.fill(id===2?pad(top):code(top));
   if(id===3)await frame('Scan');
   await scan.press('Enter');
   await dialog.waitFor({state:'hidden'});
   assert(!await scope.locator('[data-cut="scan'+id+'"]:enabled').count(),'duplicate scan available');
  }
  if(!relative){
   await output('suggest').filter({hasText:'7'}).waitFor();
   await button('apply').tap();
  }
  assert.equal(await output('lag').innerText(),relative?'—':'7');
  assert.equal(await output('scans').innerText(),'Сверено · 3');
  assert(await button('apply').isHidden());
  await button('stop').tap();stopped=true;
  const count=commands.length;
  await frame('End');
  exporting=true;
  let report;
  if(data.syncLog){
   const saved=page.waitForResponse(r=>r.url()===base+'/api/cdek/sync-log');
   await button('export').tap();
   const response=await saved;
   assert.equal(response.status(),200);
   assert.match((await response.json()).path,/Sync_\d+_[0-9a-f]{32}\.json$/i);
   assert.equal(exports.length,1);
   report=exports[0];
  }else{
   await button('export').tap();
   await page.waitForFunction(async()=> (await navigator.clipboard.readText()).includes('cdek-sync'));
   report=JSON.parse(await page.evaluate(()=>navigator.clipboard.readText()));
  }
  assert.equal(report.schemaVersion,1);
  assert.equal(report.kind,'cdek-sync');
  assert.equal(report.format,2);
  assert(report.ended>=report.started);
  assert.equal(report.config.first,relative?null:first);
  assert.equal(report.config.lag,null);
  assert.equal(report.snapshot.suggested,relative?null:lag);
  assert.equal(report.snapshot.lag,relative?null:lag);
  assert.equal(report.snapshot.scans,3);
  assert.equal(report.events.filter(e=>e.type==='scan').length,3);
  assert.deepEqual(report.snapshot.packs.map(p=>[p.id,p.first,p.last,p.scan,p.head,p.lag,p.valid]),[3,2,1].map(id=>{
   const top=first+38200+batch*id-1;
   return [id,top-batch+1,top,top,relative?null:top+lag,relative?null:lag,true];
  }));
  assert(report.readings.length>=4);
  assert(report.signals.length>=4);
  // Stop may coincide with one in-flight request whose result is discarded.
  assert(count-report.readings.length===0||count-report.readings.length===1);
  await page.waitForTimeout(2200); // Longer than one status polling period.
  assert.equal(commands.length,count);
  assert.equal(JSON.stringify((await get('/api/cdek')).data),before,'ledger, trial or profile changed');
  assert.deepEqual(writes,[]);assert.deepEqual(errors,[]);
  console.log('PASS passive USB, 3 scans, '+(relative?'relative, previous AUTO':'7-pack correction')+', '+(data.syncLog?'host file':'clipboard')+', no device or profile writes');
 }finally{await browser.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
