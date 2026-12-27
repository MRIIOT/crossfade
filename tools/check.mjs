import { chromium } from 'playwright-core'
import { mkdir } from 'node:fs/promises'
import { strict as assert } from 'node:assert'

const browser = await chromium.launch({
  channel:process.env.BROWSER_CHANNEL||'chrome',headless:true,
  args:['--enable-unsafe-swiftshader','--mute-audio'],
})
try {
  await mkdir('artifacts',{recursive:true})
  const page=await browser.newPage({viewport:{width:1440,height:900}})
  const errors=[]
  page.on('pageerror',e=>errors.push(String(e)))
  page.on('console',msg=>{
    if(msg.type()==='error'){errors.push(msg.text());console.error(msg.text())}
  })
  const shot=name=>page.screenshot({path:'artifacts/'+name+'.png'})
  // Control song time in the last test so a swipe spans the same beat on
  // fast GPUs and slower software WebGL implementations.
  await page.addInitScript(()=>{
    window.AudioContext=class extends AudioContext{
      get currentTime(){return window.testTime??super.currentTime}
    }
  })
  await page.goto('http://127.0.0.1:5173/',{waitUntil:'networkidle'})
  await page.waitForSelector('#play:enabled',{timeout:15000})
  await page.evaluate(()=>document.fonts.ready)
  await shot('menu')
  console.log('Home',await page.locator('#track').innerText())
  assert.equal(errors.length,0,errors.join('\n'))
  if(process.argv.includes('--quick')) {
    await page.setViewportSize({width:390,height:844})
    await page.waitForTimeout(400)
    await shot('mobile')
  }else{
    await page.click('#track')
    await shot('tracks')
    const count=await page.locator('#content .choice').count()
    for(let i=0;i<count-1;i++){
      if(i)await page.click('#track')
      const selected=await page.locator('#content .choice span').nth(i).evaluate(el=>el.firstChild.textContent)
      await page.locator('#content .choice').nth(i).click()
      await page.waitForSelector('#play:enabled')
      assert.equal(await page.locator('#trackName').textContent(),selected)
      console.log('Decoded',selected,await page.locator('#details').textContent())
    }
    for(const setting of ['Easy','Hard','Normal']){
      await page.click('#difficulty')
      await page.getByRole('button',{name:new RegExp(setting)}).click()
      assert.equal(await page.locator('#difficulty span').innerText(),setting)
    }
    await page.click('#sabers')
    await page.locator('.choice').last().click()
    await page.click('#settings')
    await page.check('#reduced')
    await page.click('#close')
    await page.setViewportSize({width:960,height:600})
    await page.click('#play')
    await page.waitForTimeout(1550)
    await shot('play')
    await page.waitForTimeout(1200)
    await page.keyboard.press('Escape')
    await page.waitForSelector('dialog[open]')
    assert.equal(await page.locator('#title').innerText(),'PAUSED')
    await page.getByRole('button',{name:'Resume'}).click()
    await page.waitForTimeout(400)
    await page.click('#pause')
    await page.getByRole('button',{name:'Main menu'}).click()
    await page.waitForSelector('#menu')
    const sampleRate=8000
    const wav=Buffer.alloc(44+sampleRate*2*6)
    wav.write('RIFF')
    wav.writeUInt32LE(wav.length-8,4)
    wav.write('WAVEfmt ',8)
    wav.writeUInt32LE(16,16)
    wav.writeUInt16LE(1,20)
    wav.writeUInt16LE(1,22)
    wav.writeUInt32LE(sampleRate,24)
    wav.writeUInt32LE(sampleRate*2,28)
    wav.writeUInt16LE(2,32)
    wav.writeUInt16LE(16,34)
    wav.write('data',36)
    wav.writeUInt32LE(wav.length-44,40)
    await page.setInputFiles('#file',{name:'Silence.wav',mimeType:'audio/wav',buffer:wav})
    await page.waitForSelector('#play:enabled')
    assert.equal(await page.textContent('#trackName'),'Silence')
    await page.evaluate(()=>window.testTime=0)
    await page.click('#play')
    const swipe=(x,t)=>page.evaluate(async([clientX,time])=>{
      window.testTime=time
      document.querySelector('#world').dispatchEvent(new PointerEvent('pointermove',{clientX,clientY:266}))
      await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(()=>resolve())))
    },[x,t])
    await swipe(315,2.035)
    await swipe(525,2.115)
    assert.equal(await page.textContent('#score'),'100')
    await swipe(375,6.21)
    assert.equal(await page.textContent('#title'),'Track complete')
    await page.getByRole('button',{name:'Play again'}).click()
    await page.waitForSelector('#hud')
    await page.waitForFunction(()=>document.querySelector('#score').textContent==='0')
    assert.equal(errors.length,0,errors.join('\n'))
    console.log('Controls, local WAV import, desktop cut, results and replay verified')
  }
} finally {
  await browser.close()
}
