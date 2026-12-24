/* tests/run_browser.py supplies a disposable local ledger and loopback PLC. */
'use strict';
const assert=require('node:assert/strict'),{chromium}=require('playwright');
const [url,token]=process.argv.slice(2);
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.SCADA_BROWSER,headless:true,args:['--disable-gpu']});
 try{
  const page=await browser.newPage({viewport:{width:1024,height:600},hasTouch:true}),errors=[],writes=[];
  page.on('pageerror',e=>errors.push(String(e)));
  page.on('request',r=>{if(r.method()==='POST'&&/\/api\/(write|command|counter-reset)$/.test(r.url()))writes.push(r.url());});
  const base=new URL(url).origin;
  const r=await page.request.post(base+'/api/auth/setup',{headers:{'X-SCADA-Token':token},data:{password:String(Math.floor(Math.random()*800000)+100000)}});
  assert.equal(r.status(),200);
  const scope=page.locator('.wf-cdek');
  const get=k=>scope.locator('[name="'+k+'"]');
  const click=k=>scope.locator('[data-wf="'+k+'"]').first().click();
  const confirm=()=>click('confirm');
  await page.goto(url);
  await page.locator('.sc-nav-button[data-page="menu"]').click();
  const tile=page.locator('[data-page="workflows"]');
  assert.equal(await tile.getAttribute('data-menu-cell'),'3:5');
  await tile.click();await page.locator('[data-page="cdek"]').click();
  for(let i=1;i<=5;i++)await get('a'+i).fill(i===2?'000100000':'0');
  assert.equal(await get('a2').inputValue(),'000100000');
  await click('setup');await confirm();
  await get('operatorId').selectOption('1');await click('open');
  assert.match(await scope.locator('dialog').innerText(),/000100000–000199999/);
  await confirm();await scope.locator('[data-wf="close"]').waitFor();
  await click('go1');assert.equal(await get('job').inputValue(),'CDEK_code128');
  await click('go3');await get('qty').fill('260');await get('lag').fill('8');await click('save');
  await page.waitForFunction(()=>document.querySelector('.wf-result')?.textContent==='Выполнено');
  await click('go2');assert.match(await scope.innerText(),/260 пакетов/);
  assert(await scope.locator('[data-wf="arm"]').isDisabled());
  await click('go4');await get('search').fill('[P12]16000101234');await click('find');
  await page.waitForFunction(()=>document.querySelector('.wf-result')?.textContent==='Выполнено');
  assert.match(await scope.locator('table').innerText(),/КП4/);
  await click('go0');await click('close');await confirm();
  await scope.locator('[data-wf="open"]').waitFor();
  assert.match(await scope.innerText(),/000200000–000299999/);
  assert.deepEqual(errors,[]);assert.deepEqual(writes,[]);
  console.log('PASS CDEK menu, keyboard entry, job issuance, packaging, lookup, closure, no PLC writes');
 }finally{await browser.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
