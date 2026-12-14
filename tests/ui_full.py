# The converted interface in a headless browser with a fake plugin backend: builds, takes plugin status, sends commands.
import asyncio, json, math, base64, struct, sys
from playwright.async_api import async_playwright
mock = """window.__JUCE__={backend:{sent:[],emitEvent(n,o){this.sent.push(o)},addEventListener(n,f){window._st=f}}};"""
ON = [True, True, True, True]
def voice(i, mode):
    ck = {'nv':2,'half':1 if i==0 else 0,'glide':0,'qi':2,'dot':False,'tri':False,'pitch':i==1,'shuffle':False,'roll':False,'freeze':False,'combo':False,'pair':3,'pvL':1,'pvR':2,'flash':[0]*13,'held':[False]*13}
    return {'p': i!=3, 'r': i==0, 'arm': 1 if i==1 else 0, 'thr': i==2, 'env': i==3, 'envLvl':0.5, 'micro': False, 'stut': False, 'grec': False, 'gplay': i==2, 'gq': True, 'gn': 3 if i==2 else 0,
      'glenT': 96, 'glen': 2000, 'div': 1, 'hl': 1, 'hrr': 0.5 if i==0 else 1, 'ls': 0, 'le': 4 if i==0 else 8, 'ph': 1.2, 'tape': 0.3, 'vo': 0.2,
      'params': [0.8,1,1,1,-0.5,0.5,0,0.1,0.05,-40,0.303,0.667], 'flash':[0]*12, 'armed': i!=2, 'pressure': 2, 'seq': i<2, 'seqStep': 'RESONANCE', 'seqI': 0, 'seqN': 2, 'seqPending': i==1,
      'home':[0, 4 if i==0 else 8], 'loopBars': 2 if i==0 else 0, 'homeBars': 2 if i==0 else 0, 'phase':[1.2+i*0.3, 1.5], 'rate':[1, 0.5], 'eloop':[0, 4 if i==0 else 8], 'queued':'', 'ckQueued':'', 'ck': ck, 'trig':[i==0, i % 3, i, -1], 'on': ON[i], 'beat': 0.5, 'oct': [0, 1, -2, 0][i], 'exT': 6 if i == 0 else 0, 'exC': 0, 'pan': [0, 0.3, -1, 0][i], 'dub': False, 'qgrid': 0.25}
