/* tests/run_browser.py supplies a fresh native server and a loopback PLC.
   Simulate AUTO + TE200 at the local API boundary. Only the diagnostic report
   is sent to the real host. No Windows printer or machine commands. */
'use strict';
const assert=require('node:assert/strict');
const {isDeepStrictEqual}=require('node:util');
const {chromium}=require('playwright');
const [url,token,,out]=process.argv.slice(2);
const base=new URL(url).origin,headers={'X-SCADA-Token':token};
const printer='TSC TE200',ip='192.0.2.44',trial=43,lag=3;
const selectedAt='2026-12-25T14:46:05Z',job='CDEK_code128_AUTO';
const video=n=>({
 ok:true,action:'status',job,selectedAt,product:12,supplier:16,
 allocationTotal:10,allocationPrinted:n,remaining:10-n,total:87804273+n,batch:n,
 queueEmpty:1,queueFull:0,testActive:true,testVerified:n<10,testPrefix:true,
 counterText:String(12345+Math.min(n,9)).padStart(9,'0'),
 limitVerified:n===10,fault:n===10?'PrintLimitReached':''
});
// Top-down monochrome label-sized fixture with a single white pixel.
const bmp=Buffer.alloc(62+120*600);
bmp.write('BM');bmp.writeUInt32LE(bmp.length,2);bmp.writeUInt32LE(62,10);
bmp.writeUInt32LE(40,14);bmp.writeInt32LE(960,18);bmp.writeInt32LE(-600,22);
bmp.writeUInt16LE(1,26);bmp.writeUInt16LE(1,28);bmp.fill(255,58,61);bmp[62]=0x80;

