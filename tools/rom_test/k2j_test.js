// ทดสอบกับ K2J-TH1 จริง : ตาราง 2 มิติที่ข้อมูลเว้นระยะ (แถวละ 34 ไบต์) · ขนาดตารางตาม mmedrowcount · เตือน XDF/BIN คนละขนาด
const fs=require("fs"),vm=require("vm");
const ctx={console,TextDecoder,Uint8Array,DataView,Math,Set,Map,JSON,toast:()=>{},localStorage:{getItem(){return null},setItem(){}},indexedDB:null,document:{getElementById:()=>null,body:{classList:{toggle(){}}},querySelector:()=>null},obtn:()=>"",ROM:{slots:[],fslot:1,SIZE:65536},S:{page:"tune"},setTimeout,clearTimeout,romSave(){},confirmBox:async()=>true};
vm.createContext(ctx);
vm.runInContext(["02f-xdf.js","02g-tune.js"].map(f=>fs.readFileSync(__dirname+"/../../mobile/src/js/"+f,"utf8")).join("\n")+"\nthis.X=XDF;this.T=TUNE;this.TI_=()=>TI;this.fn={tuneLoadBin,tuneLoadXdf,tCell,tVal,tuneSanity};",ctx);
ctx.tuneEd=ctx.tuneTop=ctx.tuneList=ctx.tMsg=ctx.tuneAll=()=>{};
let fails=0;const ok=(c,m)=>{console.log((c?"ok   ":"FAIL ")+m);if(!c)fails++};
const L=(b,x)=>{ctx.fn.tuneLoadXdf(new Uint8Array(fs.readFileSync(__dirname+"/"+x)),x);ctx.fn.tuneLoadBin(new Uint8Array(fs.readFileSync(__dirname+"/"+b)),b);};
L("k2j.bin","k2j.xdf");
const it=ctx.TI_(),v=(t,k)=>ctx.fn.tVal(ctx.fn.tCell(t,k)),t9=it[9],t10=it[10];
ok(t9.rows===1&&t9.cols===9,"ตาราง 1×9 ไม่ถูกขยายตามแกนที่ลิงก์ ("+t9.rows+"×"+t9.cols+")");
ok(t10.rows===7&&ctx.fn.tCell(t10,"z,1,0").off===0x182B+34,"แถวถัดไปห่าง 34 ไบต์");
ok([0,1,2,3,4,5].every(r=>v(t10,"z,"+r,0)!==null)&&[0,1,2,3,4,5,6].every(r=>v(t10,"z,"+r+",0")>60&&v(t10,"z,"+r+",7")<20),"ทุกแถวเริ่ม >60 ลงท้าย <20 (ไม่เลื่อน)");
ok(ctx.fn.tuneSanity()==="","K2J ตรงรุ่น ไม่เตือน");
L("k26_48.bin","k26b02.xdf");ok(/ไม่ตรงรุ่น/.test(ctx.fn.tuneSanity()),"BIN 48KB + XDF 64KB มีคำเตือน");
L("k26_48.bin","k26_901_48.xdf");ok(ctx.fn.tuneSanity()===""&&Math.round(ctx.fn.tVal(ctx.fn.tCell(ctx.TI_().find(t=>/^RPM/.test(t.title)),"z,0,0")))===800,"BIN 48KB + XDF 48KB (K26-901) ตรง ไม่เตือน");
console.log(fails?"FAILED":"ALL PASS");process.exit(fails?1:0);