def ov():
    vals = [int(65535 * abs(math.sin(k / 40)) * (0.3 + 0.7 * ((k // 300) % 2))) for k in range(2048)]
    return base64.b64encode(struct.pack('<4096H', *(vals + vals[::-1]))).decode()
def status(mode):
    return {'bpm':109,'ppq':133.2,'playing':True,'quant':True,'tick':3196,'mon':True,'in':0.2,'out':0.1,'mode':mode,'grid':True,'dlyPage':False,
      'voices':[voice(i, mode) for i in range(4)], 'pg':[(-1 if c==3 else (0.6 if c==12 else 0)) for c in range(64)], 'pgf':[(0.8 if c==20 else 0) for c in range(64)],
      'cells':[['RESONANCE → 0.75X','A','B']]*64, 'ov':[ov(), ov(), '', ov()],
      'dtrig':[True,2,4,0], 'midiIns':['IAC Driver Bus 1','Arturia KeyStep'], 'trigIn':'IAC Driver Bus 1',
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
    await pg.click('#dseq'); await pg.click('#dsdir'); await pg.click('#dsch')
    await pg.evaluate("__JUCE__.backend.sent.push({t:-1})")
    await pg.click('#dly-btn'); await pg.wait_for_timeout(150)
    await pg.click('#seq1'); await pg.click('#sdir1'); await pg.click('#sch1', modifiers=['Shift'])
    await pg.select_option('#trig-in', 'Arturia KeyStep')
    ui = await pg.evaluate("[...['seq0','sdir0','sch0','seq1','sdir1','sch1','dseq','dsdir','dsch']].map(i=>{const e=document.getElementById(i);return i+'='+(e?e.textContent+(e.classList.contains('on')?'*':''):'MISSING')}).join(' ')+' | in='+document.getElementById('trig-in').value+' opts='+[...document.getElementById('trig-in').options].map(o=>o.text).join('/')")
    print('seq ui:', ui)
    await pg.screenshot(path='ui_seq.png')
    await pg.click('#dly-btn'); await pg.wait_for_timeout(150); await pg.screenshot(path='ui_seq_delay.png')
    sent = await pg.evaluate("__JUCE__.backend.sent")
    names = await pg.evaluate("Object.fromEntries(Object.entries(CMD).map(([k,v])=>[v,k]))")
    # LANES: only lane 1 on → lanes 2-4 hidden, window shrinks
    if await pg.evaluate("document.getElementById('dly-btn').classList.contains('on')"): await pg.click('#dly-btn')
    ON[1] = ON[2] = ON[3] = False
    await pg.evaluate("s=>window._st(s)", status(0)); await pg.wait_for_timeout(300)
    hid = await pg.evaluate("[0,1,2,3].map(v=>getComputedStyle(document.getElementById('lane'+v)).display).join(',')+' sel='+SEL+' pills='+[0,1,2,3].map(v=>document.getElementById('lane-on'+v).classList.contains('on')?1:0).join('')")
    sizes = await pg.evaluate("__JUCE__.backend.sent.filter(c=>'h' in c).map(c=>c.h)")
    print('lanes:', hid, 'sizes:', sizes)
    await pg.set_viewport_size({'width':1320,'height': sizes[-1]}); await pg.wait_for_timeout(200)
    await pg.screenshot(path='ui_one_lane.png')
    await pg.click('#lane-on2'); await pg.click('#lane-on0');   # 2nd: last lane on → ignored await pg.wait_for_timeout(100)
    sent2 = await pg.evaluate("__JUCE__.backend.sent.filter(c=>c.t!==undefined).slice(-2)")
    print('lane clicks:', [(names[str(c['t'])], c['v'], c['a']) for c in sent2])
    # Shift+drag in CLOCK → C_SETLOOP_SNAP
    await pg.evaluate("S.mode='clock'; setLoop(V[0], 1.02, 2.2)")
    await pg.keyboard.down('Shift'); await pg.evaluate("setLoop(V[0], 1.02, 2.2)"); await pg.evaluate("setLoop(V[0], 1.2, 2.2)"); await pg.keyboard.up('Shift')
    sent3 = await pg.evaluate("__JUCE__.backend.sent.filter(c=>c.t!==undefined).slice(-3)")
    print('loop:', [(names[str(c['t'])], c['v'], c['a'], c['b']) for c in sent3])
    await pg.keyboard.down('Shift'); await pg.wait_for_timeout(50)
    bl = await pg.evaluate("(()=>{const o=document.getElementById('bl0');return o?getComputedStyle(o).display+' '+o.style.width:'none'})()")
    await pg.screenshot(path='ui_beatlines.png'); await pg.keyboard.up('Shift')
    await pg.click('#oct0'); await pg.click('#oct0', modifiers=['Shift'])
    sent4 = await pg.evaluate("__JUCE__.backend.sent.filter(c=>c.t!==undefined).slice(-2)")
    octs = await pg.evaluate("[0,1,2,3].map(v=>{const e=document.getElementById('oct'+v);return e?e.textContent:'-'}).join(',')")
    await pg.evaluate("S.mode='tape'; applyMode && applyMode()")
    await pg.evaluate("__JUCE__.backend.sent.push({t:-1})")
    await pg.click('#key-4', modifiers=['Shift']); await pg.click('#key-5')
    sent5 = await pg.evaluate("(()=>{const a=__JUCE__.backend.sent; const i=a.map(c=>c.t).lastIndexOf(-1); return a.slice(i+1).filter(c=>c.t!==undefined)})()")
    exk = await pg.evaluate("[...document.querySelectorAll('#keys .key')].map(k=>k.classList.contains('ex')?1:0).join('')")
    await pg.screenshot(path='ui_ex.png')
    # PAN fader + Shift+drag loop move (TAPE)
    pan = await pg.evaluate("[0,1].map(v=>{const l=document.getElementById('s'+v+'-panL'), r=document.getElementById('s'+v+'-panR'); return l.closest('.srow').querySelector('label').textContent+':'+l.value+':'+document.getElementById('o'+v+'-panL').textContent+' R-row '+getComputedStyle(r.closest('.srow')).display}).join(' | ')")
    await pg.evaluate("(()=>{const l=document.getElementById('s0-panL'); l.value=-0.4; l.dispatchEvent(new Event('input'))})()")
    await pg.evaluate("__JUCE__.backend.sent.push({t:-1})")
    await pg.evaluate("S.mode='tape'; V[0].params.loopS=2; V[0].params.loopE=4; V[0].loop=[2,4]")
    await pg.wait_for_timeout(200)
    box = await pg.evaluate("(()=>{const r=document.getElementById('w0').getBoundingClientRect(); return [r.left,r.top,r.width,r.height,V[0].view]})()")
    x0 = box[0] + box[2] * 3 / box[4]; y0 = box[1] + box[3] / 2      # 3 s: inside the 2–4 s loop
    await pg.keyboard.down('Shift'); await pg.mouse.move(x0, y0); await pg.mouse.down(); await pg.mouse.move(x0 - box[2] * 0.5 / box[4], y0, steps=4); await pg.mouse.up(); await pg.keyboard.up('Shift')
    sent6 = await pg.evaluate("(()=>{const a=__JUCE__.backend.sent; const i=a.map(c=>c.t).lastIndexOf(-1); return a.slice(i+1).filter(c=>c.t!==undefined)})()")
    mv = [(names[str(c['t'])], c['v'], round(c['a'],3), round(c['b'],3)) for c in sent6]
    print('pan:', pan, '| pan move sent:', [c for c in await pg.evaluate("__JUCE__.backend.sent.filter(c=>c.t!==undefined).map(c=>c.t)")][-8:])
    print('shift-move:', mv[:2], '...', mv[-1:] if mv else '', 'count', len(mv))
    print('ex keys:', exk, '| shift-click / click:', [(names[str(c['t'])], c['v'], c['a'], c['b']) for c in sent5])
    print('beatlines:', bl, '| oct pills:', octs, '| oct clicks:', [(names[str(c['t'])], c['v'], c['a']) for c in sent4])
    print('commands:', [('trigIn', c['name']) if 'name' in c else ('size', c['h']) if 'h' in c else ('---',) if c.get('t') == -1 else (names[str(c['t'])], c['v'], round(c['a'],3), c['b']) for c in sent])
    print('errors:', errs or 'none'); await b.close()
asyncio.run(main())
