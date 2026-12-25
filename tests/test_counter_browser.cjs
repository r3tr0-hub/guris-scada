/* tests/run_browser.py supplies a loopback host and a fresh, uninitialised ledger.
   Simulate the printer workflow at the HTTP boundary. No printer or USB calls. */
'use strict';
const assert=require('node:assert/strict');
const {chromium}=require('playwright');
const [url,token,,out]=process.argv.slice(2);
const base=new URL(url).origin,headers={'X-SCADA-Token':token};
const job='CDEK_code128_AUTO',ip='192.0.2.44';
const idle=()=>({state:'idle',id:0,first:12345,ip:'',format:0,selectedAt:'',job});
const lost='Результат активации неизвестен. Проверьте очередь Videojet.';
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.SCADA_BROWSER,headless:true,args:['--disable-gpu']});
 try{
  const page=await browser.newPage({viewport:{width:1024,height:600},hasTouch:true});
  page.setDefaultTimeout(7000);
  const errors=[],writes=[],commands=[];
  page.on('pageerror',e=>errors.push(String(e)));
  const setup=await page.request.post(base+'/api/auth/setup',{headers,data:{password:String(Math.floor(Math.random()*800000)+100000)}});
  assert.equal(setup.status(),200);
  const readHost=async()=>await (await page.request.get(base+'/api/cdek',{headers})).json();
  const model=await readHost(),data=model.data;
  assert.equal(data.ledger.initialized,false);
  assert.equal(data.ledger.active,null);
  assert.equal(data.test.state,'idle');
  const before=JSON.stringify(data.ledger);
  let sequence=40,loseAck=false,reads=0,verifications=0,recoveries=0;
  await page.route('**/api/**',async route=>{
   const r=route.request(),path=new URL(r.url()).pathname;
   if(path!=='/api/cdek'){
    if(r.method()==='POST'&&/^\/api\/(write|command|counter-reset|cleaning-|conveyor-mode|unwinder|connect)/.test(path)){
     writes.push(path);return route.abort();
    }
    return route.continue();
   }
   if(r.headers()['x-scada-token']!==token)return route.fulfill({status:403,json:{}});
   if(r.method()==='GET')return route.fulfill({json:model});
   const body=r.postDataJSON(),{action}=body;
   commands.push(body);
   const from=data.test.state;
   if(body.rev!==model.rev||body.testId!==data.test.id||body.id!==0||
      body.ip!==ip||body.format!==2||
      (action!=='teststatus'&&body.confirmed!==1)||
      (['testselect','testfinish','testrecover'].includes(action)&&body.verified!==1)||
      !(action==='testupload'&&from==='idle'||
        action==='testverify'&&from==='upload_unknown'&&data.test.first===12345&&!Object.hasOwn(body,'verified')||
        action==='testselect'&&from==='uploaded'||
        action==='testrecover'&&from==='unknown'&&data.test.first===12345||
        action==='teststatus'&&from==='selected'||
        action==='testfinish'&&['selected','unknown'].includes(from))){
    errors.push(body);
    return route.fulfill({status:409,json:{message:'Unexpected command'}});
   }
   model.rev++;
   data.format=2;data.videoIp=body.ip;data.ok=true;data.message='Выполнено';
   if(action==='testupload'){
    data.test={...idle(),state:'uploaded',id:++sequence,format:2,ip};
    data.video={job:'Demo',fileVerified:true};
    if(!loseAck){
     data.test.state='upload_unknown';data.video=null;
     data.ok=false;data.message='Не подтверждён оригинал тестового CIFF на принтере';
    }
   }else if(action==='testverify'){
    if(++verifications===1){
     data.ok=false;data.message='Проверка файла не удалась';
    }else{
     data.test.state='uploaded';
     data.video={job:'Demo',fileVerified:true,fieldsSent:false};
    }
   }else if(action==='testselect'||action==='testrecover'){
    if(action==='testselect'&&loseAck){
     data.test.state='unknown';data.ok=false;data.message=lost;data.video=null;
     return route.abort('failed');
    }
    if(action==='testrecover'&&++recoveries===1){
     data.ok=false;data.message='Не подтверждён остаток 10';
    }else{
     data.test.state='selected';data.test.selectedAt='2026-01-02T03:04:05';
     data.video={job,product:12,supplier:16,selectedAt:data.test.selectedAt,remaining:10,
      allocationTotal:10,allocationPrinted:0,testActive:true,testVerified:true,testPrefix:true,
      counterText:'000012345',fieldsSent:action==='testselect',fileVerified:true,batch:0};
    }
   }else if(action==='teststatus'){
    // A different activation, even for the same job, must not look like this run.
    data.video.selectedAt=++reads===1?'2026-01-02T03:04:06':data.test.selectedAt;
    data.video.remaining=reads===1?4:0;
    data.video.counterText=reads===1?'000012351':'000012355';
   }else{
    data.test=idle();data.video=null;
   }
   await route.fulfill({status:202,json:{message:'Принято'}});
  });
  const scope=page.locator('.wf-cdek'),dialog=scope.locator('dialog[open]');
  const button=k=>scope.locator('[data-wf="'+k+'"]').first();
  const available=k=>scope.locator('[data-wf="'+k+'"]:enabled').first();
  async function enter(){
   await page.goto(url);
   await page.locator('.sc-nav-button[data-page="menu"]').click();
   await page.locator('[data-page="workflows"]').click();
   await page.locator('[data-page="cdek"]').click();
   await scope.waitFor();
  }
  async function frame(name){
   assert(await scope.evaluate(s=>[s,...s.querySelectorAll('.wf-content,.wf-tabs')].every(e=>e.scrollWidth<=e.clientWidth+1)),'horizontal clipping on 1024×600');
   if(out)await page.screenshot({path:out+'/counter-'+name+'.png'});
  }
  async function confirm(action,needsCheck){
   const count=commands.length;
   await available(action).tap();await dialog.waitFor();
   assert.equal(commands.length,count,'action sent before confirmation');
   const yes=dialog.locator('[data-wf="confirm"]');
   if(action==='testverify'){
    assert((await dialog.innerText()).includes('только прочитает файл'));
    assert.equal(await dialog.locator('[name="verified"]').count(),0);
   }
   if(needsCheck){
    assert(await yes.isDisabled(),'confirmation must start locked');
    if(action==='testselect')assert((await dialog.innerText()).includes('образец AUTO без ошибки'));
    if(action==='testrecover'){
     for(const phrase of ['[T12]16000012345','0 / 10','перезагрузки','подачи','смены задания','только прочитает'])
      assert((await dialog.innerText()).includes(phrase));
     await frame('recover');
    }
    await dialog.locator('[name="verified"]').check();
   }
   assert(await yes.isEnabled());
   if(action==='testselect'&&!loseAck){
    for(const serial of ['000012345','000012354'])assert((await dialog.innerText()).includes('[T12]16'+serial));
    await frame('confirm');
   }
   // A second delivery of the button click must not send a second POST.
   await yes.evaluate(b=>{b.click();b.click();});
   await dialog.waitFor({state:'hidden'});
  }
  async function upload(){
   await available('testupload').waitFor();
   assert.equal(await scope.locator('[name="format"]').inputValue(),'2');
   await scope.locator('[name="testip"]').fill(ip);
   assert(!await available('testselect').isVisible());
   if(!loseAck){
    const format=scope.locator('[name="format"]');
    await format.selectOption('4');
    assert((await scope.innerText()).includes('[T14]16000012345'));
    await format.selectOption('2');
    assert.equal(await scope.locator('[name="testip"]').inputValue(),ip);
    for(const serial of ['000012345','000012354'])assert((await scope.innerText()).includes('[T12]16'+serial));
    await frame('start');
    await button('testupload').tap();
    assert((await dialog.innerText()).includes(ip));
    await button('cancel').tap();
    assert.deepEqual(commands,[]);
   }
   await confirm('testupload',false);
   if(!loseAck){
    await available('testverify').waitFor();
    assert.equal(await scope.locator('.wf-current').innerText(),'1. Загрузка');
    assert.equal(await button('testverify').innerText(),'Сверить файл');
    assert.equal(await button('testfinish').innerText(),'Закрыть проверку');
    assert(!await button('testrecover').isVisible());
    assert.match(await scope.innerText(),/Команда активации не отправлена/);
    for(const k of ['testupload','testselect'])assert(!await button(k).isVisible());
    assert(await scope.locator('.wf-content').evaluate(e=>e.scrollHeight<=e.clientHeight+1));
    await frame('verify');
    await button('testverify').tap();await button('cancel').tap();
    assert.equal(commands.length,1);
    await confirm('testverify',false);
    await scope.getByText('Проверка файла не удалась',{exact:true}).waitFor();
    assert(!await button('testselect').isVisible());
    assert(await available('testverify').isVisible());
    // Older test layouts stay locked, even after an unsuccessful transfer.
    data.test.first=1;model.rev++;
    await enter();await available('testfinish').waitFor();
    assert.match(await scope.innerText(),/Проба из прошлой версии/);
    assert(!await button('testverify').isVisible());
    data.test.first=12345;model.rev++;
    await enter();await available('testverify').waitFor();
    await confirm('testverify',false);
   }
   await available('testselect').waitFor();
   assert.equal(await scope.locator('.wf-current').innerText(),'2. Активация');
   assert(!await button('testverify').isVisible());
   assert((await scope.innerText()).includes(job));
   assert((await scope.innerText()).includes('При несовместимости закройте проверку'));
   if(!loseAck)await frame('loaded');
   assert.equal(await scope.locator('[name="testip"]:enabled,[name="format"]:enabled').count(),0);
   assert(!await available('testupload').isVisible());
  }
  await enter();await available('go6').waitFor();await frame('modes');
  await button('go6').tap();await upload();
  await confirm('testselect',true);
  await available('testselect').waitFor({state:'hidden'});
  await available('testfinish').waitFor();
  assert(!await button('testverify').isVisible());
  assert.match(await scope.innerText(),/\[T12\]16/);
  await scope.locator('progress[value="0"][max="10"]').waitFor();
  await frame('selected');
  await available('teststatus').tap();
  await scope.locator('progress').waitFor({state:'hidden'});
  await available('teststatus').tap();
  await scope.locator('progress[value="10"][max="10"]').waitFor();
  assert(!await available('testselect').isVisible());
  await frame('limit');
  await confirm('testfinish',true);
  await page.waitForResponse(r=>r.url()===base+'/api/cdek'&&r.request().method()==='GET'&&data.test.state==='idle');
  await enter();
  await available('go6').tap();
  loseAck=true;
  await upload();await confirm('testselect',true);
  await scope.getByText(lost,{exact:true}).first().waitFor();
  await enter(); // The same trial must remain locked after a page reload.
  await available('testfinish').waitFor();await frame('uncertain');
  for(const name of ['testupload','testselect','testverify','open','export','arm'])assert(!await available(name).isVisible(),name);
  assert.equal(await button('testrecover').innerText(),'Сверить активное');
  assert(await scope.locator('.wf-content').evaluate(e=>e.scrollHeight<=e.clientHeight+1));
  await button('testrecover').tap();await button('cancel').tap();
  assert.equal(commands.length,9);
  data.test.first=1;model.rev++;
  await enter();await available('testfinish').waitFor();
  assert(!await button('testrecover').isVisible());
  data.test.first=12345;model.rev++;
  await enter();await available('testrecover').waitFor();
  await confirm('testrecover',true);
  await scope.getByText('Не подтверждён остаток 10',{exact:true}).waitFor();
  for(const name of ['testupload','testselect','testverify'])assert(!await available(name).isVisible());
  assert(!await scope.locator('progress').isVisible());
  await confirm('testrecover',true);
  await scope.locator('progress[value="0"][max="10"]').waitFor();
  assert(!await button('testrecover').isVisible());
  assert.equal(data.video.fieldsSent,false);
  await confirm('testfinish',true);
  await page.waitForResponse(r=>r.url()===base+'/api/cdek'&&r.request().method()==='GET'&&data.test.state==='idle');
  assert.deepEqual(commands.map(x=>x.action),['testupload','testverify','testverify','testselect','teststatus','teststatus','testfinish','testupload','testselect','testrecover','testrecover','testfinish']);
  assert.deepEqual(commands.map(x=>x.testId),[0,41,41,41,41,41,41,0,42,42,42,42]);
  assert.equal(JSON.stringify((await readHost()).data.ledger),before);
  assert.deepEqual(writes,[]);assert.deepEqual(errors,[]);
  console.log('PASS isolated 10-print workflow, read-only recheck, legacy lock, confirmations, duplicate clicks, lost ACK and reload, no USB or PLC writes');
 }finally{await browser.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
