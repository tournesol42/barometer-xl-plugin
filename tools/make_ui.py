#!/usr/bin/env python3
"""Barometer XL — build the plugin's interface (Source/ui/index.html) from the browser version.

The browser file stays the source of the look and the drawing code. This script:
  * removes the audio engine (worklet script), the start overlay, audio-input / MIDI-clock / click / grid-connect controls;
  * keeps every build / draw function (lanes, reels, waveforms, playground, CLOCK keys, delay panel);
  * blocks the browser's own timers (gesture + stochastic loops) — the plugin runs those;
  * appends bridge.js: plugin status → the page's state objects (V, S, PG, S.dly) 30× a second, and every
    action function → a command to the plugin.

Usage: python3 tools/make_ui.py /path/to/barometer-xl.html
"""
import re, sys, pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
src = pathlib.Path(sys.argv[1]).read_text()

def cut(s, start, end, repl=''):
    i = s.index(start); j = s.index(end, i) + len(end)
    return s[:i] + repl + s[j:]

def rep(s, old, new, count=1):
    assert s.count(old) >= 1, 'not found: ' + old[:80]
    return s.replace(old, new) if count == 0 else s.replace(old, new, count)

s = src
# 1. engine worklet + start overlay
s = cut(s, '<!-- ═══════════ AUDIO WORKLET (tape engine) ═══════════ -->', '</script>\n')
s = cut(s, '<div id="overlay">', '</div>\n</div>\n')
# 2. top bar: no MIDI-clock select / click, no input select, no grid CONNECT (the plugin does these)
s = cut(s, '<select class="inp" id="midi-select"', '</select>')
s = cut(s, '<div class="mon"><button class="pill" id="click-btn"', '</div>')
s = cut(s, '<select class="inp" id="input-select"', '</select>')
s = cut(s, '<button class="pill" id="grid-btn"', '</button>')
s = rep(s, '<div class="tile"><div class="cap">CLOCK</div>', '<div class="tile"><div class="cap">ABLETON</div>')
# 3. the browser's timers must not run (the plugin's controller owns gestures, stochastic steps, clock)
s = rep(s, '<script>\n// ═══════════════════════════════════════════', '<script>\nwindow.__realSetInterval = window.setInterval; window.setInterval = () => 0;\n// ═══════════════════════════════════════════')
# 3b. buildGlobal: drop the listeners of the removed controls (they would throw and stop the page building itself)
s = rep(s, "  document.getElementById('grid-btn').addEventListener('click', async () => { const err = await connectGrid(); if (err) alert(err); });\n", '')
s = cut(s, "  document.getElementById('click-btn').addEventListener('click',", "\n")
s = cut(s, "  document.getElementById('click-lvl').addEventListener('input',", "\n")
s = cut(s, "  document.getElementById('midi-select').addEventListener('change',", "\n")
s = cut(s, "  document.getElementById('input-select').addEventListener('change', async e => {", "  });\n")
# 4. the START handler (audio, MIDI, grid) is not used
s = cut(s, "document.getElementById('start').addEventListener('click', async () => {", '});\n')
# 5. bridge
bridge = (ROOT / 'tools' / 'bridge.js').read_text()
# command numbers straight from the C++ enum, so the page and the plugin can never disagree
h = (ROOT / 'Source' / 'PluginProcessor.h').read_text()
body = h[h.index('enum CmdType {') + len('enum CmdType {'): h.index('};', h.index('enum CmdType {'))]
body = re.sub(r'//[^\n]*', '', body); body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
names = [x.strip().split('=')[0].strip() for x in body.split(',') if x.strip()]
enum = '{ ' + ', '.join(f'{n}: {i + 1}' for i, n in enumerate(names)) + ' }'
bridge = bridge.replace('/*CMD_ENUM*/{}', enum)
s = rep(s, '</script>\n</body>', '</script>\n<script>\n' + bridge + '\n</script>\n</body>')
# 6. pure ASCII: every non-ASCII character escaped for its context (HTML entity / CSS escape / JS \\u escape),
#    so the page shows the same whatever encoding a host's web view assumes
def ascii_safe(t):
    out, i, ctx = [], 0, 'html'
    low = t.lower()
    while i < len(t):
        if ctx == 'html' and low.startswith('<script', i): ctx = 'js'
        elif ctx == 'html' and low.startswith('<style', i): ctx = 'css'
        elif ctx == 'js' and low.startswith('</script', i): ctx = 'html'
        elif ctx == 'css' and low.startswith('</style', i): ctx = 'html'
        ch = t[i]; o = ord(ch)
        if o < 128: out.append(ch)
        elif ctx == 'js':
            if o > 0xFFFF: o -= 0x10000; out.append('\\u%04x\\u%04x' % (0xD800 + (o >> 10), 0xDC00 + (o & 0x3FF)))
            else: out.append('\\u%04x' % o)
        elif ctx == 'css': out.append('\\%06x' % o)
        else: out.append('&#x%x;' % o)
        i += 1
    return ''.join(out)
s = ascii_safe(s)
out = ROOT / 'Source' / 'ui' / 'index.html'
out.write_text(s)
print('wrote', out, len(s), 'bytes')
