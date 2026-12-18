// dump every item value using the app engine: node dump.js bin xdf
const fs=require("fs"),vm=require("vm"),J=__dirname+"/../../mobile/src/js/";
const ctx={console,TextDecoder,Uint8Array,DataView,Math,Set,Map,JSON,toast:()=>{},localStorage:{getItem(){return null},setItem(){}},indexedDB:null,document:{getElementById:()=>null,body:{classList:{toggle(){}}},querySelector:()=>null},obtn:()=>"",ROM:{slots:[],fslot:1,SIZE:65536},S:{page:"tune"},setTimeout:()=>0,clearTimeout(){},romSave(){},confirmBox:async()=>true};
vm.createContext(ctx);
vm.runInContext(["02f-xdf.js","02g-tune.js"].map(f=>fs.readFileSync(J+f,"utf8")).join("\n")+"\nthis.X=XDF;this.T=TUNE;this.TI_=()=>TI;this.fn={tuneLoadBin,tuneLoadXdf,tCell,tVal,tFlagOn,tIn,tLabs,tOff};",ctx);
ctx.tuneEd=ctx.tuneTop=ctx.tuneList=ctx.tMsg=ctx.tuneAll=()=>{};
let msg="";ctx.tMsg=m=>{msg=m};
const [,,bin,xdf]=process.argv;
ctx.fn.tuneLoadXdf(new Uint8Array(fs.readFileSync(xdf)),"a.xdf");
ctx.fn.tuneLoadBin(new Uint8Array(fs.readFileSync(bin)),"a.bin");
const out={msg,adj:ctx.T.adj,items:[]};const F=ctx.fn;
const r=v=>v==null?null:Math.round(v*1e6)/1e6;
ctx.TI_().forEach(t=>{
  const o={title:t.title,kind:t.kind,addr:t.addr,in:F.tIn(t)};
  if(t.kind==="const")o.v=r(F.tVal({d:t,off:F.tOff(t,t.addr)})),o.s=ctx.X.fmt(t,F.tVal({d:t,off:F.tOff(t,t.addr)}));
  else if(t.kind==="flag")o.v=F.tFlagOn(t,F.tOff(t,t.addr));
  else{o.rows=t.rows;o.cols=t.cols;o.z=[];for(let i=0;i<t.rows;i++){const row=[];for(let j=0;j<t.cols;j++)row.push(r(F.tVal(F.tCell(t,"z,"+i+","+j))));o.z.push(row)}
    o.x=t.x?[...Array(t.cols).keys()].map(i=>r(F.tVal(F.tCell(t,"x,"+i)))):F.tLabs(t.xl);
    o.y=t.y?[...Array(t.rows).keys()].map(i=>r(F.tVal(F.tCell(t,"y,"+i)))):F.tLabs(t.yl);
    o.xhow=t.x?(t.x.how||"xdf"):"";o.yhow=t.y?(t.y.how||"xdf"):"";}
  out.items.push(o);
});
console.log(JSON.stringify(out));
