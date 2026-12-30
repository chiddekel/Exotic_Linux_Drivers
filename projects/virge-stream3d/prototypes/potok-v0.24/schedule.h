/* Host only. Shortest-path DAG with last (opcode,source) retained.
 * The preceding D -> accumulator copy leaves R_SRC=D, R_CMD=0xcc. */
typedef struct { unsigned char cmd,src,prev; uint16_t from; } Label;
static Label labels[N][12];
static unsigned opkey(unsigned token)
{ return 4*small[token/4]+token%4; }
static unsigned score(Label l,int prefer_cmd)
{
 /* 32 dominates any secondary cost on a nine-step path. */
 return prefer_cmd?32*l.cmd+l.src:32*(l.cmd+l.src)+l.cmd;
}
static void schedule(int prefer_cmd,const char *name)
{
 unsigned h,v,w,j,k,last,t,best,baseline=0,worse=0,gains=0,constant=0;
 Stats s={0};FILE *out=fopen(name,"wb");assert(out);
 memset(labels,255,sizeof labels);
 for(h=0;h<N;h++){
  v=queue[h];
  for(t=0;t<12;t++){
   k=opkey(t);w=(lo[k]&~v)|(hi[k]&v);
   if(depth[w]!=depth[v]+1)continue;
   for(last=0;last<(v==D?1u:12u);last++){
    Label cost=v==D?(Label){0,0,255,0}:labels[v][last];
    if(cost.cmd==255)continue;
    cost.cmd+=v==D||last/4!=t/4;
    cost.src+=(v==D?3:last%4)!=t%4;
    cost.prev=last;cost.from=v;
    if(score(cost,prefer_cmd)<score(labels[w][t],prefer_cmd))labels[w][t]=cost;
   }
  }
 }
 for(v=0;v<N;v++){
  Plan p={0},old=decode(v);unsigned char packed[5]={0};
  unsigned before=0,after=0,prev=4*0xcc+3;
  for(j=0;j<old.n;j++){
   k=old.op[j];before+=(k/4!=prev/4)+(k%4!=prev%4);prev=k;
  }
  baseline+=before;
  best=0;
  for(t=1;t<12;t++)if(score(labels[v][t],prefer_cmd)<score(labels[v][best],prefer_cmd))best=t;
  w=v;p.n=depth[v];assert(p.n<=9);
  if(p.n){
   Label l=labels[v][best];assert(l.cmd!=255);
   constant+=l.cmd==1;after=l.cmd+l.src;
   gains+=after<before;worse+=after>before;
  }
  /* A last token does not determine the predecessor state. */
  for(j=p.n;j;j--){
   Label l=labels[w][best];
   p.op[j-1]=opkey(best);packed[(j-1)/2]|=(best+1)<<(4*((j-1)%2));
   w=l.from;best=l.prev;
  }
  assert(w==D);check(v,&p,&s);
  if(p.n&&p.op[0]%4==3)s.src--;
  if(fwrite(packed,1,5,out)!=5)exit(EXIT_FAILURE);
 }
 if(fclose(out))exit(EXIT_FAILURE);
 printf("%s passes=%u cmd=%u src=%u setupD_baseline=%u total=%u better=%u worse=%u single_code=%u\n",
 name,s.passes,s.cmd,s.src,baseline,s.cmd+s.src,gains,worse,constant);
 if(!prefer_cmd)assert(!worse);
}
