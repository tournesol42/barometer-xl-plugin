import numpy as np,sys
a=np.fromfile('out_js.f32',np.float32).reshape(-1,2);b=np.fromfile('out_cpp.f32',np.float32).reshape(-1,2)
sr=48000;segs=[l.split() for l in open('scenario.txt') if l.strip() and l[0]!='#']
times=sorted(set(float(s[0]) for s in segs))
for i in range(len(times)-1):
  s,e=int(times[i]*sr),int(times[i+1]*sr)
  if e<=s: continue
  d=np.abs(a[s:e]-b[s:e]).max(); r=np.sqrt((a[s:e]**2).mean())
  lab=' '.join(' '.join(x[1:]) for x in segs if float(x[0])==times[i])[:60]
  print(f'{times[i]:5.1f}-{times[i+1]:5.1f}s  rms {r:.3f}  maxdiff {d:.2e}  {lab}')
