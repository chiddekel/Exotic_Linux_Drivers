// Offline only. Node 24, no dependencies.
import assert from 'node:assert/strict';
import {writeFileSync} from 'node:fs';
const A=0xf0f0,B=0xcccc,X=A^B,D=0xaaaa,P=0xff00;
const sources=[A,B,X,D], N=65536;
const ops=Array.from({length:256},(_,i)=>i);
const alphabet=[1,4,5,6,9,10];
const library=alphabet.flatMap(h=>alphabet.map(l=>16*h+l));
const small=[0x16,0x61,0x66];
// For each bit, precompute output for accumulator zero and one.
const zero=new Uint16Array(1024), one=new Uint16Array(1024);
for(const op of ops) sources.forEach((s,j)=>{
 for(let bit=0;bit<16;bit++){
  const index=((P>>bit&1)<<2)|((s>>bit&1)<<1);
  zero[4*op+j]|=(op>>index&1)<<bit;
  one[4*op+j]|=(op>>(index+1)&1)<<bit;
 }
});
const q=new Uint16Array(N),dist=new Int32Array(N),parent=new Uint16Array(N),step=new Uint16Array(N);
function bfs(codes:number[],limit=N,mask=15){
 const actions=codes.flatMap(c=>[0,1,2,3].filter(j=>mask>>j&1).map(j=>4*c+j));
 dist.fill(-1);dist[D]=0;q[0]=D;
 let tail=1;
 for(let h=0;h<tail;h++){
  const acc=q[h],depth=dist[acc]+1;
  if(depth>limit)break;
  for(let i=0;i<actions.length;i++){
   const k=actions[i],out=(zero[k]&~acc)|(one[k]&acc);
   if(dist[out]>=0)continue;
   dist[out]=depth;parent[out]=acc;step[out]=k;q[tail++]=out;
   if(tail===N)return tail;
  }
 }
 return tail;
}
function plan(target:number){
 const result:number[]=[];
 for(let v=target;v!==D;v=parent[v])result.push(step[v]);
 return result.reverse();
}
// Independent scalar replay: no symbolic masks or transition tables.
function verify(target:number,program:number[]){
 for(let i=0;i<16;i++){
  const p=i>>3,a=i>>2&1,b=i>>1&1,d=i&1;
  let acc=d;
  for(const k of program){
   const s=[a,b,a^b,d][k&3];
   acc=(k>>2)>>((p<<2)|(s<<1)|acc)&1;
  }
  assert.equal(acc,target>>i&1);
 }
}
function report(codes:number[],filename=''){
 assert.equal(bfs(codes),N);
 const hist:number[]=[];let passes=0,cmd=0,src=0,needsX=0,needsD=0,both=0;
 const data=Buffer.alloc(N*5);
 for(let v=0;v<N;v++){
  const program=plan(v);verify(v,program);
  const n=program.length;hist[n]=(hist[n]??0)+1;passes+=n;
  let last=-1,x=false,d=false;
  program.forEach((k,i)=>{
   cmd+=Number((k>>2)!==(last>>2));src+=Number(last<0||(k&3)!==(last&3));
   x||=(k&3)===2;d||=(k&3)===3;last=k;
   if(filename){
    const token=1+4*codes.indexOf(k>>2)+(k&3);
    assert(token<16&&i<10);data[5*v+(i>>1)]|=token<<(4*(i&1));
   }
  });
  needsX+=+x;needsD+=+d;both+=+(x&&d);
 }
 if(filename)writeFileSync(filename,data);
 console.log(JSON.stringify({codes:codes.length===256?'all':codes.map(x=>x.toString(16)),hist,passes,cmd,src,needsX,needsD,both,mean:passes/N,meanWrites:(passes+cmd+src)/N}));
}
let best=0,pairs=0;
for(const a of ops)for(let b=a+1;b<256;b++){
 best=Math.max(best,bfs([a,b]));pairs++;
}
console.log({pairs,best});assert(best<N);
for(const mask of [3,7,11,15])console.log({mask,reachable:bfs(ops,N,mask)});
report(small,'plans.bin');report(ops);report(library);
let reduced=ops;
for(const code of ops){
 const trial=reduced.filter(c=>c!==code);
 if(bfs(trial,4)===N)reduced=trial;
}
assert.equal(bfs(reduced,4),N);
for(const c of reduced)assert(bfs(reduced.filter(x=>x!==c),4)<N);
report(reduced);
// Alternate shortest witnesses. Favor a single destination, then no X.
bfs(small);
const optimal=dist.slice(), chosen=Array.from({length:N},(_,v)=>plan(v));
for(const mask of [11,7,3]){
 bfs(small,N,mask);
 for(let v=0;v<N;v++)if(dist[v]===optimal[v])chosen[v]=plan(v);
}
let xCount=0,dCount=0,bothCount=0,commands=0,sourceWrites=0;
chosen.forEach((program,v)=>{
 verify(v,program);
 const x=program.some(k=>(k&3)===2),d=program.some(k=>(k&3)===3);
 xCount+=+x;dCount+=+d;bothCount+=+(x&&d);
 program.forEach((k,i)=>{
  commands+=Number(!i||(k>>2)!==(program[i-1]>>2));
  sourceWrites+=Number(!i||(k&3)!==(program[i-1]&3));
 });
});
console.log({xCount,dCount,bothCount,commands,sourceWrites});
