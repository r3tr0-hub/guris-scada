/* tests/run_browser.py supplies a disposable local ledger and loopback PLC. */
'use strict';
const assert=require('node:assert/strict'),{chromium}=require('playwright');
const [url,token]=process.argv.slice(2);
// Top-down monochrome BMP in the same resolution as the 75 × 120 mm label.
const bmp=Buffer.alloc(62+120*600);
bmp.write('BM');bmp.writeUInt32LE(bmp.length,2);bmp.writeUInt32LE(62,10);
bmp.writeUInt32LE(40,14);bmp.writeInt32LE(960,18);bmp.writeInt32LE(-600,22);
bmp.writeUInt16LE(1,26);bmp.writeUInt16LE(1,28);bmp.fill(255,58,61);
bmp[62]=0x80; // one white pixel at top left on black
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.SCADA_BROWSER,headless:true,args:['--disable-gpu']});
 try{
  const page=await browser.newPage({viewport:{width:1024,height:600},hasTouch:true}),errors=[],writes=[];
  page.on('pageerror',e=>errors.push(String(e)));
  page.on('request',r=>{if(r.method()==='POST'&&/\/api\/(write|command|counter-reset)$/.test(r.url()))writes.push(r.url());});
  const base=new URL(url).origin;
  // Keep the real ledger and all commands. Stub only the two Windows-only previews.
  await page.route('**/api/cdek',async route=>{
   if(route.request().method()!=='GET')return route.continue();
   const response=await route.fetch(),json=await response.json();
   if(json.data)Object.assign(json.data,{format:2,videoIp:json.data.profiles[1].ip,video:{job:'CDEK_code128'},bmp:1,labelbmp:1});
   await route.fulfill({response,json});
  });
  await page.route(/\/api\/cdek\/(label|image)$/,route=>{
   const allowed=route.request().headers()['x-scada-token']===token;
   return route.fulfill({status:allowed?200:403,contentType:'image/bmp',body:allowed?bmp:''});
  });
  const r=await page.request.post(base+'/api/auth/setup',{headers:{'X-SCADA-Token':token},data:{password:String(Math.floor(Math.random()*800000)+100000)}});
  assert.equal(r.status(),200);
  const scope=page.locator('.wf-cdek');
  const get=k=>scope.locator('[name="'+k+'"]');
  const click=k=>scope.locator('[data-wf="'+k+'"]').first().click();
  const confirm=()=>click('confirm');
  async function checkPreview(pic){
   const selector='.wf-cdek .wf-preview canvas[data-pic="'+pic+'"]';
   await page.waitForFunction(s=>{
    const c=document.querySelector(s);
    return c?.width===960&&c.height===600&&
     [...c.getContext('2d').getImageData(0,0,2,1).data].join()=== '255,255,255,255,0,0,0,255';
   },selector,{timeout:5000});
   const preview=scope.locator('.wf-preview'),here=page.url();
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
   assert.equal(page.url(),here);assert.equal(page.context().pages().length,1);
  }
  await page.goto(url);
  await page.locator('.sc-nav-button[data-page="menu"]').click();
  const tile=page.locator('[data-page="workflows"]');
  assert.equal(await tile.getAttribute('data-menu-cell'),'3:5');
  await tile.click();await page.locator('[data-page="cdek"]').click();await click('go0');
  for(let i=1;i<=5;i++)await get('a'+i).fill(i===2?'000100000':'0');
  assert.equal(await get('a2').inputValue(),'000100000');
  await click('setup');await confirm();
  await get('operatorId').selectOption('1');await click('open');
  assert.match(await scope.locator('dialog').innerText(),/000100000–000199999/);
  await confirm();await scope.locator('[data-wf="close"]').waitFor();
  await click('go1');assert.equal(await get('job').inputValue(),'CDEK_code128');
  await checkPreview('image');
  await click('go3');await checkPreview('label');
  await get('qty').fill('260');await get('lag').fill('8');await click('save');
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
  console.log('PASS CDEK menu, keyboard entry, job issuance, kiosk previews, packaging, lookup, closure, no PLC writes');
 }finally{await browser.close();}
})().catch(err=>{console.error(err);process.exitCode=1;});
