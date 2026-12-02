import asyncio, json
from playwright.async_api import async_playwright
mock = """window.__JUCE__={backend:{sent:[],emitEvent(n,o){this.sent.push(o)},addEventListener(n,f){window._st=f}}};"""
async def main():
  async with async_playwright() as p:
    b = await p.chromium.launch(executable_path='/usr/bin/google-chrome'); pg = await b.new_page(viewport={'width':1300,'height':900}); errs=[]
    pg.on('pageerror', lambda e: errs.append(str(e))); await pg.add_init_script(mock)
    await pg.goto('file:///home/claude/barometer-xl-plugin/Source/ui/index.html')
    v = lambda i: {'p': i==0, 'r': i==0, 'arm': 1 if i==1 else 0, 'thr': i==2, 'env': i==3, 'envLvl':0, 'micro': i==0, 'stut': False, 'grec': False, 'gplay': i==2, 'gq': True, 'gn': 3 if i==2 else 0, 'glenT': 96, 'glen': 2000, 'div': 1,
      'ck': {'nv':2,'half':1 if i==0 else 0,'glide':0,'qi':3,'dot':False,'tri':i==1,'pitch':i==0,'shuffle':False,'roll':False,'freeze':False,'combo':False,'pair':3,'pvL':1,'pvR':2,'flash':[0]*13,'held':[i==2]+[False]*12}, 'armed': i!=2, 'pressure': 2, 'seq': i<2, 'seqStep': 'RESONANCE' if i==0 else '', 'hl': -1 if i==0 else 1, 'hrr': 0.5 if i==0 else 1, 'ls': 0, 'le': 2 if i==0 else 8, 'ph': 0.7, 'tape': 0.14, 'vo': 0.06, 'params': [0.8,1,1,1,-0.5,0.5,0,0.1,0.05,-40,0.303,0.667], 'flash': [0]*12}
    st = {'bpm':109,'ppq':133.2,'playing':True,'quant':True,'tick':0,'mon':True,'in':0.2,'out':0.1,'voices':[v(i) for i in range(4)], 'mode':0, 'dly': {'div':[8,3],'fb':[0.4,0.6],'link':True,'flt':0.2,'sends':[0.3,0,0.5,0],'glide':False,'cur':4,'pend':[-1,5],'free':False,'ft':[0.25,0.01],'fbHeld':[False,False],'snaps':[i in (0,4) for i in range(20)],'snapHeld':-1,'flashStore':-1,'grec':False,'gplay':True,'gn':1,'o':{'sp':7,'raw':7,'flip':False,'mul':2,'lock':False,'slew':0.1,'notes':[i in (0,4,7) for i in range(12)],'learn':False,'map':21}}, 'pg':[(-1 if c==3 else (0.6 if c==12 else 0)) for c in range(64)], 'pgf':[(0.8 if c==20 else 0) for c in range(64)], 'cells':[['RESONANCE → 0.75X','A','B']]*64}
    await pg.evaluate("s=>window._st(s)", st)
    await pg.click('#lane0 [data-k=sel]'); await pg.click('#lane0 [data-k=sel]')
    await pg.click('#otk3'); await pg.click('[data-n="7"]'); await pg.click('[data-d="5"][data-h="1"]')
    sent = await pg.evaluate("__JUCE__.backend.sent")
    await pg.evaluate("s=>window._st(s)", st)
    await pg.screenshot(path='page5.png', full_page=True)
    print(json.dumps(sent)); print('errors:', errs or 'none'); await b.close()
asyncio.run(main())
