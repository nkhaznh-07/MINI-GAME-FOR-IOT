#pragma once
// Giao diện lưu trong flash, không cần Internet hoặc CDN.
const char INDEX_HTML[] PROGMEM = R"WEBPAD(
<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Mini Game Console</title>
<style>
*{box-sizing:border-box}body{--bg:#080c14;--accent:#00e5ff;--panel:#151c2d;--fg:#f1f5f9;margin:0;background:var(--bg);color:var(--fg);font:15px system-ui,sans-serif;padding:20px}h1{font-size:22px;margin:0 0 16px}h2{font-size:14px;margin:0 0 10px}button,input,select{font:inherit;color:inherit;background:var(--panel);border:1px solid #778399;border-radius:10px;padding:10px;min-width:0}button{cursor:pointer;touch-action:none}button:active,.active{background:var(--accent);color:#080c14} .records{display:grid;grid-template-columns:repeat(3,1fr);gap:10px}.record,aside,main,.settings{background:var(--panel);border-radius:16px;padding:16px}.record strong{display:block;font-size:24px;color:var(--accent)}.record span{overflow-wrap:anywhere}.layout{display:grid;grid-template-columns:160px 1fr;gap:16px;margin-top:16px}nav{display:grid;gap:10px}nav button{text-align:left}.settings{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin-top:16px}.settings label{display:flex;align-items:center;gap:6px}.settings input[type=color]{width:44px;padding:3px;height:36px}.pad{display:flex;align-items:center;justify-content:space-around;gap:20px;min-height:300px}.dpad{display:grid;grid-template-columns:repeat(3,clamp(42px,7vw,76px));grid-template-rows:repeat(3,clamp(42px,7vw,76px));gap:6px}.dir{font-size:24px;border:2px solid var(--accent);padding:0}.ok{border:3px solid var(--accent);border-radius:50%;width:clamp(75px,15vw,140px);aspect-ratio:1;font-size:25px;font-weight:bold}.muted{opacity:.75;font-size:12px}#name{width:150px}@media(max-width:600px){body{padding:10px}.records{grid-template-columns:repeat(2,1fr)}.layout{grid-template-columns:95px 1fr;gap:8px}aside,main{padding:8px}nav button{padding:8px 4px;font-size:12px}.pad{gap:8px;min-height:220px}.dpad{grid-template-columns:repeat(3,36px);grid-template-rows:repeat(3,36px);gap:3px}.ok{width:58px;font-size:18px}.dir{font-size:18px}}
header{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-bottom:16px}header h1{margin:0} [hidden]{display:none!important} .account{position:relative}.account-menu{position:absolute;right:0;top:calc(100% + 8px);z-index:5;background:var(--panel);border:1px solid #778399;border-radius:12px;padding:8px;min-width:190px;display:grid;gap:6px}.account-menu button{text-align:left}dialog{width:min(420px,calc(100% - 24px));max-height:90vh;overflow:auto;background:var(--panel);color:var(--fg);border:1px solid #778399;border-radius:20px;padding:24px}dialog::backdrop{background:#000a}dialog form{display:grid;gap:12px}dialog label{display:grid;gap:5px}dialog input{width:100%}.modal-head{display:flex;justify-content:space-between;align-items:center;margin-bottom:16px}.modal-head h2{font-size:22px;margin:0}.primary{background:var(--accent);color:#080c14;font-weight:700}.link{border:0;padding:4px;color:var(--accent);background:transparent}.error{color:#ff9b9b;font-size:13px;overflow-wrap:anywhere}.online{margin-top:16px}.online p{margin:8px 0}.device-panel{margin-top:16px}.device-panel summary{cursor:pointer}.device-panel p{overflow-wrap:anywhere}#status{width:10px;height:10px;border-radius:50%;background:#94a3b8}#status[data-online="yes"]{background:#22c55e}#status[data-online="no"]{background:#ef4444}@media(max-width:600px){header h1{font-size:16px}header button{font-size:13px}}
header{position:sticky;top:0;z-index:10;background:var(--bg);padding:8px 0;margin-bottom:8px}.record{padding:8px 12px}.settings{margin-top:8px;padding:10px}.layout{margin-top:10px}main{min-width:0}.arena{display:grid;grid-template-columns:1fr minmax(128px,256px) 1fr;align-items:center;gap:12px;min-height:320px}.screen{position:relative;aspect-ratio:4/5;background:#080b12;border:2px solid var(--accent);overflow:hidden}.screen canvas{width:100%!important;height:100%;display:block}.screen-overlay{position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:8px;background:#080b12;color:white;text-align:center;padding:8px}.screen-overlay button{padding:7px;font-size:13px}.screen-overlay strong{font-size:19px}.arena .dpad{justify-self:center}.arena .ok{justify-self:center}.arena .dpad{grid-template-columns:repeat(3,clamp(34px,5vw,64px));grid-template-rows:repeat(3,clamp(34px,5vw,64px))}@media(max-width:700px){.layout{grid-template-columns:1fr}nav{grid-template-columns:repeat(3,1fr)}.arena{grid-template-columns:1fr 1fr;min-height:0}.screen{grid-column:1/-1;grid-row:1;width:min(100%,200px);justify-self:center}.arena .dpad{grid-row:2}.arena .ok{grid-row:2}}

#adminDialog.wide{width:min(900px,calc(100% - 24px))}.admin-grid{display:grid;grid-template-columns:165px 1fr;gap:16px}.admin-tabs{display:flex;flex-direction:column;gap:6px}.admin-tabs button{text-align:left}.admin-body{min-width:0}.admin-cards{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:8px}.admin-card,.admin-row{border:1px solid #77839966;border-radius:10px;padding:12px;overflow-wrap:anywhere}.admin-card small{display:block;opacity:.75;margin-bottom:5px}.admin-row{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-bottom:8px;flex-wrap:wrap}.admin-actions{display:flex;gap:6px;flex-wrap:wrap}.danger{color:#ff9b9b;border-color:#a85b63}.admin-footer{display:flex;justify-content:space-between;gap:8px;margin-top:14px}button:disabled{opacity:.5;cursor:not-allowed}#confirmDialog{max-width:420px}#adminStatus{min-height:1em} @media(max-width:600px){.admin-grid{grid-template-columns:1fr}.admin-tabs{display:grid;grid-template-columns:repeat(2,1fr)}.admin-cards{grid-template-columns:1fr 1fr}dialog{padding:14px}}
</style><body><header><h1>MINI GAME CONSOLE <small style="font-size:10px;opacity:.65">AUTO-JOIN-HW-2</small></h1><button id="adminBtn" type="button">Admin</button></header><h2>HIGH SCORES</h2><div class="records" id="records"></div><section class="settings"><label>Người chơi: <strong id="player">Đang kết nối…</strong></label><button id="joinBtn" hidden>Thử lại</button><span id="joinState" role="status"></span><input id="name" maxlength="16" placeholder="Tên người chơi"><button id="save">Lưu tên</button><label>Màu nhân vật <select id="color"><option value="0">Xanh lá</option><option value="1">Cyan</option><option value="2">Vàng</option><option value="3">Tím</option><option value="4">Đỏ</option><option value="5">Cam</option></select></label><span id="status" role="status" aria-label="Đang kết nối" title="Đang kết nối"></span></section><dialog id="adminDialog"><div class="modal-head"><h2>Admin</h2><button id="adminClose" type="button">×</button></div><form id="adminLogin"><label>Mật khẩu quản trị<input id="adminPassword" type="password" required autocomplete="current-password"></label><button type="submit">Mở Admin</button></form><section id="adminContent" hidden><div class="admin-grid"><nav class="admin-tabs" id="adminTabs"><button data-tab="overview">Tổng quan</button><button data-tab="players">Người chơi</button><button data-tab="records">Kỷ lục</button><button data-tab="levels">Cấp độ game</button><button data-tab="audio">Âm thanh</button><button data-tab="hardware">Kiểm tra phần cứng</button><button data-tab="network">Mạng & OTA</button><button data-tab="control">Điều khiển</button></nav><div class="admin-body" id="adminBody"></div></div><div class="admin-footer"><button id="adminRefresh">Làm mới</button><button id="adminLogout">Khóa Admin</button></div></section><p id="adminStatus" role="status"></p></dialog><dialog id="levelDialog"><h2 id="levelTitle"></h2><select id="levelSelect"></select><button id="levelApply">Áp dụng</button><button onclick="this.closest('dialog').close()">Hủy</button></dialog><dialog id="confirmDialog"><div class="modal-head"><h2>Xác nhận thao tác</h2></div><p id="confirmText"></p><div class="admin-actions"><button id="confirmCancel">Hủy</button><button id="confirmYes" class="danger">Xác nhận</button></div></dialog><dialog id="noticeDialog"><h2>Thông báo</h2><p id="noticeText"></p><button id="noticeClose">Đóng</button></dialog><div class="layout"><aside><h2>MENU</h2><nav><button data-game="0">Snake</button><button data-game="2">Pac-Man</button><button data-game="4">Tank Battle</button></nav></aside><main><h2>LIVE GAME</h2><div class="arena"><div class="dpad"><i></i><button class="dir" data-x="0" data-y="-1">▲</button><i></i><button class="dir" data-x="-1" data-y="0">◀</button><i></i><button class="dir" data-x="1" data-y="0">▶</button><i></i><button class="dir" data-x="0" data-y="1">▼</button><i></i></div><div class="screen"><canvas id="live" width="128" height="160"></canvas><div id="screenOverlay" class="screen-overlay"><strong id="resultTitle">MINI GAME CONSOLE</strong><span id="resultScore">Chọn trò chơi</span><button id="retry" hidden>Chơi lại</button><button id="back" hidden>Về menu</button></div></div><button class="ok" id="ok">OK</button></div></main></div>
<script>
// Hàm tìm phần tử theo ID, danh sách game khớp thứ tự firmware.
const $=id=>document.getElementById(id), games=['Snake','Tetris','Pac-Man','Breakout','Tank Battle'];
// ID riêng từng tab: giữ phiên qua refresh; tab/thiết bị độc lập xin ghế riêng.
// ID ngẫu nhiên của tab, giữ qua refresh bằng sessionStorage.
let cid;
try{
  cid=sessionStorage.getItem('consoleTabClient')
}catch(e){
}
if(!/^[a-f0-9]{32}$/.test(cid||'')){
  cid=Array.from(crypto.getRandomValues(new Uint8Array(16)),x=>x.toString(16).padStart(2,'0')).join('');
  try{
    sessionStorage.setItem('consoleTabClient',cid)
  }catch(e){
  }
}
// Trang /admin độc lập, không xin ghế chơi.
const adminOnly=location.pathname==='/admin'||new URLSearchParams(location.search).get('admin')==='1';
// Trạng thái xin ghế, Admin, lỗi, tên, hướng, ghế và hàng đợi input. seatEpoch vô hiệu hóa phản hồi cũ.
let joined=false,joining=false,adminMode=adminOnly,blocked=false,joinError='',names=[],x=0,y=0,held=null,slot=-1,queue=Promise.resolve(),seatEpoch=0;
// Khóa poll, hàng đợi lưu hồ sơ; colorRev/nameRev chống ghi đè lựa chọn mới.
let statusBusy=false,profileQueue=Promise.resolve(),profilePending=0,colorRev=0,localColor=null,nameRev=0;
// Đồng bộ trạng thái ghế lên giao diện và khóa nút nếu chưa được cấp ghế.
function setSeatUI(text){
  $('player').textContent=adminMode?'Admin':joined?'P'+(slot+1):'Chưa có vị trí';
  $('joinState').textContent=text||'';
  $('joinBtn').hidden=joined||adminMode||joining;
  $('name').disabled=$('save').disabled=$('color').disabled=!joined||adminMode;
  document.querySelectorAll('.dir,[data-game],#ok').forEach(n=>n.disabled=!joined||adminMode)
}
// Xóa ghế cục bộ, tăng epoch để loại phản hồi cũ và nhả nút.
function dropSeat(text){
  joined=false;
  slot=-1;
  seatEpoch++;
  localColor=null;
  release();
  setSeatUI(text)
}
// Tự xin ghế P1–P4 từ ESP32; xử lý phòng đầy/chặn và race với đăng nhập Admin.
async function join(){
  if(joined||joining||adminMode||blocked||$('adminDialog').open)return;
  joining=true;
  setSeatUI('Đang kết nối…');
  try{
    const value=await request('/join',{method:'POST',body:new URLSearchParams({cid})}).then(r=>r.text());
    const n=Number(value);
    if(!/^[0-3]$/.test(value)||!Number.isInteger(n))throw Error('Invalid slot');
    if(adminMode){
      request('/leave',{method:'POST',body:new URLSearchParams({cid})}).catch(()=>{
      });
      return
    }
    slot=n;
    joined=true;
    seatEpoch++;
    localColor=null;
    $('name').dataset.edit='';
    joinError='';
    setSeatUI('Đã kết nối');
    refresh();
  }catch(e){
    blocked=e.message==='403';
    const msg=e.message==='409'?'Phòng đã đủ 4 người chơi. Đang chờ vị trí trống.':blocked?'Bạn đã bị Admin chặn hoặc đang là Admin.':'Không kết nối được ESP32. Đang thử lại…';
    setSeatUI(msg);
    if(joinError!==e.message){
      joinError=e.message;
      if(e.message==='409'||blocked)notice(msg)
    }
  }finally{
    joining=false;
    setSeatUI(joined?'Đã kết nối':$('joinState').textContent)
  }
}
// Gắn ID người chơi vào API cần xác thực, tắt cache và chuẩn hóa lỗi HTTP.
function request(url,opt){
  if(/^\/(in|cmd|profile|status)\?/.test(url)&&joined&&!adminMode)url+='&cid='+encodeURIComponent(cid);
  return fetch(url,{cache:'no-store',...opt}).then(r=>{
    if(!r.ok)throw Error(String(r.status));
    return r
  })
}
// Đưa lệnh hướng/OK vào hàng đợi theo thứ tự, bỏ lệnh của phiên cũ.
function input(ok=0,p=slot){
  if(!joined||adminMode)return;
  const epoch=seatEpoch,url=`/in?p=${p}&x=${x}&y=${y}&ok=${ok}`;
  queue=queue.catch(()=>{
  }).then(()=>{
    if(epoch===seatEpoch&&joined&&!adminMode)return request(url)
  }).catch(()=>{
  });
}
// Nhả nút đang giữ và gửi hướng 0,0.
function release(){
  if(held)held.classList.remove('active');
  held=null;
  x=y=0;
  input()
}
// Poll trạng thái/heartbeat; bảo vệ màu và tên khỏi phản hồi cũ.
async function refresh(){
  if(statusBusy||!joined||adminMode)return;
  statusBusy=true;
  const epoch=seatEpoch,rev=colorRev, nr=nameRev, pendingAtStart=profilePending;
  try{
    const d=await request('/status?p='+slot).then(r=>r.json());
    if(epoch!==seatEpoch||!joined||adminMode)return;
    updateScreen(d);
    names=d.players;
    // Không ghi đè khi đang chọn màu, đang lưu hoặc phản hồi poll đã cũ.
    if(rev===colorRev&&!pendingAtStart&&!profilePending&&document.activeElement!==$('color')){
      const c=Number(d.colors[slot]);
      if(localColor!==c){
        localColor=c;
        palette(c)
      }
    }
    if(nr===nameRev&&document.activeElement!==$('name')&&!$('name').dataset.edit)$('name').value=names[slot];
    $('records').replaceChildren(...d.records.map((r,i)=>({r,i})).filter(o=>[0,2,4].includes(o.i)).map(({r,i})=>{
      let el=document.createElement('div');
      el.className='record';
      let h=document.createElement('h2'),n=document.createElement('span'),v=document.createElement('strong');
      h.textContent=games[i];
      v.textContent=r.score;
      n.textContent=r.name||'';
      el.append(h,v,n);
      return el
    }));
    $('status').dataset.online='yes';
    $('status').title='Đã kết nối';
    $('status').setAttribute('aria-label','Đã kết nối');
  }catch(e){
    if(epoch!==seatEpoch)return;
    if(e.message==='403'&&joined){
      dropSeat('Phiên chơi đã hết hạn. Đang kiểm tra lại…');
      join()
    }$('status').dataset.online='no';
    $('status').title='Mất kết nối';
    $('status').setAttribute('aria-label','Mất kết nối')
  }finally{
    statusBusy=false
  }
}
// Cho phép thử lại sau khi bị chặn hoặc kết nối thất bại.
$('joinBtn').onclick=()=>{
  blocked=false;
  joinError='';
  join()
};
$('name').oninput=()=>{
  $('name').dataset.edit='1';
  nameRev++
};
// Tuần tự hóa cập nhật hồ sơ; tên và màu được gửi riêng.
function saveProfile(fields){
  if(!joined||adminMode)return;
  const epoch=seatEpoch, nr=nameRev;
  profilePending++;
  profileQueue=profileQueue.catch(()=>{
  }).then(async()=>{
    if(epoch!==seatEpoch||!joined||adminMode)return;
    await request('/profile?p='+slot,{method:'POST',body:new URLSearchParams(fields)});
    if(epoch===seatEpoch&&fields.name!==undefined&&nr===nameRev)$('name').dataset.edit=''
  }).catch(e=>{
    if(epoch===seatEpoch)notice('Không lưu được '+(fields.color!==undefined?'màu':'tên')+' ('+e.message+'). Hãy thử lại.')
  }).finally(()=>{
    profilePending--;
    if(epoch===seatEpoch)refresh()
  })
}
$('save').onclick=()=>{
  const name=$('name').value.trim();
  if(!name){
    notice('Vui lòng nhập tên.');
    return
  }saveProfile({name})
};
// Sự kiện con trỏ cho D-pad/OK, tự nhả khi mất focus và lặp lệnh giữ nút.
document.querySelectorAll('.dir').forEach(b=>{
  b.onpointerdown=e=>{
    e.preventDefault();
    if(held)release();
    held=b;
    b.setPointerCapture(e.pointerId);
    b.classList.add('active');
    x=+b.dataset.x;
    y=+b.dataset.y;
    input()
  };
  b.onpointerup=b.onpointercancel=b.onlostpointercapture=()=>{
    if(held===b)release()
  }
});
$('ok').onpointerdown=e=>{
  e.preventDefault();
  input(1)
};
window.addEventListener('blur',release);
document.addEventListener('visibilitychange',()=>{
  if(document.hidden)release()
});
setInterval(()=>{
  if(held)input()
},300);
document.querySelectorAll('[data-game]').forEach(b=>b.onclick=()=>joined&&!adminMode&&request(`/cmd?a=start&v=${b.dataset.game}&p=${slot}`).then(refresh).catch(e=>{
  if(e.message==='423')notice('Admin đang kiểm tra phần cứng. Vui lòng chờ.')
}));
// Sáu chủ đề, mỗi chủ đề gồm nền, màu nhấn và màu panel.
const palettes=[['#071b13','#00e676','#123426'],['#071a23','#00e5ff','#123341'],['#201b09','#ffd600','#3c3211'],['#201027','#e879f9','#392047'],['#260d14','#ff5263','#451d26'],['#251508','#ff9b45','#432a16']];
// Áp dụng bảng màu ngay bằng biến CSS, không tải lại trang.
function palette(c){
  c=Number(c);
  if(!Number.isInteger(c)||c<0||c>=palettes.length)return;
  if($('color').value!==String(c))$('color').value=String(c);
  ['bg','accent','panel'].forEach((k,i)=>document.body.style.setProperty('--'+k,palettes[c][i]));
}
// Đổi màu tức thời, tăng phiên bản màu rồi lưu NVS qua API.
$('color').onchange=()=>{
  if(!joined||adminMode)return;
  localColor=Number($('color').value);
  colorRev++;
  palette(localColor);
  saveProfile({color:String(localColor)})
};
setInterval(refresh,750);
setInterval(join,3000);
// Trạng thái màn hình Web, xử lý overlay và luồng RGB565 128×160. Poll ảnh mỗi 650 ms.
let screenMode='idle';
function updateScreen(d){
  screenMode=d.mode||'idle';
  $('screenOverlay').hidden=screenMode==='game';
  $('retry').hidden=screenMode!=='result'||![0,2,4].includes(d.game);
  $('back').hidden=screenMode!=='result';
  $('resultTitle').textContent=screenMode==='result'?(d.won?'VICTORY':'GAME OVER'):'MINI GAME CONSOLE';
  $('resultScore').textContent=screenMode==='result'?`Điểm: ${d.score} | Kỷ lục: ${d.best}`:'Chọn trò chơi';
  $('retry').textContent=d.won?'Màn tiếp theo':'Chơi lại';
}function command(a){
  if(!joined||adminMode)return;
  return request('/cmd?a='+a+'&p='+slot).then(refresh).catch(()=>{
  });
} $('retry').onclick=()=>command('retry');
$('back').onclick=()=>command('menu');
let frameBusy=false;
setInterval(async()=>{
  if(frameBusy||document.hidden||!joined||adminMode||screenMode!=='game')return;
  frameBusy=true;
  try{
    let r=await fetch('/frame',{cache:'no-store'});
    if(!r.ok)return;
    let b=await r.arrayBuffer();
    if(b.byteLength!==40960)return;
    let v=new DataView(b),ctx=$('live').getContext('2d'),im=ctx.createImageData(128,160);
    for(let i=0;i<20480;i++){
      let c=v.getUint16(i*2,true);
      im.data[i*4]=((c>>11)&31)*255/31;
      im.data[i*4+1]=((c>>5)&63)*255/63;
      im.data[i*4+2]=(c&31)*255/31;
      im.data[i*4+3]=255;
    }ctx.putImageData(im,0,0)
  }catch(e){
  }finally{
    frameBusy=false
  }
},650);
// Token, tab hiện tại, cache dữ liệu, khóa thao tác và epoch của phiên Admin.
let adminToken='',adminTab='overview',device=null,adminData=null,adminBusy=false,adminEpoch=0;
// Thứ tự phải khớp enum State của ESP32-S3.
const states=['Menu','Snake','Tetris','Pac-Man','Breakout','Tank Battle','Kết quả','PowerPoint','Cài đặt','Wi-Fi','Quét Wi-Fi','Âm thanh'];
// Tên màu khớp chỉ số characterColors trong firmware.
const colors=['Xanh lá','Cyan','Vàng','Tím','Đỏ','Cam'];
// Xóa token và dữ liệu Admin tại trình duyệt, trở lại form mật khẩu.
function lockAdmin(){
  adminEpoch++;
  adminToken='';
  device=adminData=null;
  $('adminLogin').hidden=false;
  $('adminContent').hidden=true;
  $('adminDialog').classList.remove('wide');
  $('adminBody').replaceChildren();
  $('adminPassword').value='';
}
// Gửi token qua POST và khóa UI khi phiên hết hạn.
async function adminRequest(url,extra={}){
  const token=adminToken;
  try{
    return await request(url,{method:'POST',body:new URLSearchParams({token,...extra})})
  }catch(e){
    if(e.message==='401'&&token===adminToken){
      lockAdmin();
      $('adminStatus').textContent='Phiên đã hết hạn. Nhập lại mật khẩu.'
    }throw e
  }
}
// Tạo phần tử DOM bằng textContent để không chèn HTML từ dữ liệu.
function el(tag,text,cls){
  const n=document.createElement(tag);
  if(text!==undefined)n.textContent=text;
  if(cls)n.className=cls;
  return n
}
// Tạo nút DOM cùng callback.
function btn(text,fn,cls){
  const n=el('button',text,cls);
  n.type='button';
  n.onclick=fn;
  return n
}
// Tạo nhóm thẻ dữ liệu quản trị.
function cards(items){
  const g=el('div',undefined,'admin-cards');
  for(const [k,v] of items){
    const c=el('div',undefined,'admin-card');
    c.append(el('small',k),el('strong',String(v)));
    g.append(c)
  }return g
}
// Tạo hàng dữ liệu và nút thao tác.
function row(text,...buttons){
  const r=el('div',undefined,'admin-row');
  const a=el('div',undefined,'admin-actions');
  a.append(...buttons);
  r.append(el('span',text),a);
  return r
}
// Mở popup thông báo.
function notice(text){
  $('noticeText').textContent=text;
  if(!$('noticeDialog').open)$('noticeDialog').showModal()
}
$('noticeClose').onclick=()=>$('noticeDialog').close();
// Trả Promise kết quả popup xác nhận.
function confirmAction(text){
  return new Promise(resolve=>{
    const d=$('confirmDialog');
    $('confirmText').textContent=text;
    $('confirmYes').onclick=()=>d.close('yes');
    $('confirmCancel').onclick=()=>d.close('no');
    d.returnValue='no';
    d.onclose=()=>resolve(d.returnValue==='yes');
    d.showModal()
  })
}
// Xác nhận, gửi thao tác quản trị, tải lại dữ liệu và báo kết quả.
async function mutate(action,index,text,extra={}){
  if(adminBusy||!adminToken)return;
  adminBusy=true;
  try{
    if(!await confirmAction(text))return;
    await adminRequest('/admin/action',{action,index:String(index),...extra});
    await adminLoad();
    refresh();
    notice(({test:'ESP32 đã khởi động tín hiệu Buzzer. Hãy nghe âm thanh trên thiết bị.',tftTest:'Đã bắt đầu kiểm tra TFT. Quan sát màn hình thật.',keyTest:'Đã bắt đầu kiểm tra AD Keyboard. Đóng thông báo rồi lần lượt nhấn và thả 5 nút thật.'})[action]||'Thao tác thành công.')
  }catch(e){
    notice(e.message==='409'?'Thao tác này cần menu TFT hoặc kết thúc trận đấu trước.':e.message==='423'?'Đang kiểm tra phần cứng hoặc nhập mật khẩu Wi-Fi trên TFT. Hãy dừng test hoặc thoát bàn phím Wi-Fi.':e.message==='503'?'Không khởi tạo được PWM Buzzer. Kiểm tra cấu hình GPIO7.':e.message==='401'?'Phiên quản trị đã hết hạn.':e.message==='500'?'Lỗi lưu NVS. Một phần thay đổi có thể đã được lưu; hãy làm mới.':'Không thực hiện được thao tác ('+e.message+').')
  }finally{
    adminBusy=false
  }
}
// Mở popup chọn cấp độ 1–10 cho một game.
function chooseLevel(i,v){
  const d=$('levelDialog'),sel=$('levelSelect');
  sel.replaceChildren();
  for(let n=1;n<=10;n++){
    let o=el('option','Level '+n);
    o.value=n;
    sel.append(o)
  }sel.value=v;
  $('levelTitle').textContent=games[i];
  $('levelApply').onclick=()=>{
    let value=sel.value;
    d.close();
    mutate('level',i,`Đặt ${games[i]} về Level ${value}?`,{value})
  };
  d.showModal()
}
// Vẽ nội dung tab Admin từ dữ liệu thiết bị và thống kê đã nhận.
function renderAdmin(){
  if(!device||!adminData)return;
  const d=device,a=adminData,b=$('adminBody');
  b.replaceChildren();
  document.querySelectorAll('[data-tab]').forEach(t=>t.classList.toggle('active',t.dataset.tab===adminTab));
  const titles={overview:'Tổng quan thiết bị',players:'Quản lý người chơi',records:'Quản lý kỷ lục',levels:'Cấp độ trò chơi',audio:'Cài đặt âm thanh',hardware:'Kiểm tra phần cứng',network:'Kết nối & firmware',control:'Điều khiển phiên chơi'};
  b.append(el('h2',titles[adminTab]));
  if(adminTab==='overview')b.append(cards([['Firmware',d.build||'Cũ'],['Trạng thái',states[d.state]||d.state],['RAM trống',Math.round(d.heap/1024)+' KiB'],['Flash',Math.round(d.flash/1048576)+' MiB'],['PSRAM',Math.round(d.psram/1048576)+' MiB'],['PSRAM trống',Math.round(d.freePsram/1024)+' KiB'],['Uptime',d.uptime+' s'],['Vị trí online',a.active.filter(Boolean).length+'/4'],['Cầu nối PPT',d.bridge?'Có tín hiệu':'Chưa có tín hiệu']]));
  if(adminTab==='players')a.players.forEach((n,i)=>b.append(row(`P${i+1} · ${n} · ${a.active[i]?'Online':'Offline'} · ${a.playing[i]?states[d.state]:'Không chơi'} · Điểm ${a.liveScores[i]} · Tổng ${Math.floor(a.seconds[i]/60)}p ${a.seconds[i]%60}s`,btn('Đặt lại',()=>mutate('player',i,`Đặt lại P${i+1}?`)),btn(a.blocked[i]?'Bỏ chặn':'Chặn',()=>mutate(a.blocked[i]?'unblock':'block',i,`${a.blocked[i]?'Bỏ chặn':'Chặn'} P${i+1}?`),'danger'))));
  if(adminTab==='records'){
    a.records.forEach((r,i)=>b.append(row(`${games[i]} · ${r.score} · ${r.name||'—'}`,btn('Xóa',()=>mutate('record',i,`Xóa kỷ lục ${games[i]}?`),'danger'))));
    b.append(btn('Xóa tất cả kỷ lục',()=>mutate('records',0,'Xóa toàn bộ kỷ lục của 5 game? Không thể hoàn tác.'),'danger'))
  }
  if(adminTab==='levels'){
    a.levels.forEach((v,i)=>b.append(row(`${games[i]} · Level ${v}`,btn('Chọn cấp độ',()=>chooseLevel(i,v)))));
    b.append(btn('Đặt lại tất cả cấp độ',()=>mutate('levels',0,'Đặt cả 5 game về level 1?')))
  }
  if(adminTab==='audio'){
    const v=el('input');
    v.type='range';
    v.min=0;
    v.max=10;
    v.value=a.volume;
    const label=el('p','Âm lượng: '+v.value+'/10');
    v.oninput=()=>label.textContent='Âm lượng: '+v.value+'/10';
    const m=el('select');
    for(const [k,t] of [['1','Bật nhạc nền'],['0','Tắt nhạc nền']]){
      const o=el('option',t);
      o.value=k;
      m.append(o)
    }m.value=a.bgm?'1':'0';
    b.append(label,v,m,btn('Lưu âm thanh',()=>mutate('audio',0,'Lưu cài đặt âm thanh mới?',{volume:v.value,bgm:m.value})),btn('Test Buzzer 15 giây',()=>mutate('test',0,'Phát nhạc kiểm tra Buzzer trong 15 giây?')),btn('Dừng test',()=>mutate('testStop',0,'Dừng kiểm tra?')),statusLine('buzzerStatus')) ;
    updateDiagnosticStatus(a)
  }
  if(adminTab==='hardware'){
    b.append(el('p','Kiểm tra trực tiếp phần cứng ESP32. Không cần tắt nhạc nền để test Buzzer. TFT và bàn phím sẽ tự về chế độ kiểm tra sau khi xác nhận. Trận đang chơi sẽ kết thúc; điểm trận chưa lưu có thể mất.'));
    b.append(el('h3','Buzzer · GPIO7'),row('Giai điệu kiểm tra 15 giây',btn('Test nhạc PWM',()=>mutate('test',0,'Phát nhạc PWM 15 giây?')) ,btn('Test Buzzer chủ động',()=>mutate('test',0,'Phát xung HIGH/LOW 15 giây? Chỉ dùng cho module Buzzer active-high.',{mode:'active'})),btn('Dừng',()=>mutate('testStop',0,'Dừng Buzzer?'))),statusLine('buzzerStatus'));
    b.append(el('h3','TFT ST7735 · 128 × 160'),row('8 mẫu, 2 giây/mẫu',btn('Test TFT',()=>mutate('tftTest',0,'Kiểm tra TFT trong 16 giây? Nếu đang chơi, trận sẽ kết thúc và điểm chưa lưu có thể mất.'))),statusLine('tftStatus'));
    b.append(el('p','Quan sát màu đỏ, xanh lá, xanh dương, trắng, đen, lưới, dải màu và chữ; kiểm tra điểm chết, sọc, sai màu.'),el('h3','AD Keyboard · GPIO4'),row('Nhấn và thả từng nút trong 60 giây',btn('Test 5 nút',()=>mutate('keyTest',0,'Kiểm tra 5 nút trong 60 giây? Nếu đang chơi, trận sẽ kết thúc và điểm chưa lưu có thể mất.'))),statusLine('keyStatus'),statusLine('adcStatus'));
    const g=el('div',undefined,'admin-cards');
    for(const [i,n] of ['LEFT','UP','DOWN','RIGHT','OK'].entries()){
      const c=el('div',undefined,'admin-card');
      c.append(el('small',n),statusLine('keyCheck'+i));
      g.append(c)
    }b.append(g,btn('Dừng test TFT / AD Keyboard',()=>mutate('hardwareStop',0,'Dừng kiểm tra phần cứng và trở về menu TFT?')),btn('Kết thúc trận đấu',()=>mutate('stop',0,'Kết thúc trận đấu hiện tại? Điểm chưa lưu có thể mất.'),'danger'));
    updateDiagnosticStatus(a);
  }
  if(adminTab==='network')b.append(cards([['IP',d.ip],['Wi-Fi',d.ssid||'—'],['Chế độ',d.ap?'AP':'STA'],['RSSI',d.ap?'Không áp dụng':d.rssi+' dBm'],['OTA',d.ota?'Đã bật':'Chưa bật'],['Điều kiện OTA','Menu TFT']]));
  if(adminTab==='control')b.append(cards([['Trạng thái',states[d.state]||d.state]]),btn('Kết thúc trận đấu',()=>mutate('stop',0,'Kết thúc trận hiện tại và trở về menu TFT? Điểm chưa lưu có thể mất.'),'danger'));
}
// Tạo dòng trạng thái có role=status cho thông báo động.
function statusLine(id){
  const n=el('p','—');
  n.id=id;
  n.setAttribute('role','status');
  return n
}
// Cập nhật tiến trình và kết quả Buzzer/TFT/ADC mà không dựng lại cả tab.
function updateDiagnosticStatus(a){
  const put=(id,text)=>{
    const n=$(id);
    if(n)n.textContent=text
  };
  const results={idle:'Chưa kiểm tra',running:'Đang kiểm tra',complete:'Đã chạy hết giai điệu / mẫu thử',stopped:'Đã dừng',timeout:'Hết thời gian',error:'Lỗi PWM'};
  put('buzzerStatus',(a.testing?'Đang phát · còn '+Math.ceil(a.buzzerRemaining/1000)+' giây':(results[a.buzzerResult]||'Chưa kiểm tra'))+' · PWM '+(a.buzzerAttached?'OK':'Lỗi attach')+' · '+(a.buzzerHz||0)+' Hz · duty '+(a.buzzerDuty||0)+'/255 · nghe Buzzer thật');
  const steps=['Đỏ','Xanh lá','Xanh dương','Trắng','Đen','Lưới','Dải màu','Chữ và đường chéo'];
  put('tftStatus',a.hardware===1?'Mẫu '+(a.step+1)+'/8 · '+steps[a.step]+' · còn '+Math.ceil(a.remaining/1000)+' giây':a.lastTest===1?(results[a.hardwareResult]||'—')+' · kiểm tra bằng mắt':'Chưa kiểm tra trong phiên gần nhất');
  const keys=['Nhả nút','LEFT','UP','DOWN','RIGHT','OK'];
  const count=[0,1,2,3,4].filter(i=>a.keys&(1<<i)).length;
  put('keyStatus',a.hardware===2?'Đã nhận '+count+'/5 · còn '+Math.ceil(a.remaining/1000)+' giây':a.lastTest===2?(a.hardwareResult==='complete'?'Đã nhận đủ 5/5 nút':(results[a.hardwareResult]||'—')+' · '+count+'/5 nút'):'Chưa kiểm tra trong phiên gần nhất');
  put('adcStatus',a.lastTest===2?'ADC '+a.adc+' / 4095 · '+(keys[a.key]||'—')+(a.hardware===2?' (trực tiếp)':' (lần cuối)'):'ADC —');
  for(let i=0;i<5;i++){
    const done=a.lastTest===2&&(a.keys&(1<<i));
    put('keyCheck'+i,done?'Đã nhận · ADC '+a.keyADC[i]:'Chưa nhận')
  }
}
// Khóa yêu cầu poll chẩn đoán để không gửi chồng nhau.
let diagnosticBusy=false;
// Poll chẩn đoán riêng để không làm mất thao tác chỉnh âm lượng.
async function refreshDiagnostics(){
  if(diagnosticBusy||adminBusy||!adminToken||!['audio','hardware'].includes(adminTab)||document.hidden)return;
  diagnosticBusy=true;
  const epoch=adminEpoch;
  try{
    const a=await adminRequest('/admin/status').then(r=>r.json());
    if(epoch===adminEpoch&&!adminBusy){
      adminData=a;
      updateDiagnosticStatus(a)
    }
  }catch(e){
  }finally{
    diagnosticBusy=false
  }
}
setInterval(refreshDiagnostics,700);
// Lấy song song thông tin thiết bị và trạng thái Admin; loại phản hồi của phiên cũ.
async function adminLoad(){
  const epoch=adminEpoch;
  try{
    const [d,a]=await Promise.all([adminRequest('/device').then(r=>r.json()),adminRequest('/admin/status').then(r=>r.json())]);
    if(epoch!==adminEpoch)return;
    device=d;
    adminData=a;
    renderAdmin();
    $('adminStatus').textContent=''
  }catch(e){
    if(epoch===adminEpoch)$('adminStatus').textContent='Không đọc được ESP32'
  }
}
$('adminTabs').onclick=e=>{
  const t=e.target.closest('[data-tab]');
  if(t){
    adminTab=t.dataset.tab;
    renderAdmin()
  }
};
$('adminBtn').onclick=()=>{
  lockAdmin();
  adminTab='overview';
  $('adminStatus').textContent='';
  const d=$('adminDialog');
  if(!d.open)d.showModal();
  $('adminPassword').focus()
};
// Xác thực Admin, giải phóng ghế hiện tại và mở dashboard sau khi nhận token.
$('adminLogin').onsubmit=async e=>{
  e.preventDefault();
  const button=e.target.querySelector('button'),epoch=adminEpoch;
  button.disabled=true;
  try{
    const token=await request('/admin/login',{method:'POST',body:new URLSearchParams({password:$('adminPassword').value,cid})}).then(r=>r.text());
    if(epoch!==adminEpoch){
      request('/admin/logout',{method:'POST',body:new URLSearchParams({token})}).catch(()=>{
      });
      return
    }adminToken=token;
    adminMode=true;
    dropSeat('Đang quản trị');
    $('adminLogin').hidden=true;
    $('adminContent').hidden=false;
    $('adminDialog').classList.add('wide');
    await adminLoad()
  }catch(e){
    $('adminStatus').textContent=({'403':'Sai mật khẩu','429':'Chờ 2 giây rồi thử lại','503':'Chưa đặt ADMIN_PASSWORD (ít nhất 12 ký tự)'})[e.message]||'Không kết nối được ESP32'
  }finally{
    $('adminPassword').value='';
    button.disabled=false
  }
};
// Đóng Admin, hủy token phía ESP32; trang chơi xin lại ghế, /admin không xin.
$('adminClose').onclick=$('adminLogout').onclick=()=>$('adminDialog').close();
$('adminDialog').onclose=async()=>{
  const logout=adminToken?adminRequest('/admin/logout').catch(()=>{
  }):Promise.resolve();
  lockAdmin();
  await logout;
  if($('adminDialog').open)return;
  adminMode=adminOnly;
  blocked=false;
  joinError='';
  setSeatUI(adminOnly?'Chế độ quản trị':'Đang kết nối…');
  if(!adminOnly)join()
};
$('adminRefresh').onclick=adminLoad;
setInterval(()=>{
  if(adminToken&&!adminBusy&&['players','overview'].includes(adminTab)&&!$('confirmDialog').open)adminLoad()
},2000);
setSeatUI(adminOnly?'Chế độ quản trị':'Đang kết nối…');
if(adminOnly)$('adminBtn').click();
else setTimeout(join,0);
</script></body></html>
)WEBPAD";
