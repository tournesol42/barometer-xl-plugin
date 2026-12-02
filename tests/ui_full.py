# The converted interface in a headless browser with a fake plugin backend: builds, takes plugin status, sends commands.
import asyncio, json, math, base64, struct, sys
from playwright.async_api import async_playwright
mock = """window.__JUCE__={backend:{sent:[],emitEvent(n,o){this.sent.push(o)},addEventListener(n,f){window._st=f}}};"""
def voice(i, mode):
    ck = {'nv':2,'half':1 if i==0 else 0,'glide':0,'qi':2,'dot':False,'tri':False,'pitch':i==1,'shuffle':False,'roll':False,'freeze':False,'combo':False,'pair':3,'pvL':1,'pvR':2,'flash':[0]*13,'held':[False]*13}
    return {'p': i!=3, 'r': i==0, 'arm': 1 if i==1 else 0, 'thr': i==2, 'env': i==3, 'envLvl':0.5, 'micro': False, 'stut': False, 'grec': False, 'gplay': i==2, 'gq': True, 'gn': 3 if i==2 else 0,
      'glenT': 96, 'glen': 2000, 'div': 1, 'hl': 1, 'hrr': 0.5 if i==0 else 1, 'ls': 0, 'le': 4 if i==0 else 8, 'ph': 1.2, 'tape': 0.3, 'vo': 0.2,
      'params': [0.8,1,1,1,-0.5,0.5,0,0.1,0.05,-40,0.303,0.667], 'flash':[0]*12, 'armed': i!=2, 'pressure': 2, 'seq': i<2, 'seqStep': 'RESONANCE', 'seqI': 0, 'seqN': 2, 'seqPending': i==1,
      'home':[0, 4 if i==0 else 8], 'loopBars': 2 if i==0 else 0, 'homeBars': 2 if i==0 else 0, 'phase':[1.2+i*0.3, 1.5], 'rate':[1, 0.5], 'eloop':[0, 4 if i==0 else 8], 'queued':'', 'ckQueued':'', 'ck': ck}
def ov():
    vals = [int(65535 * abs(math.sin(k / 40)) * (0.3 + 0.7 * ((k // 300) % 2))) for k in range(2048)]
    return base64.b64encode(struct.pack('<4096H', *(vals + vals[::-1]))).decode()
def status(mode):
    return {'bpm':109,'ppq':133.2,'playing':True,'quant':True,'tick':3196,'mon':True,'in':0.2,'out':0.1,'mode':mode,'grid':True,'dlyPage':False,
      'voices':[voice(i, mode) for i in range(4)], 'pg':[(-1 if c==3 else (0.6 if c==12 else 0)) for c in range(64)], 'pgf':[(0.8 if c==20 else 0) for c in range(64)],
      'cells':[['RESONANCE → 0.75X','A','B']]*64, 'ov':[ov(), ov(), '', ov()],
      'dly': {'div':[8,3],'fb':[0.4,0.6],'link':True,'flt':0.2,'sends':[0.3,0,0.5,0],'glide':False,'cur':4,'pend':[-1,5],'pendSnap':-1,'free':False,'ft':[0.25,0.01],'fbHeld':[False,False],
              'snaps':[i in (0,4) for i in range(20)],'snapHeld':-1,'flashStore':-1,'grec':False,'gplay':True,'gn':1,
              'o':{'sp':7,'raw':7,'flip':False,'mul':2,'lock':False,'slew':0.1,'notes':[i in (0,4,7) for i in range(12)],'learn':False,'map':21}}}
async def main():
  async with async_playwright() as p:
    b = await p.chromium.launch(executable_path='/usr/bin/google-chrome'); pg = await b.new_page(viewport={'width':1320,'height':900}); errs=[]
    pg.on('pageerror', lambda e: errs.append(str(e))); pg.on('console', lambda m: errs.append(m.text) if m.type=='error' else None)
    await pg.add_init_script(mock)
    await pg.goto('file:///home/claude/barometer-xl-plugin/Source/ui/index.html'); await pg.wait_for_timeout(400)
    out = {}
    for mode, name in [(0,'tape'),(1,'stoch'),(2,'clock')]:
        await pg.evaluate("s=>window._st(s)", status(mode)); await pg.wait_for_timeout(250)
        await pg.screenshot(path=f'ui_{name}.png')
    # actions → commands
    await pg.evaluate("__JUCE__.backend.sent.length=0")
    await pg.evaluate("s=>window._st(s)", status(0)); await pg.wait_for_timeout(100)
    await pg.click('#b0-play'); await pg.keyboard.press('R'); await pg.click('#rk-7')
    await pg.click('#mode-btn'); await pg.click('#quant-btn')
    sl = await pg.query_selector('#s0-filter'); await sl.evaluate("e=>{e.value=0.5; e.dispatchEvent(new Event('input'))}")
    await pg.click('#dly-btn'); await pg.wait_for_timeout(150); await pg.click('#dk-1-5'); await pg.click('#otk-2'); await pg.click('#olock')
    await pg.wait_for_timeout(150); await pg.screenshot(path='ui_delay.png')
    sent = await pg.evaluate("__JUCE__.backend.sent")
    names = await pg.evaluate("Object.fromEntries(Object.entries(CMD).map(([k,v])=>[v,k]))")
    print('commands:', [(names[str(c['t'])], c['v'], round(c['a'],3), c['b']) for c in sent])
    print('errors:', errs or 'none'); await b.close()
asyncio.run(main())
