global.sampleRate=48000;let D;global.AudioWorkletProcessor=class{constructor(){this.port={postMessage(){},onmessage:null};}};global.registerProcessor=(n,c)=>{if(n==='delay-processor')D=c;};
let s=0x9E3779B97F4A7C15n;const M64=(1n<<64n)-1n;
Math.random=()=>{s^=s>>12n;s^=(s<<25n)&M64;s^=s>>27n;return Number(((s*2685821657736338717n)&M64)>>11n)/9007199254740992;};
require(process.argv[2]);   // worklet.js (OT_TF built with the same seed as the C++ table)
const sr=48000,B=128,p=new D(),fs=require('fs');const N=Math.round(12*sr/B),out=new Float32Array(N*B*2);let t=0;
const inp=t=>(t%0.75<0.03?0.7*Math.sin(2*Math.PI*660*t):0)+0.1*Math.sin(2*Math.PI*110*t);
for(let b=0;b<N;b++){const T=b*B/sr;
 if(b===0){p.onMsg({t:'fb',v:[0.6,0.5]});p.onMsg({t:'time',sec:[0.3,0.45],glide:0});}
 if(b===Math.round(2*sr/B))p.onMsg({t:'time',sec:[0.2,0.6],glide:0});
 if(b===Math.round(3*sr/B))p.onMsg({t:'time',sec:[0.25,0.4],glide:0.3});
 if(b===Math.round(4*sr/B))p.onMsg({t:'filter',v:-0.5});
 if(b===Math.round(5*sr/B)){p.onMsg({t:'filter',v:0.4});}
 if(b===Math.round(6*sr/B)){p.onMsg({t:'filter',v:0});p.onMsg({t:'engine',otis:true});p.onMsg({t:'otis',len:[0.3,0.4],rate:[1,1],slew:0.1});}
 if(b===Math.round(7.5*sr/B))p.onMsg({t:'otis',rate:[1.4983,-0.75]});
 if(b===Math.round(9*sr/B))p.onMsg({t:'otis',len:[0.15,0.8]});
 if(b===Math.round(10.5*sr/B))p.onMsg({t:'engine',otis:false});
 const iL=new Float32Array(B),iR=new Float32Array(B);for(let k=0;k<B;k++){const v=inp((t+k)/sr);iL[k]=v;iR[k]=v*0.7;}t+=B;
 const oL=new Float32Array(B),oR=new Float32Array(B);p.process([[iL,iR]],[[oL,oR]]);for(let k=0;k<B;k++){out[(b*B+k)*2]=oL[k];out[(b*B+k)*2+1]=oR[k];}}
fs.writeFileSync('dly_js.f32',Buffer.from(out.buffer));
