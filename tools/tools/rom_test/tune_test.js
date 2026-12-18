const fs=require("fs"),vm=require("vm");
const ctx={console,TextDecoder,Uint8Array,DataView,Math,Set,Map,JSON,toast:m=>console.log("toast:",m),localStorage:{getItem(){return null},setItem(){}},indexedDB:null,
 document:{getElementById:()=>null,body:{classList:{toggle(){}}},querySelector:()=>null},obtn:()=>"",ROM:{slots:[],fslot:1,SIZE:65536},S:{page:"tune"},setTimeout,clearTimeout,romSave(){},confirmBox:async()=>true};
vm.createContext(ctx);
const src=["02f-xdf.js","02g-tune.js"].map(f=>fs.readFileSync(__dirname+"/../../mobile/src/js/"+f,"utf8")).join("\n");
vm.runInContext(src+"\nthis.X=XDF;this.T=TUNE;this.TI_=()=>TI;this.fn={tuneLoadBin,tuneLoadXdf,tuneApply,tuneInterp,tuneSmooth,tCell,tVal,tFind,tuneRefreshItems,tuneZone};",ctx);
let fails=0;const ok=(c,m)=>{console.log((c?"ok   ":"FAIL ")+m);if(!c)fails++};
ctx.tuneEd=ctx.tuneTop=ctx.tuneList=ctx.tuneSelPaint=ctx.tMsg=()=>{};
ctx.fn.tuneLoadBin(new Uint8Array(fs.readFileSync(__dirname+"/tune_test.bin")),"test.bin");
ok(ctx.fn.tuneLoadXdf(new Uint8Array(fs.readFileSync(__dirname+"/tune_test.xdf")),"test.xdf"),"โหลด XDF (Windows-874)");
const it=ctx.TI_();console.log(it.map(t=>t.title+" "+t.cols+"x"+t.rows).join(" | "));
ok(/^TPS \(ตารางองศา/.test(it[0].title)&&it[0].cat==="ตารางจูน","ภาษาไทยถอดรหัสถูก");
const fuel=it[2],ign=it[3];
ok(fuel.x&&fuel.y&&fuel.x.linkTitle.startsWith("TPS")&&fuel.y.linkTitle.startsWith("RPM"),"แกน Fuel โยงไป TPS/RPM จากไฟล์");
ok(ign.x&&ign.y&&ign.x.how==="เลือกให้อัตโนมัติ","Ignition ไม่มีแกน -> เลือก TPS/RPM อัตโนมัติจากจำนวนที่ตรง");
const v=(t,k)=>ctx.fn.tVal(ctx.fn.tCell(t,k));
console.log("TPS axis:",[0,1,2,24].map(i=>v(fuel,"x,"+i).toFixed(2)).join(","),"RPM axis:",[0,1,28].map(i=>v(fuel,"y,"+i)).join(","));
ok(Math.abs(v(fuel,"x,24")-72.45)<0.4&&v(fuel,"y,0")===800,"แกน TPS องศา / RPM แสดงค่าจริง ไม่ใช่ 1-25");
// ops
ctx.T.cur=fuel.uid;const sel=(a)=>{ctx.T.sel.clear();a.forEach(k=>ctx.T.sel.add(k))};
sel(["z,0,0","z,0,1"]);const before=v(fuel,"z,0,0");ctx.fn.tuneApply("mul",2);ok(v(fuel,"z,0,0")===before*2,"Multiply");
ctx.fn.tuneApply("div",2);ok(v(fuel,"z,0,0")===before,"Divide");
ctx.fn.tuneApply("add",5);ok(v(fuel,"z,0,0")===before+5,"Offset +");ctx.fn.tuneApply("sub",5);ok(v(fuel,"z,0,0")===before,"Offset −");
ctx.fn.tuneApply("pct",10);ok(v(fuel,"z,0,0")===Math.round(before*1.1),"Scale by % (+10%)");ctx.fn.tuneApply("cmp");ok(v(fuel,"z,0,0")===before,"Copy from compare (ไฟล์ตั้งต้น)");
ctx.fn.tuneApply("set",150);ok(v(fuel,"z,0,1")===150,"Fill w/Value");
// interpolate
sel(["z,0,0","z,0,1","z,0,2","z,0,3","z,0,4"]);ctx.fn.tuneApply("set",100);const bin=ctx.T.bin;
sel(["z,0,0","z,0,1","z,0,2","z,0,3","z,0,4"]);ctx.fn.tuneApply("set",100);
sel(["z,0,0"]);ctx.fn.tuneApply("set",100);sel(["z,0,4"]);ctx.fn.tuneApply("set",140);
sel(["z,0,0","z,0,1","z,0,2","z,0,3","z,0,4"]);ctx.fn.tuneInterp("x");ok([0,1,2,3,4].map(c=>v(fuel,"z,0,"+c)).join()==="100,110,120,130,140","Interpolate X");
sel(["z,0,0","z,1,0","z,2,0"]);ctx.fn.tuneApply("set",100);sel(["z,2,0"]);ctx.fn.tuneApply("set",120);sel(["z,0,0","z,1,0","z,2,0"]);ctx.fn.tuneInterp("y");ok(v(fuel,"z,1,0")===110,"Interpolate Y");
sel(["z,5,5","z,5,7","z,7,5","z,7,7","z,6,6"]);
[[5,5,100],[5,7,120],[7,5,140],[7,7,160]].forEach(([r,c,x])=>{sel(["z,"+r+","+c]);ctx.fn.tuneApply("set",x)});
sel(["z,6,6","z,5,5","z,5,6","z,5,7","z,6,5","z,6,7","z,7,5","z,7,6","z,7,7"]);ctx.fn.tuneInterp("xy");ok(v(fuel,"z,6,6")===130&&v(fuel,"z,5,6")===110&&v(fuel,"z,6,5")===120,"Interpolate XY");
sel(["z,10,10","z,10,11","z,11,10","z,11,11"]);ctx.fn.tuneApply("set",100);sel(["z,10,10"]);ctx.fn.tuneApply("set",140);ctx.T.sel=new Set(["z,10,10","z,10,11","z,11,10","z,11,11"]);ctx.fn.tuneSmooth();ok(v(fuel,"z,10,10")<140&&v(fuel,"z,10,10")>100,"Smooth");
// แก้แกน TPS -> เปลี่ยนที่ตาราง TPS ต้นทางด้วย (ไบต์เดียวกัน)
sel(["x,3"]);ctx.fn.tuneApply("set",10.5);ok(Math.abs(v(it[0],"z,3,0")-10.5)<0.2&&Math.abs(v(ign,"x,3")-10.5)<0.2,"แก้แกน TPS ในตาราง Fuel -> ตาราง TPS และ Ignition เปลี่ยนตาม");
sel(["y,0"]);ctx.fn.tuneApply("set",900);ok(v(it[1],"z,0,0")===900&&v(ign,"y,0")===900,"แก้แกน RPM -> ตาราง RPM เปลี่ยนตาม");
sel(["x,2","x,3","x,4"]);ctx.fn.tuneApply("set",1);sel(["x,2"]);ctx.fn.tuneApply("set",10);sel(["x,4"]);ctx.fn.tuneApply("set",20);sel(["x,2","x,3","x,4"]);ctx.fn.tuneInterp("x");ok(Math.abs(v(fuel,"x,3")-15)<0.4,"Interpolate บนแกน");
ctx.fn.tuneZone("r",0);ctx.fn.tuneZone("c",2);ok(ctx.T.sel.size===10*8,"โซน ต้น(RPM) × ท้าย(TPS) = "+ctx.T.sel.size);
console.log(fails?"FAILED":"ALL PASS");process.exit(fails?1:0);
