// ทดสอบกับรอม K03-H01 จริง : ชื่อไทยจาก &#NNN; · stride (EOT/IAT/Fuel Cut/Ign Cut) · ธง · ป้ายหัวตาราง
const fs=require("fs"),vm=require("vm");
const ctx={console,TextDecoder,Uint8Array,DataView,Math,Set,Map,JSON,toast:()=>{},localStorage:{getItem(){return null},setItem(){}},indexedDB:null,document:{getElementById:()=>null,body:{classList:{toggle(){}}},querySelector:()=>null},obtn:()=>"",ROM:{slots:[],fslot:1,SIZE:65536},S:{page:"tune"},setTimeout,clearTimeout,romSave(){},confirmBox:async()=>true};
vm.createContext(ctx);
vm.runInContext(["02f-xdf.js","02g-tune.js"].map(f=>fs.readFileSync(__dirname+"/../../mobile/src/js/"+f,"utf8")).join("\n")+"\nthis.T=TUNE;this.TI_=()=>TI;this.fn={tuneLoadBin,tuneLoadXdf,tCell,tVal,tFlagOn};",ctx);
ctx.tuneEd=ctx.tuneTop=ctx.tuneList=ctx.tMsg=ctx.tuneAll=()=>{};
let fails=0;const ok=(c,m)=>{console.log((c?"ok   ":"FAIL ")+m);if(!c)fails++};
ctx.fn.tuneLoadBin(new Uint8Array(fs.readFileSync(__dirname+"/k03.bin")),"k03.bin");
ctx.fn.tuneLoadXdf(new Uint8Array(fs.readFileSync(__dirname+"/k03_orig.xdf")),"k03.xdf");
const it=ctx.TI_(),by=s=>it.find(t=>t.title.indexOf(s)>=0),v=(t,k)=>ctx.fn.tVal(ctx.fn.tCell(t,k)),off=(t,k)=>ctx.fn.tCell(t,k).off;
ok(/^TPS \(ตาราง/.test(it[0].title),"ชื่อไทยถอดจาก &#NNN; ถูก");
const eot=by("EOT"),iat=by("IAT"),fc=by("Fuel Cut"),ic=by("Ignition Cut");
ok(off(eot,"z,0,9")===0x233C+18&&off(eot,"x,9")===0x233B+18,"EOT: ข้อมูลเว้น 2 ไบต์");
ok(off(iat,"z,0,9")===0x2351+18,"IAT: ข้อมูลเว้น 2 ไบต์");
ok(off(fc,"z,0,1")===0xAC9D&&Math.round(v(fc,"z,0,0"))===9600&&Math.round(v(fc,"z,0,1"))===9800,"Fuel Cut 9600/9800");
ok(off(ic,"z,0,1")===0x968C&&Math.round(v(ic,"z,0,0"))===11800&&Math.round(v(ic,"z,0,1"))===11600,"Ign Cut 11800/11600");
const lim=by("ลิมิตร รอบ");ok(!lim.x,"แกนที่ชี้ไบต์เดียวกับข้อมูลถูกตัดทิ้ง");
const f=it.find(t=>t.kind==="flag"&&/ล็อคกันดูด/.test(t.title));ok(ctx.fn.tFlagOn(f,f.addr)===true,"ธง 16 บิต LSB อ่านถูก");
console.log(fails?"FAILED":"ALL PASS");process.exit(fails?1:0);
