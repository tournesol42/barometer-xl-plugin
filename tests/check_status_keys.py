# Every status field the bridge reads (s.X / x.X in the status handlers) must be sent by PluginEditor.cpp.
# The Playwright mock sends whatever we put in it, so it cannot catch a field the real plugin forgets.
import re, sys
js = open('tools/bridge.js').read(); cpp = open('Source/PluginEditor.cpp').read()
sent = set(re.findall(r'setProperty\("(\w+)"', cpp))
read = set()
for fn in ('onStatus', 'trigStatus', 'laneStatus', 'panStatus'):
    m = re.search(r'function ' + fn + r'\(s\) \{(.*?)\n\}', js, re.S)
    if not m: print('missing function', fn); sys.exit(1)
    read |= set(re.findall(r'\b(?:s|x|st|vs|d)\.(\w+)', m.group(1)))
ignore = {'forEach', 'length', 'map', 'filter', 'includes', 'join', 'push', 'indexOf'}
missing = sorted(k for k in read - ignore if k not in sent)
print('status fields read:', len(read - ignore), ' missing in the plugin:', missing or 'none')
sys.exit(1 if missing else 0)
