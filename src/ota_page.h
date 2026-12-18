#pragma once
#include <Arduino.h>
// หน้าอัปเดตเฟิร์มแวร์เล็ก ๆ ที่เกจเสิร์ฟที่ http://192.168.4.1 (เปิด Wi-Fi เกจก่อน : เมนู PHONE LINK > WI-FI ON หรือสั่งจากแอป)
// เปิดจากเบราว์เซอร์มือถือ/คอมพิวเตอร์ได้ ตรวจรุ่นจอในไฟล์ก่อนส่งเหมือนในแอป (เกจตรวจซ้ำก่อนเขียนอีกชั้น)
static const char OTA_PAGE_HTML[] PROGMEM = R"NUI(<!doctype html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>NUI Gauge OTA</title>
<style>body{font-family:sans-serif;background:#05080e;color:#e8eefc;margin:0;padding:16px;max-width:640px}.b{background:#0a111c;border:1px solid #1b3a6e;border-radius:12px;padding:12px;margin:10px 0;line-height:1.6}
button{font-size:18px;padding:10px 18px;border-radius:10px;border:0;background:#0e7a2a;color:#fff}button:disabled{opacity:.4}.bad{color:#ff5a66}.ok{color:#2cf53a}.w{color:#ffb020}.hl{color:#ffe14a;font-weight:700}progress{width:100%;height:20px}</style></head><body>
<h2>NUI Gauge — อัปเดตเฟิร์มแวร์ (OTA)</h2>
<div class="b" id="i">กำลังอ่านข้อมูลเกจ…</div>
<div class="w">ใช้ไฟล์ firmware.bin ที่ตรงกับรุ่นจอด้านบนเท่านั้น (ห้ามใช้ merged.bin) · ดับเครื่องยนต์ก่อน · ระหว่างอัปเดตห้ามปิดเกจ</div>
<div class="b"><input type="file" id="f" accept=".bin"><div id="v"></div>
<label id="c" style="display:none"><input type="checkbox" id="fc"> ยืนยันว่าตั้งใจเปลี่ยนไดร์เวอร์จอ</label><br>
<button id="go" disabled>อัปเดตเกจ</button><progress id="p" max="100" value="0" style="display:none"></progress><div id="r"></div></div>
<script>
const $=id=>document.getElementById(id);let I=null,B=null,T=null,E="";
fetch("/info").then(r=>r.json()).then(j=>{I=j;$("i").innerHTML="บอร์ด: "+j.board+"<br>ชิป: "+j.chip+"<br>ไดร์เวอร์จอ: <span class=hl>"+j.lcd+"</span> ("+j.env+") v"+j.ver+"<br>ไฟล์ที่ต้องใช้: <span class=hl>firmware-"+j.env+"</span>";chk()}).catch(()=>{$("i").textContent="อ่านข้อมูลเกจไม่ได้"});
$("f").onchange=e=>{const f=e.target.files[0];if(!f)return;const r=new FileReader();r.onload=()=>{B=r.result;parse(new Uint8Array(B));chk()};r.readAsArrayBuffer(f)};
$("fc").onchange=chk;
function parse(u){T=null;E="";
if(u.length<64){E="ไฟล์เล็กผิดปกติ";return}
if(u[0]!==233||u[32]!==50||u[33]!==84||u[34]!==205||u[35]!==171){E="ไม่ใช่ไฟล์เฟิร์มแวร์แอป — ใช้ firmware.bin (ห้ามใช้ merged.bin)";return}
if((u[12]|(u[13]<<8))!==0){E="ไฟล์นี้สร้างสำหรับชิปอื่น (ไม่ใช่ ESP32)";return}
if(u.length>0x1C0000){E="ไฟล์ใหญ่เกินช่อง OTA";return}
const P=[64,64,78,85,73,70,87,64,64],AT=String.fromCharCode(64,64);
for(let i=0;i+9<u.length;i++){if(u[i]!==64)continue;let k=0;while(k<9&&u[i+k]===P[k])k++;if(k<9)continue;
let t="",j=i+9;while(j<u.length&&t.length<110){t+=String.fromCharCode(u[j]);if(t.slice(-2)===AT)break;j++}
if(t.slice(-2)!==AT||t.indexOf("env=")<0||t.indexOf("chip=")<0)continue;
const g=n=>{const m=t.match(new RegExp(n+"=([^;@]+)"));return m?m[1]:""};T={env:g("env"),lcd:g("lcd"),ver:g("ver")};return}
E="ไม่พบป้ายรุ่นในไฟล์ — เป็นเฟิร์มแวร์เก่าหรือไม่ใช่ไฟล์ของโปรเจกต์นี้"}
function chk(){const v=$("v"),go=$("go");go.disabled=true;$("c").style.display="none";if(!B||!I){v.textContent="";return}
if(E||!T){v.innerHTML="<span class=bad>✗ "+(E||"ไฟล์ใช้ไม่ได้")+"</span>";return}
if(T.env===I.env){v.innerHTML="<span class=ok>✓ ตรงกับเกจ: จอ "+T.lcd+" ("+T.env+") v"+T.ver+"</span>";go.disabled=false;return}
v.innerHTML="<span class=bad>⚠ ไฟล์นี้สำหรับจอ "+T.lcd+" ("+T.env+") แต่เกจใช้จอ "+I.lcd+" ("+I.env+") — ถ้าอัปเดตจออาจเพี้ยน/ขาว</span>";
$("c").style.display="inline";go.disabled=!$("fc").checked}
$("go").onclick=()=>{const x=new XMLHttpRequest(),fd=new FormData();$("go").disabled=true;$("p").style.display="block";$("r").textContent="";
x.open("POST","/update?force="+(T&&I&&T.env!==I.env?1:0));
x.upload.onprogress=e=>{if(e.lengthComputable)$("p").value=e.loaded*100/e.total};
x.onload=()=>{let j;try{j=JSON.parse(x.responseText)}catch(e){j={ok:0,msg:"เกจตอบกลับไม่ถูกต้อง"}}$("r").innerHTML="<span class="+(j.ok?"ok":"bad")+">"+(j.ok?"✓ ":"✗ ")+j.msg+"</span>"};
x.onerror=()=>{$("r").innerHTML="<span class=bad>ส่งไฟล์ไม่สำเร็จ — เกจยังใช้เฟิร์มแวร์เดิม</span>";$("go").disabled=false};
fd.append("fw",new Blob([B]),"firmware.bin");x.send(fd)};
</script></body></html>)NUI";
