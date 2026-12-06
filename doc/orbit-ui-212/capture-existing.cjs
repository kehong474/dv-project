const fs=require('node:fs'),path=require('node:path');
const {chromium}=require('/Users/a1/.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules/playwright');
(async()=>{
 const browser=await chromium.launch({headless:true,executablePath:'/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'});
 const page=await browser.newPage({viewport:{width:1600,height:1080},deviceScaleFactor:1});
 const errors=[];page.on('pageerror',e=>errors.push(e.message));
 if(process.argv.includes('--proposal')) {
  await page.setViewportSize({width:1600,height:1132});
  for (const name of ['ui-proposal','event-distribution','prompt-draft']) {
   await page.goto('file://'+encodeURI(path.join(__dirname,name+'.svg')));
   await page.screenshot({path:path.join(__dirname,name+'.png')});
  }
  console.log('Rendered proposal states',errors);await browser.close();return;
 }
 await page.goto('file://'+encodeURI(path.resolve('code/orbit/index.html')));
 await page.waitForSelector('#dashboard:not([hidden])');
 await page.locator('#runs button').filter({hasText:/^L1$/}).click();
 await page.waitForFunction(()=>[...document.querySelectorAll('#orbit svg text')].some(e=>e.textContent==='L1'));
 console.log('deviations',await page.locator('#deviations').innerText());
 const step=page.locator('#deviations button').filter({hasText:/步骤 38/});
 if(await step.count()) await step.first().click();
 console.log('evidence', (await page.locator('#evidence').innerText()).slice(0,3200));
 console.log('status',await page.locator('#status-view').innerText());
 const result=await page.evaluate(()=>{
  const out={};
  for(const id of ['orbit','timeline','brush','flow','evidence-state','evidence']){
   const svgs=[...document.querySelectorAll('#'+id+' svg')];
   out[id]=svgs.map(svg=>{
    const clone=svg.cloneNode(true),a=[svg,...svg.querySelectorAll('*')],b=[clone,...clone.querySelectorAll('*')];
    const props=['fill','stroke','stroke-width','font-family','font-size','font-weight','opacity','stroke-dasharray','paint-order','text-anchor'];
    a.forEach((el,i)=>{const style=getComputedStyle(el);for(const p of props){let v=style.getPropertyValue(p);if(v)b[i].setAttribute(p,v);}});
    return {svg:clone.outerHTML,rect:{width:svg.getBoundingClientRect().width,height:svg.getBoundingClientRect().height},viewBox:svg.getAttribute('viewBox')};
   });
  }
  return out;
 });
 fs.writeFileSync(path.join(__dirname,'existing-charts.json'),JSON.stringify(result));
 await page.screenshot({path:path.join(__dirname,'existing-page.png')});
 console.log('extracted',Object.fromEntries(Object.entries(result).map(([k,v])=>[k,v.map(s=>s.viewBox)])),'errors',errors);
 await browser.close();
})();
