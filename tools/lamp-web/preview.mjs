import { createRequire } from 'node:module';
import { strict as assert } from 'node:assert';
import { resolve, join } from 'node:path';
import { pathToFileURL } from 'node:url';
const { chromium }=createRequire(import.meta.url)('playwright');

if (!process.argv[2]) throw Error('Provide the synthetic capture directory');
const dir=resolve(process.argv[2]);
const browser=await chromium.launch({
  executablePath:process.env.CHROME || undefined, headless:true,
  args:['--disable-background-networking','--disable-sync','--no-default-browser-check','--no-first-run']
});
try {
  const page=await browser.newPage({viewport:{width:800,height:1190},colorScheme:'dark',
    offline:true,reducedMotion:'reduce',serviceWorkers:'block'});
  page.setDefaultTimeout(4000);
  const target=pathToFileURL(join(dir,'comparison-lamp-web.html')).href;
  const requests=[];
  page.on('request',r=>requests.push(r.url()));
  await page.goto(target);
  const buttons=page.locator('#view button'),steps=page.locator('#states button:not(#play)');
  assert.equal(await buttons.count(),4);
  assert.equal(await steps.count(),6);
  assert.equal(await page.locator('#play').textContent(),'Play');
  for(let n=0;n<4;n++){
    await buttons.nth(n).click();
    for(let i=0;i<6;i++){
      await steps.nth(i).click();
      const bounds=await page.locator('img').evaluateAll(async images=>{
        await Promise.all(images.map(image=>image.decode()));
        return images.map(image=>[image.naturalWidth,image.naturalHeight]);
      });
      const expected=n<2?[1152,780]:[390,844];
      assert.deepEqual(bounds,[expected,expected]);
    }
  }
  await steps.first().click();
  await page.mouse.move(1,1);
  assert.deepEqual(requests,[target]);
  await page.locator('main').screenshot({path:join(dir,'lamp-web-preview.png')});
  console.log('PASS 24 before/after pairs · offline comparison');
}finally{await browser.close()}