(async()=>{
 const browser=await chromium.launch({executablePath:process.env.SCADA_BROWSER,headless:true,args:['--disable-gpu']});
 try{
  const page=await browser.newPage({viewport:{width:1024,height:600},hasTouch:true});
  page.setDefaultTimeout(7500);
  const errors=[],writes=[],commands=[],reports=[];
  page.on('pageerror',err=>errors.push(String(err)));
  const setup=await page.request.post(base+'/api/auth/setup',{headers,data:{password:String(Math.floor(Math.random()*800000)+100000)}});
  assert.equal(setup.status(),200);
  const get=async()=>await (await page.request.get(base+'/api/cdek',{headers})).json();
  const model=await get(),data=model.data,before=structuredClone(model);
  assert.equal(data.ledger.initialized,false);
  assert.equal(data.ledger.active,null);
  assert.equal(data.test.state,'idle');
  assert.equal(data.armed,false);
  assert.deepEqual(data.te.history,[]);
  Object.assign(data,{format:2,videoIp:ip,video:video(0),test:{id:trial,format:2,ip,job,state:'selected',first:12345,selectedAt}});
  const z=data.te;
  const entry=(id,state,spool,auto)=>({id,state,spool,trial:auto?trial:0,lag,format:2,printer,created:selectedAt});
  const expected=[
   {action:'queues'},
   {action:'techeck',testId:trial,printer,lag},
   {action:'tepreview',testId:trial,printer,lag,autoView:0},
   {action:'tepreview',testId:trial,printer,lag,autoView:1},
   {action:'teprint',testId:trial,printer,lag,confirmed:1},
   {action:'teauto',testId:trial,printer,lag,confirmed:1,verified:1}
  ];
  let previews=0,exporting=false;
  await page.route('**/api/**',async route=>{
   const r=route.request(),path=new URL(r.url()).pathname,method=r.method();
   const reject=()=>{
    writes.push([method,path,r.postData()]);
    return route.fulfill({status:403,json:{message:'Blocked by AUTO kiosk test'}});
   };
   if(new URL(r.url()).origin!==base)return reject();
   if(path.startsWith('/api/cdek')&&r.headers()['x-scada-token']!==token)return reject();
   if(path==='/api/cdek/label'&&method==='GET'&&data.labelbmp){
    previews++;
    return route.fulfill({status:200,contentType:'image/bmp',body:bmp});
   }
   if(path==='/api/cdek/sync-log'&&method==='POST'&&exporting){
    reports.push(r.postDataJSON());
    return route.continue();
   }
   if(path==='/api/cdek'){
    if(method==='GET')return route.fulfill({json:model});
    const body=r.postDataJSON(),next=expected[commands.length];
    if(!next||!isDeepStrictEqual(body,{...next,rev:model.rev,id:0,format:2}))return reject();
    commands.push(body);
    model.rev++;data.ok=true;
    if(body.action==='queues'){
     data.queues=[printer,'TSC TE200 (2)'];data.message='Выберите очередь TE200.';
    }else if(body.action==='techeck'){
     data.message='Проверены очередь, драйвер и размер. Для проверки бумаги напечатайте один образец.';
    }else if(body.action==='tepreview'){
     data.labelbmp++;z.previewFormat=2;z.previewAuto=body.autoView;
     data.message='Предпросмотр тестовой этикетки. Печать не запрошена.';
    }else if(body.action==='teprint'){
     z.history.unshift(entry(1,'queued',301,false));data.message='Пробная этикетка · очередь Windows №301.';
    }else{
     data.armed=true;Object.assign(z,{trial,lag,seen:0,cuts:0});
     z.history.unshift(entry(2,'watching',0,true));
     data.message='Наблюдение AUTO включено. После подтверждения 10/10 будет отправлена одна тестовая этикетка.';
    }
    return route.fulfill({status:202,json:{message:'Принято'}});
   }
   if(method==='GET'||['/api/ui-ready','/api/ui-lifecycle'].includes(path))return route.continue();
   return reject();
  });
  const scope=page.locator('.wf-cdek'),dialog=scope.locator('dialog[open]');
  const button=k=>scope.locator('[data-wf="'+k+'"]').first();
  const field=k=>scope.locator('[name="'+k+'"]');
  const nav=i=>scope.locator('.wf-tabs [data-wf="go'+i+'"]').tap();
  const banner=text=>scope.locator('.wf-result').filter({hasText:text}).waitFor();
  async function frame(name){
   assert(await scope.evaluate(s=>[s,...s.querySelectorAll('.wf-content,.wf-tabs,dialog[open]')]
    .every(e=>e.scrollWidth<=e.clientWidth+1)),'horizontal clipping at 1024×600 ('+name+')');
   if(out)await page.screenshot({path:out+'/te'+name+'.png'});
  }
  async function checkPreview(){
   await page.waitForFunction(()=>{
    const c=document.querySelector('.wf-cdek canvas[data-pic="label"]');
    return c?.width===960&&c.height===600&&
     [...c.getContext('2d').getImageData(0,0,2,1).data].join()==='255,255,255,255,0,0,0,255';
   });
   const preview=scope.locator('.wf-preview');
   assert.equal(await scope.locator('img,picture,a[href]').count(),0);
   await preview.scrollIntoViewIfNeeded();
   assert(await preview.evaluate(w=>{
    const c=w.querySelector('canvas'),r=c.getBoundingClientRect();
    const target=document.elementFromPoint(r.left+r.width/2,r.top+r.height/2);
    return getComputedStyle(c).pointerEvents==='none'&&w.contains(target)&&target!==c&&
     ['contextmenu','dragstart','selectstart'].every(name=>
      !target.dispatchEvent(new Event(name,{bubbles:true,cancelable:true})));
   }));
   await preview.hover();await preview.click({button:'right'});await preview.tap();
   assert.equal(page.url(),url);assert.equal(page.context().pages().length,1);
  }
  async function confirm(action){
   const count=commands.length,yes=dialog.locator('[data-wf="confirm"]');
   await button(action).tap();await dialog.waitFor();
   assert(await yes.isDisabled());assert.equal(commands.length,count);
   await button('cancel').tap();await dialog.waitFor({state:'hidden'});
   assert.equal(commands.length,count);
   await button(action).tap();await dialog.waitFor();
   assert(await yes.isDisabled());
   assert.match(await dialog.innerText(),/TSC TE200/);
   if(action==='teauto'){
    for(const text of ['0/10','[T12]16000012345','[T12]16000012354','E1005'])assert((await dialog.innerText()).includes(text));
    await frame('Confirm');
   }
   await dialog.locator('[name="verified"]').check();
   assert(await yes.isEnabled());assert.equal(commands.length,count);
   await yes.evaluate(b=>{b.click();b.click();});
   await dialog.waitFor({state:'hidden'});
  }
  await page.goto(url);
  await page.locator('.sc-nav-button[data-page="menu"]').click();
  await page.locator('[data-page="workflows"]').click();
  await page.locator('[data-page="cdek"]').click();
  await button('testfinish').waitFor();
  await nav(2);assert(await button('teauto').isDisabled());
  await nav(3);
  assert(await button('teprint').isDisabled());
  assert(await button('techeck').isDisabled());
  await button('queues').tap();await banner('Выберите очередь');
  assert.equal(await field('printer').inputValue(),'');
  await field('printer').selectOption(printer);
  await field('lag').fill('21');await button('teprint').tap();
  await banner('от 0 до 20');
  assert.equal(await dialog.count(),0);assert.equal(commands.length,1);
  await field('lag').fill(String(lag));await button('techeck').tap();
  await banner('Проверены очередь');await frame('Setup');
  await button('tepreview').tap();await scope.getByText('Макет · Образец TE200').waitFor();await checkPreview();
  await button('teview').tap();await scope.getByText('Макет · Тираж AUTO').waitFor();await checkPreview();
  assert(previews>=2);
  await confirm('teprint');await banner('№301');
  assert.equal(commands.length,5);assert.equal(data.armed,false);
  await nav(2);await confirm('teauto');
  const meter=scope.locator('.wf-meter');
  await meter.filter({hasText:'Videojet 0 / 10'}).waitFor();
  assert.equal(commands.length,6);assert(await button('pause').isVisible());
  const rev=model.rev;
  // Background reads update the published snapshot, not command revision.
  // Leave message unchanged at 5/10 to exercise the progress key itself.
  data.video=video(5);Object.assign(z,{seen:5,cuts:5});
  await meter.filter({hasText:'Videojet 5 / 10'}).waitFor();
  assert.match(await scope.innerText(),/У ножа ≈ 000012346/);
  await frame('Auto');
  data.video=video(10);Object.assign(z,{seen:10,cuts:10});
  data.message='Videojet 10/10 · прирост счётчика КП4 10. Сверяем завершение.';
  await meter.filter({hasText:'Videojet 10 / 10'}).waitFor();
  assert(await button('pause').isVisible());
  Object.assign(z.history[0],{state:'queued',spool:302});
  data.armed=false;data.message='AUTO 10/10 · тестовая этикетка · очередь Windows №302. Проверьте выход TE200.';
  await banner('№302');
  assert.match(await scope.innerText(),/У ножа ≈ 000012351/);
  assert.equal(model.rev,rev);assert.equal(await button('teauto').count(),0);
  assert.equal(await button('pause').count(),0);await frame('End');
  exporting=true;
  const saved=page.waitForResponse(r=>r.url()===base+'/api/cdek/sync-log');
  await button('report').tap();
  const response=await saved;
  assert.equal(response.status(),200);
  assert.match((await response.json()).path,/Sync_\d+_[0-9a-f]{32}\.json$/i);
  assert.equal(reports.length,1);
  const report=reports[0];
  assert.equal(report.schemaVersion,1);assert.equal(report.kind,'cdek-sync');
  assert.equal(report.mode,'AUTO');assert.equal(report.trial.id,trial);assert.equal(report.format,2);
  assert.equal(report.armed,false);assert.equal(report.video.fault,'PrintLimitReached');
  assert.equal(report.te.history[0].spool,302);
  for(const n of [0,5,10])assert(report.observations.some(x=>x.printed===n&&x.testId===trial));
  await nav(4);
  const history=scope.locator('article').first();
  assert.match(await history.innerText(),/AUTO №43/);assert.match(await history.innerText(),/Образец/);
  assert.match(await history.innerText(),/№302/);assert.match(await history.innerText(),/№301/);
  await nav(6);assert.match(await scope.innerText(),/Осталось 0 из 10/);
  await nav(2);assert.equal(await button('teauto').count(),0);
  assert.equal(commands.length,expected.length);
  assert.deepEqual(await get(),before,'native ledger, profile or trial changed');
  assert.deepEqual(writes,[]);assert.deepEqual(errors,[]);
  console.log('PASS AUTO TE200 sample, kiosk previews, double-click guards, 0/5/10, E1005, native report, no PLC writes');
 }finally{await browser.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
