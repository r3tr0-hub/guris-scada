/* tests/run_browser.py supplies a disposable local ledger and loopback PLC.
   Native setup, lookup and rejection of the old reservation API. Inject only
   the sample history rows into GET, never issue real [P] jobs for this test.
   test_cdek_workflow.py tests the underlying lookup with real SQLite rows. */
'use strict';
const assert=require('node:assert/strict');
const {chromium}=require('playwright');
const [url,token]=process.argv.slice(2);
const base=new URL(url).origin,headers={'X-SCADA-Token':token};
const sample='[P12]16000101234';
const rows=[{id:71,format:2,line:4,operator:'Смена А'},{id:52,format:3,line:3,operator:'Смена Б'}]
 .map(job=>({...job,first:100000,last:199999,opened:'2026-01-03T06:00:00Z',closed:'2026-01-04T06:00:00Z'}));

(async()=>{
 const browser=await chromium.launch({executablePath:process.env.SCADA_BROWSER,headless:true,args:['--disable-gpu']});
 try{
  const page=await browser.newPage({viewport:{width:1024,height:600},hasTouch:true});
  page.setDefaultTimeout(7500);
  const errors=[],writes=[],actions=[];
  page.on('pageerror',e=>errors.push(String(e)));
  const setup=await page.request.post(base+'/api/auth/setup',{headers,data:{password:String(Math.floor(Math.random()*800000)+100000)}});
  assert.equal(setup.status(),200);
  const get=async()=>await (await page.request.get(base+'/api/cdek',{headers})).json();
  await page.route('**/api/**',async route=>{
   const r=route.request(),path=new URL(r.url()).pathname;
   if(path==='/api/cdek'&&r.headers()['x-scada-token']===token){
    if(r.method()==='GET'){
     const response=await route.fetch(),json=await response.json();
     if(json.data?.ledger?.initialized){
      const search=json.data.search;
      json.data.ledger.history=search===sample?[rows[0]]:search==='000101234'||!search?rows:[];
     }
     return route.fulfill({response,json});
    }
    const body=r.postDataJSON();
    actions.push(body);
    if(['setup','find'].includes(body.action))return route.continue();
   }
   if(r.method()==='GET'||['/api/ui-ready','/api/ui-lifecycle'].includes(path))return route.continue();
   writes.push([path,r.postData()]);return route.abort();
  });
  const scope=page.locator('.wf-cdek');
  const field=k=>scope.locator('[name="'+k+'"]');
  const button=k=>scope.locator('[data-wf="'+k+'"]').first();
  const nav=i=>scope.locator('.wf-tabs [data-wf="go'+i+'"]').tap();
  async function checkKiosk(){
   assert.equal(await scope.locator('img,picture,a[href],iframe,form').count(),0);
   assert.doesNotMatch(await scope.innerText(),/USB|флешк|записать TXT/i);
   assert.deepEqual(await scope.locator('button[data-wf]').evaluateAll(list=>
    list.map(x=>x.dataset.wf).filter(k=>/^(go[0178]|open|drives|export|upload|select|arm|manual|reprint|label|sample|status|preview|repeat\d+)$/.test(k))),[]);
   assert(await scope.evaluate(s=>[s,...s.querySelectorAll('.wf-tabs,.wf-content')].every(e=>e.scrollWidth<=e.clientWidth+1)));
   assert.equal(page.url(),url);assert.equal(page.context().pages().length,1);
  }
  await page.goto(url);
  await page.locator('.sc-nav-button[data-page="menu"]').click();
  const tile=page.locator('[data-page="workflows"]');
  assert.equal(await tile.getAttribute('data-menu-cell'),'3:5');
  await tile.click();await page.locator('[data-page="cdek"]').click();
  await button('testupload').waitFor();
  assert.match(await scope.innerText(),/CDEK_code128_AUTO/);
  assert.match(await scope.innerText(),/\[T12\]16000012345/);
  assert.match(await scope.innerText(),/\[T12\]16000012354/);
  await checkKiosk();
  await nav(3);assert(await button('teprint').isDisabled());await checkKiosk();
  await nav(2);assert.equal(await button('teauto').count(),0);await checkKiosk();
  await nav(5);await checkKiosk();
  for(let i=1;i<=5;i++)await field('a'+i).fill([2,3].includes(i)?'000200000':'000000000');
  assert.equal(await field('a2').inputValue(),'000200000');
  await button('setup').tap();await scope.locator('dialog[open] [data-wf="confirm"]').tap();
  await button('backup').waitFor();await checkKiosk();
  assert.equal(await field('op1').inputValue(),'Оператор 1');
  const before=await get();
  assert.deepEqual(before.data.ledger.next,[0,200000,200000,0,0]);
  assert.equal(before.data.ledger.active,null);
  // A stale pre-AUTO client can still send a well-formed open. The native
  // worker must refuse it without moving a single number.
  const rejected=await page.request.post(base+'/api/cdek',{headers,
   data:{action:'open',rev:before.rev,format:2,operatorId:1,first:'000200000'}});
  assert.equal(rejected.status(),202);
  await scope.locator('.wf-result.warn').filter({hasText:'AUTO'}).waitFor();
  const after=await get();
  assert.equal(after.rev,before.rev+1);assert.equal(after.data.ok,false);
  assert.deepEqual(after.data.ledger,before.data.ledger);
  await nav(4);
  const table=scope.locator('article:has(input[name="search"]) table tbody');
  assert.equal(await table.locator('tr').count(),2);
  await field('search').fill(sample);await field('search').press('Enter');
  await table.locator('tr').nth(1).waitFor({state:'detached'});
  assert.match(await table.innerText(),/71 · КП4/);
  assert.match(await table.innerText(),/Смена А/);
  assert.equal((await get()).data.search,sample);
  await field('search').fill('000101234');await button('find').tap();
  await table.locator('tr').nth(1).waitFor();
  assert.match(await table.innerText(),/52 · КП3/);
  await field('search').fill('[P12]99000101234');await button('find').tap();
  await scope.locator('.wf-result.warn').waitFor();
  assert.equal((await get()).data.search,'000101234');
  await button('reset').tap();
  await page.waitForFunction(()=>document.querySelector('.wf-cdek input[name="search"]')?.value==='');
  await checkKiosk();
  assert.deepEqual(actions.map(v=>v.action),['setup','find','find','find','find']);
  assert.deepEqual((await get()).data.ledger,before.data.ledger);
  assert.deepEqual(errors,[]);assert.deepEqual(writes,[]);
  console.log('PASS AUTO-only kiosk, ledger settings, rejected obsolete open, history search, no PLC writes');
 }finally{await browser.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
