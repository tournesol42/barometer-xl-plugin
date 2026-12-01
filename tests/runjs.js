// JS reference: worklet TapeProcessor with Math.random replaced by the same xorshift64* as the C++ Rng
global.sampleRate=48000;let T;global.AudioWorkletProcessor=class{constructor(){this.port={postMessage(){},onmessage:null};}};global.registerProcessor=(n,c)=>{if(n==='tape-processor')T=c;};
let s=0x9E3779B97F4A7C15n;const M64=(1n<<64n)-1n;
Math.random=()=>{s^=s>>12n;s^=(s<<25n)&M64;s^=s>>27n;const r=((s*2685821657736338717n)&M64)>>11n;return Number(r)/9007199254740992;};
require('../../tests/worklet.js');s=0x9E3779B97F4A7C15n;
const p=new T(),sr=48000,B=128,fs=require('fs');
const sc=fs.readFileSync(__dirname+'/scenario.txt','utf8').split('\n').filter(l=>l&&l[0]!=='#').map(l=>l.trim().split(/\s+/));
const inp=t=>0.3*Math.sin(2*Math.PI*220*t)+0.2*Math.sin(2*Math.PI*1330*t+Math.sin(t*3))*(0.5+0.5*Math.sin(t*1.7))+(t%1.3<0.02?0.6:0);
function cmd(c){const a=c.slice(2).map(Number),k=c[1];
 if(k==='loop')p.onMsg({t:'p',k:'loop',s:a[0],e:a[1]});
 else if(k==='p')p.onMsg({t:'p',k:c[2],v:Number(c[3])});
 else if(k==='rate')p.onMsg({t:'rate',h:-1,v:[a[0],a[1]]});
 else if(k==='jump')p.onMsg({t:'jump',h:-1,pos:[a[0],a[1]]});
 else if(k==='pitch')p.onMsg({t:'pitch',v:[a[0],a[1]],glide:a[2]});
 else if(k==='stut')p.onMsg(a[0]?{t:'stut',on:true,exact:!!a[1],resume:!!a[2],size:a[3],hop:a[4],jit:a[5],dur:a[6],shape:['hold','in','out'][a[7]]}:{t:'stut',on:false});
 else if(k==='grain')p.onMsg(a[0]?{t:'grain',on:true,density:a[1],size:a[2],spray:a[3],rev:a[4],width:a[5],detune:a[6],rates:[1,2],mode:a[7]?'shards':'grain',sieve:a[7]?[0.1,0.9]:null}:{t:'grain',on:false});
 else if(k==='res')p.onMsg(a[0]?{t:'res',on:true,drift:a[1],jitter:a[2],dark:a[3]}:{t:'res',on:false});
 else if(k==='ghost')p.onMsg(a[0]?{t:'ghost',on:true,amt:a[1]}:{t:'ghost',on:false});
 else if(k==='micro')p.onMsg({t:'micro',on:!!a[0],anchor:0.5});
 else if(k==='stutenv')p.onMsg({t:'stutEnv',dir:a[0],ratio:a[1],time:a[2]});
 else if(k==='stutenv_rel')p.onMsg({t:'stutEnv',release:true});
}
const end=Number(sc.find(c=>c[1]==='end')[0]);const N=Math.round(end*sr/B);const out=new Float32Array(N*B*2);let ci=0,t=0;
for(let b=0;b<N;b++){while(ci<sc.length&&sc[ci][1]!=='end'&&Math.round(Number(sc[ci][0])*sr/B)<=b)cmd(sc[ci++]);
 const iL=new Float32Array(B),iR=new Float32Array(B);for(let k=0;k<B;k++){const v=inp((t+k)/sr);iL[k]=v;iR[k]=v*0.8;}t+=B;
 const oL=new Float32Array(B),oR=new Float32Array(B);p.process([[iL,iR]],[[oL,oR]]);for(let k=0;k<B;k++){out[(b*B+k)*2]=oL[k];out[(b*B+k)*2+1]=oR[k];}}
fs.writeFileSync(__dirname+'/out_js.f32',Buffer.from(out.buffer));console.log('js done',N*B);
