// Progressive Studio controls. Loaded as a classic script before the dashboard.
// No network runs until initStudio / an existing authenticated dashboard handler calls it.
const studioThemes = [
  ['emo_classic','Cổ điển','#ff83c8'],['warm_amber','Hổ phách','#ffb64d'],
  ['kawaii_sakura','Hoa anh đào','#ff96c9'],['cyber_mint','Bạc hà','#65f5cd'],
  ['matrix_pixel','Pixel','#59e85c'],['golden_sunset','Hoàng hôn','#ff9750'],
  ['ice_crystal','Băng pha lê','#91dcff'],['night_red','Đỏ đêm','#ff5867'],
];
const studioState = {
  music:null, alarms:[], editing:null, micBaseline:null, micDirty:false, pendingMicConfig:null,
  eyeDirty:false, subtitleBaseline:null,
  timerDeadline:0,timerTotal:0,timerConfirmed:0,recordStarted:0,recordLimit:0,recordConfirmed:0,
  volumeTimer:null,lastScenario:'',logs:[],logAuto:true,mediaSequence:0,mediaOpener:null,
  uploadJobs:[],uploadSelected:null,uploadBusy:false,uploadSequence:0,uploadAcks:new Map(),
  voiceLoadSeq:0,voiceOverview:null,voiceBusy:false,
};
function studioIcon(name) {
  const svg=document.createElementNS('http://www.w3.org/2000/svg','svg');
  svg.setAttribute('class','icon');svg.setAttribute('viewBox','0 0 24 24');svg.setAttribute('aria-hidden','true');
  const use=document.createElementNS(svg.namespaceURI,'use');use.setAttribute('href','#icon-'+name);svg.append(use);return svg;
}
function studioLabel(button,text,icon) {
  button.replaceChildren();if(icon)button.append(studioIcon(icon));button.append(document.createTextNode(text));
}
function studioReady() {return transportConnected && deviceOnline;}
function studioFormatTime(seconds) {
  const value=Math.max(0,Math.floor(Number(seconds)||0));
  return `${String(Math.floor(value/60)).padStart(2,'0')}:${String(value%60).padStart(2,'0')}`;
}
function renderStudioConnection() {
  const button=document.getElementById('quickScenarioBtn');
  button.disabled=!studioReady() || deviceCapabilities?.scenarios === false || !studioState.lastScenario;
  studioLabel(button,playingFamily ? 'Dừng kịch bản' : 'Chạy kịch bản gần nhất',playingFamily ? 'square':'play');
  document.getElementById('quickScenarioHint').textContent=studioState.lastScenario ? familyTitle(studioState.lastScenario) : 'Chọn một kịch bản trong thư viện.';
  if (deviceCapabilities?.music === false) document.getElementById('quickMusicBtn').disabled = true;
  document.querySelectorAll('#trackList [role=button]').forEach(el=>el.setAttribute('aria-disabled',String(!studioReady() || deviceCapabilities?.music === false)));
  const music=studioState.music;document.getElementById('musicStateLabel').textContent=!studioReady()?'Mất kết nối · trạng thái phát chưa xác nhận':!music?'Chưa có trạng thái trình phát':music.paused?'Đang tạm dừng':music.playing?'Đang phát':music.active?'Sẵn sàng tiếp tục':'Chưa phát nhạc';
  renderStudioTimer();
}
function renderStudioTelemetry() {
  const data=latestTelemetry;
  const battery=Number(data.batt), valid=Number.isFinite(battery)&&battery>=0&&battery<=100;
  const bar=document.getElementById('homeBatteryBar');bar.style.width=valid ? battery+'%' : '0%';
  bar.dataset.level=valid ? battery>50?'good':battery>=20?'warn':'low' : 'unknown';
  const theme=studioThemes.find(t=>t[0]===data.theme);
  const dot=document.getElementById('homeThemeDot');dot.style.background=theme?.[2] || '#8e8e93';
  document.getElementById('homePack').textContent=data.theme ? `Theme · ${data.theme}`:'Chưa chọn theme mắt';
  const free=Number(data.sd_free_mb), total=Number(data.sd_total_mb);
  document.getElementById('sdCapacityFree').textContent=data.sd_mounted===false ? 'Chưa gắn thẻ nhớ' : Number.isFinite(free) ? `${(free/1024).toLocaleString('vi-VN',{maximumFractionDigits:2})} GB còn trống`:'Chưa có dữ liệu dung lượng';
  const percent=document.getElementById('sdCapacityBar');
  const hasTotal=data.sd_mounted!==false&&Number.isFinite(free)&&Number.isFinite(total)&&total>0&&total>=free;
  percent.classList.toggle('hidden',!hasTotal);if(hasTotal)percent.value=(total-free)/total*100;
  document.getElementById('sdCapacityNote').textContent=hasTotal ? `Tổng ${(total/1024).toLocaleString('vi-VN',{maximumFractionDigits:2})} GB · đã dùng ${(total-free).toLocaleString('vi-VN')} MB`:'Thiết bị hiện chỉ cung cấp dung lượng còn trống, chưa có tổng dung lượng hoặc phân loại theo nhóm.';
  const memory=document.getElementById('memoryStats');memory.replaceChildren();
  for(const [name,key] of [['Heap còn trống','heap'],['PSRAM còn trống','psram']]) {
    const span=document.createElement('span');span.textContent=`${name}: ${Number.isFinite(Number(data[key])) ? (Number(data[key])/1024).toLocaleString('vi-VN',{maximumFractionDigits:0})+' KB':'—'}`;memory.append(span);
  }
  const note=document.createElement('small');note.textContent='Chưa có tổng RAM để tính phần trăm sử dụng.';memory.append(note);
}
function chooseTheme(id, draft = true) {
  studioState.eyeDirty=draft;
  document.getElementById('eyeThemeSel').value=id;
  document.querySelectorAll('.theme-swatch').forEach(button=>button.setAttribute('aria-pressed',String(button.dataset.theme===id)));
  if(draft)document.getElementById('eyeConfigStatus').textContent='Chưa áp dụng trên robot.';
}
function studioConfirmTheme(id) {
  if(!studioThemes.some(theme=>theme[0]===id))return;
  if(!studioState.eyeDirty)chooseTheme(id,false);
}
function configSaveMessage(label, data) {
  if(data?.persisted===true && data.persisted_scope==='mic_dsp')return 'Đã lưu thông số thu âm vào NVS. AEC áp dụng cho phiên hiện tại; lưu âm lượng loa chưa được xác minh.';
  return data?.persisted===true ? `Đã áp dụng & lưu ${label} vào NVS.` : `Đã áp dụng ${label}; firmware chưa xác nhận lưu NVS. Cần cập nhật firmware để xác minh.`;
}
function configBusy(id, busy) {
  const button=document.getElementById(id);
  if(busy && button.dataset.busy==='true')return false;
  button.dataset.busy=String(busy);renderConnection();return true;
}
function sendConfigRpc(command, params, generation) {
  const expected=Object.fromEntries(Object.entries(params).filter(([key])=>key!=='action'));
  const readCommand=command==='set_eye_theme'?'get_status':command;
  const readParams=command==='mic_debug'?{action:'get_config'}:command==='subtitle_config'?{action:'get'}:{};
  const failure=error=>({ok:false,error});
  const inspect=data=>{
    const missing=[],different=[];
    for(const [key,value] of Object.entries(expected)) {
      if(!data || !Object.hasOwn(data,key)){missing.push(key);continue;}
      const actual=data[key];
      if(key==='text_color' && typeof actual==='string' && actual.toLowerCase()===value.toLowerCase())continue;
      if(actual!==value)different.push(key);
    }
    return {missing,different};
  };
  const send=async()=>{
    if(generation!==connectionGeneration)return failure('Đã chuyển thiết bị.');
    const reply=await sendRpc(command,params,10000);
    if(generation!==connectionGeneration || !reply.ok)return reply;
    if(reply.data?.persisted===false)return failure('Robot không lưu được cấu hình vào NVS.');
    let state=inspect(reply.data);
    if(state.different.length)return failure('Robot trả cấu hình không khớp yêu cầu; chưa xác nhận áp dụng.');
    if(!state.missing.length)return reply;
    // Old firmware can acknowledge a command without echoing its applied values.
    // Read live state, but do not turn a readback into proof of a flash write.
    const readback=await sendRpc(readCommand,readParams,8000);
    if(generation!==connectionGeneration)return failure('Đã chuyển thiết bị.');
    if(!readback.ok)return failure('Đã gửi cấu hình nhưng chưa đọc lại được: '+(readback.error||'Robot chưa phản hồi.'));
    state=inspect(readback.data);
    if(state.different.length)return failure('Cấu hình đọc lại không khớp yêu cầu; chưa xác nhận áp dụng.');
    if(state.missing.length)return failure('Robot chưa trả đủ cấu hình để xác nhận áp dụng.');
    return {ok:true,data:{...readback.data,persisted:reply.data?.persisted===true?true:undefined,persisted_scope:reply.data?.persisted_scope}};
  };
  if(!transportConnected || !deviceOnline)return Promise.resolve(failure('Thiết bị chưa kết nối. Kiểm tra kết nối rồi thử lại.'));
  if(latestTelemetryAt && Date.now()-latestTelemetryAt<=45000)return send();
  // The rolled-back Worker may retain a dead device socket and report it online.
  return (async()=>{
    const probe=await sendRpc('get_status',{},4000);
    if(generation!==connectionGeneration)return failure('Đã chuyển thiết bị.');
    if(!probe.ok || !probe.data){setOnline(false);return failure('Chưa xác nhận robot đang kết nối: '+(probe.error||'Không có trạng thái mới.'));}
    setOnline(true);updateTelemetry(probe.data);
    return send();
  })();
}
function subtitleSnapshot() {
  return JSON.stringify([...document.querySelectorAll('[id^="subCfg"]')].filter(el=>el.matches('input,select')).map(el=>[el.id,el.type==='checkbox'?el.checked:el.value]));
}
function renderThemeSwatches() {
  const grid=document.getElementById('themeSwatches');grid.replaceChildren();
  for(const [id,label,color] of studioThemes) {
    const button=document.createElement('button');button.className='theme-swatch';button.dataset.theme=id;
    button.setAttribute('aria-label',`${label} (${id})`);button.setAttribute('aria-pressed',String(document.getElementById('eyeThemeSel').value===id));
    const eyes=document.createElement('span');eyes.className='theme-eyes';eyes.style.setProperty('--eye-color',color);eyes.setAttribute('aria-hidden','true');
    eyes.append(document.createElement('i'),document.createElement('i'));
    const text=document.createElement('span');text.textContent=label;button.append(eyes,text);button.onclick=()=>chooseTheme(id);grid.append(button);
  }
}
function playLastScenario() {
  if(playingFamily)return stopScenario();
  if(studioState.lastScenario)return playScenario({family:studioState.lastScenario},document.getElementById('quickScenarioBtn'));
}
function studioScenarioPlayed(family) {studioState.lastScenario=family;renderStudioConnection();}
function updateStudioMusic(data) {
  if(!data || typeof data!=='object')return;
  studioState.music={...(studioState.music||{}),...data};const state=studioState.music;
  const active=Boolean(state.playing&&!state.paused);
  for(const id of ['musicPlayPause','quickMusicBtn'])studioLabel(document.getElementById(id),active ? 'Tạm dừng':'Phát / Tiếp tục',active?'pause':'play');
  document.getElementById('musicStateLabel').textContent=state.paused ? 'Đang tạm dừng':state.playing ? 'Đang phát':state.active ? 'Sẵn sàng tiếp tục':'Chưa phát nhạc';
  document.getElementById('quickMusicHint').textContent=state.title || 'Chọn bài nhạc từ microSD.';
  document.querySelectorAll('#trackList .item').forEach(row=>row.classList.toggle('is-playing',Boolean(state.path)&&row.dataset.path===state.path&&Boolean(state.active||state.playing)));
  if(Number.isFinite(Number(state.volume_pct))&&!studioState.volumeTimer)setStudioVolume(Number(state.volume_pct));
}
async function toggleMusic() {
  if(!studioReady())return toast('Kết nối Deskbot để điều khiển nhạc.');
  if(!studioState.music) {
    const generation=connectionGeneration;const result=await sendRpc('jukebox',{action:'status'});
    if(generation!==connectionGeneration)return;
    if(!result.ok)return toast(result.error || 'Không đọc được trình phát.');
    updateStudioMusic(result.data);
  }
  const state=studioState.music;
  if(!state?.path && !state?.title) {navigate('music');return toast('Chọn một bài nhạc trong thư viện để bắt đầu.');}
  return jukeboxAction(state.playing&&!state.paused ? 'pause':'resume');
}
function setStudioVolume(value) {
  const volume=Math.round(Math.max(10,Math.min(100,value)));
  for(const id of ['jbVol','homeVolume'])document.getElementById(id).value=String(volume);
  for(const id of ['jbVolValue','homeVolumeValue'])document.getElementById(id).textContent=volume+'%';
}
function syncVolumeInput(input) {setStudioVolume(Number(input.value));}
function scheduleVolume(input) {
  setStudioVolume(Number(input.value));clearTimeout(studioState.volumeTimer);
  const generation=connectionGeneration,value=Number(input.value);
  studioState.volumeTimer=setTimeout(()=>{studioState.volumeTimer=null;if(generation===connectionGeneration&&studioReady())jukeboxAction('volume',{volume_pct:value});},300);
}
function renderSdBreadcrumb() {
  const nav=document.getElementById('sdBreadcrumb');nav.replaceChildren();
  const parts=document.getElementById('sdPath').value.replace(/^\/+|\/+$/g,'').split('/').filter(Boolean);
  for(let i=-1;i<parts.length;i++) {
    if(i>=0)nav.append(studioIcon('chevron-right'));
    const button=document.createElement('button');button.textContent=i<0 ? '/':parts[i];button.dataset.deviceAction='';
    button.disabled=!studioReady();button.onclick=()=>jumpSd(parts.slice(0,i+1).join('/'));nav.append(button);
  }
}
async function openMediaPicker() {
  studioState.mediaOpener=document.activeElement;const dialog=document.getElementById('mediaPicker');
  if(typeof dialog.showModal==='function')dialog.showModal();else dialog.setAttribute('open','');
  await loadMediaPicker('media/gifs');
}
function closeMediaPicker() {
  studioState.mediaSequence++;const dialog=document.getElementById('mediaPicker');
  if(typeof dialog.close==='function')dialog.close();else dialog.removeAttribute('open');
  studioState.mediaOpener?.focus?.();
}
async function loadMediaPicker(path) {
  const sequence=++studioState.mediaSequence,generation=connectionGeneration;
  document.getElementById('mediaPickerPath').textContent=path;
  listState('mediaPickerList','Đang mở thư mục…');
  const result=await sendRpc('sd_list',{path,max_items:120});
  if(sequence!==studioState.mediaSequence||generation!==connectionGeneration)return;
  if(!result.ok)return listState('mediaPickerList','Không đọc được thư mục',result.error || '',true);
  const box=document.getElementById('mediaPickerList');box.replaceChildren();
  const items=(Array.isArray(result.data?.items)?result.data.items:[]).filter(item=>item.dir || /\.(gif|bin)$/i.test(item.name));
  if(path!=='media/gifs'&&path!=='media/wallpapers') {
    const up=document.createElement('button');studioLabel(up,'Thư mục cha','arrow-left');up.onclick=()=>loadMediaPicker(path.split('/').slice(0,-1).join('/'));box.append(up);
  }
  for(const item of items) {
    const button=document.createElement('button');button.className='media-choice';studioLabel(button,String(item.name),item.dir?'folder':'image');
    button.onclick=()=>{
      const full=path.replace(/\/+$/,'')+'/'+item.name;
      if(item.dir)return loadMediaPicker(full);
      document.getElementById('mediaPath').value=full.replace(/^media\//,'');closeMediaPicker();toast('Đã chọn ảnh. Nhấn Hiển thị để áp dụng lên robot.');
    };box.append(button);
  }
  if(!items.length)listState('mediaPickerList','Chưa có GIF hoặc hình nền','Thêm file vào thư mục này trong mục Tài nguyên.');
}
function chooseTimerPreset(minutes,button) {
  document.getElementById('tmMin').value=String(minutes);
  document.querySelectorAll('.timer-presets button').forEach(el=>el.setAttribute('aria-pressed',String(el===button)));
}
function updateStudioScheduler(data) {
  if(!data)return;
  studioState.alarms=Array.isArray(data.alarms)?data.alarms:[];
  if(Number.isFinite(Number(data.timer_sec))) {
    const seconds=Math.max(0,Number(data.timer_sec));studioState.timerDeadline=Date.now()+seconds*1000;
    studioState.timerTotal=Math.max(studioState.timerTotal,seconds);studioState.timerConfirmed=Date.now();
  }
  const enabled=studioState.alarms.filter(a=>a.enabled).sort((a,b)=>String(a.time).localeCompare(String(b.time)));
  // Use the reported local time; do not assume the browser shares the robot timezone.
  const time=String(data.local_time || '').match(/(\d{2}):(\d{2}):\d{2}/)?.[0]?.slice(0,5);
  const next=enabled.find(a=>time&&a.time>=time)||enabled[0];
  document.getElementById('quickAlarmHint').textContent=next ? `${next.time} · ${next.label || 'Báo thức'} (lịch đang bật)`:'Chưa có báo thức đang bật.';
  renderStudioTimer();
}
function renderStudioTimer() {
  const valid=studioReady()&&studioState.timerConfirmed&&Date.now()-studioState.timerConfirmed<45000;
  const seconds=Math.max(0,Math.ceil((studioState.timerDeadline-Date.now())/1000));
  document.getElementById('timerCountdown').textContent=valid ? studioFormatTime(seconds):'--:--';
  document.getElementById('timerStatus').textContent=!studioReady() ? 'Kết nối Deskbot để đọc hẹn giờ.' : !studioState.timerConfirmed ? 'Chưa có hẹn giờ được xác nhận.' : !valid ? 'Cần đọc lại trạng thái hẹn giờ.' : seconds>0 ? 'Ước tính từ hẹn giờ đã được robot xác nhận.':'Chưa có hẹn giờ đang chạy.';
  document.getElementById('timerRing').style.setProperty('--timer-progress',valid&&studioState.timerTotal>0 ? `${Math.min(100,seconds/studioState.timerTotal*100)}%`:'0%');
}
function chooseAlarmKind(kind) {
  document.getElementById('alKind').value=kind;
  document.querySelectorAll('[data-kind]').forEach(button=>button.setAttribute('aria-pressed',String(button.dataset.kind===kind)));
}
function editStudioAlarm(alarm) {
  studioState.editing={...alarm};
  const [hour,minute]=String(alarm.time).split(':');document.getElementById('alHour').value=String(Number(hour));document.getElementById('alMin').value=String(Number(minute));
  chooseAlarmKind(typeof alarm.kind==='number' ? ['alarm','reminder','relax'][alarm.kind] || 'alarm':alarm.kind || 'alarm');
  for(const [id,key] of [['alLabel','label'],['alSound','sound'],['alScen','scenario']])document.getElementById(id).value=alarm[key] || '';
  document.getElementById('alarmEditing').textContent=`Đang sửa lịch #${alarm.id}. Lưu sẽ cập nhật đúng lịch này.`;
  document.getElementById('cancelAlarmEdit').classList.remove('hidden');document.getElementById('alHour').focus();
}
function cancelAlarmEdit() {
  studioState.editing=null;document.getElementById('alarmEditing').textContent='';document.getElementById('cancelAlarmEdit').classList.add('hidden');
}
function renderStudioAlarmCard(alarm) {
  const row=document.createElement('article');row.className='item alarm-card';
  const info=document.createElement('div'),time=document.createElement('strong');time.className='alarm-time mono';time.textContent=alarm.time;
  const label=document.createElement('h3');label.textContent=alarm.label||'Báo thức';
  const type=typeof alarm.kind==='number'?['Báo thức','Nhắc việc','Thư giãn'][alarm.kind]:({alarm:'Báo thức',reminder:'Nhắc việc',relax:'Thư giãn'}[alarm.kind]);
  const state=document.createElement('span');state.className='pill';state.textContent=`${type || 'Báo thức'} · ${alarm.enabled?'Đang bật':'Đã tắt'}`;
  const meta=document.createElement('p');meta.className='mono stat-sub';meta.textContent=[alarm.sound,alarm.scenario].filter(Boolean).join(' · ');
  info.append(time,label,state,meta);
  const actions=document.createElement('div');actions.className='row';
  const edit=document.createElement('button');studioLabel(edit,'Sửa','pencil');edit.onclick=()=>editStudioAlarm(alarm);
  const del=document.createElement('button');del.className='danger';del.dataset.deviceAction='';studioLabel(del,'Xóa','trash-2');
  del.onclick=async()=>{const generation=connectionGeneration;const result=await sendRpc('alarm',{action:'delete',id:alarm.id});if(generation!==connectionGeneration)return;if(result.ok)loadAlarms();else toast(result.error || 'Chưa xóa được lịch.');};
  actions.append(edit,del);row.append(info,actions);return row;
}
async function loadAlarmChoices() {
  const generation=connectionGeneration;
  const [sounds,families]=await Promise.all([sendRpc('sd_list',{path:'sounds/alarms',max_items:120}),sendRpc('list_scenarios',{category:'all',tag:''})]);
  if(generation!==connectionGeneration)return;
  const list=document.getElementById('alarmSounds');list.replaceChildren();
  if(sounds.ok)for(const item of sounds.data?.items || [])if(!item.dir&&/\.(ogg|wav)$/i.test(item.name)) {const option=document.createElement('option');option.value='alarms/'+item.name;list.append(option);}
  const scenarios=document.getElementById('alarmScenarios');scenarios.replaceChildren();
  if(families.ok)for(const family of families.data?.sd_families || []) {const option=document.createElement('option');option.value=family.family;option.label=familyTitle(family.family);scenarios.append(option);}
  toast(sounds.ok&&families.ok ? 'Đã nạp lựa chọn từ microSD. Bạn vẫn có thể nhập đường dẫn riêng.':'Một số lựa chọn chưa tải được. Bạn vẫn có thể nhập thủ công.');
}
async function previewAlarmSound() {
  const path=document.getElementById('alSound').value.trim();if(!path)return toast('Chọn âm thanh trên microSD trước.');
  const result=await sendRpc('mic_debug',{action:'play',path:'sounds/'+path.replace(/^(sounds\/)?/,''),volume_pct:Number(document.getElementById('jbVol').value)});
  toast(result.ok ? 'Đang nghe thử trên loa Deskbot.':result.error || 'Chưa phát được âm thanh.');
}
function studioMicSnapshot() {
  return JSON.stringify([...document.querySelectorAll('#micCfgMode,#micCfgGain1,#micCfgGain2,#micCfgRefGain,#micCfgDigGain,#micCfgGateDb,#micCfgSpkVol,#micCfgHpf,#micCfgGate,#micCfgLimiter,#micCfgAec')].map(el=>[el.id,el.type==='checkbox'?el.checked:el.value]));
}
function updateMicDirty() {
  studioState.micDirty=studioState.micBaseline!==null&&studioMicSnapshot()!==studioState.micBaseline;
  document.getElementById('micDirtyBadge').classList.toggle('hidden',!studioState.micDirty);
}
function studioMicApplied() {studioState.micBaseline=studioMicSnapshot();studioState.micDirty=false;document.getElementById('micDirtyBadge').classList.add('hidden');}
function renderStudioMic(data) {
  const chips=document.getElementById('micDiagnosticChips');chips.replaceChildren();
  for(const [label,value,bad] of [['SR',data.measured_sr ?? data.sample_rate,false],['Mode',data.mic_mode,false],['DC',data.dc_offset,false],['MicClips',data.mic_clips ?? 0,Number(data.mic_clips)>0],['RefClips',data.ref_clips ?? 0,Number(data.ref_clips)>0],['Drops',data.ring_drops ?? 0,Number(data.ring_drops)>0]]) {
    const chip=document.createElement('span');chip.className='diagnostic-chip'+(bad?' is-alert':'');chip.textContent=`${label}: ${value ?? '—'}`;chips.append(chip);
  }
  for(const [id,key] of [['mic1Bar','mic1_dbfs'],['mic2Bar','mic2_dbfs'],['micBar','mic_dbfs'],['refBar','ref_dbfs']]) {
    const value=Math.max(-60,Math.min(0,Number(data[key] ?? -60)));document.getElementById(id).setAttribute('aria-valuenow',String(value));
  }
  studioState.recordStarted=data.recording ? Date.now()-Number(data.elapsed_ms || 0):0;
  studioState.recordLimit=Number(data.duration_limit_sec || 15);studioState.recordConfirmed=Date.now();renderStudioRecordClock();
}
function renderStudioRecordClock() {
  const fresh=studioReady()&&studioState.recordStarted&&Date.now()-studioState.recordConfirmed<5000;
  document.getElementById('micRecordClock').textContent=fresh ? `${studioFormatTime(Math.min(studioState.recordLimit,(Date.now()-studioState.recordStarted)/1000))} / ${studioFormatTime(studioState.recordLimit)}`:'--:-- / --:--';
  document.getElementById('micRecordClock').classList.toggle('is-recording',Boolean(fresh));
}
async function studioCopy(text,button) {
  try {await navigator.clipboard.writeText(text);if(button){const original=button.textContent;studioLabel(button,'Đã sao chép','check');setTimeout(()=>studioLabel(button,original,'copy'),1800);}toast('Đã sao chép.');}
  catch {toast('Trình duyệt chưa cho phép sao chép. Bạn có thể chọn và sao chép nội dung bên cạnh.');}
}
function copyMcpConfig(button) {
  const config={action:'status'};
  return studioCopy(JSON.stringify({tool:'self.deskbot.cloud_bridge',arguments:config},null,2),button);
}
function addStudioLog(line,level) {
  const inferred=level || (/không thể|thất bại|lỗi|failed|error|timeout/i.test(line)?'error':/đóng|ngắt|cũ|offline|cảnh báo/i.test(line)?'warn':/rpc|lệnh|staged|sd_pull|sd_push/i.test(line)?'command':'success');
  studioState.logs.unshift({at:new Date().toISOString(),text:String(line),level:inferred});studioState.logs.length=Math.min(50,studioState.logs.length);renderStudioLogs();
}
function renderStudioLogs() {
  const box=document.getElementById('logBox');if(!box)return;
  const scrollTop=box.scrollTop;const filter=document.getElementById('logFilter').value;box.replaceChildren();
  const records=studioState.logs.filter(record=>filter==='all'||record.level===filter);
  for(const record of records) {
    const row=document.createElement('div');row.className='item log-'+record.level;
    const time=document.createElement('time');time.dateTime=record.at;time.textContent=new Date(record.at).toLocaleTimeString('vi-VN');
    const text=document.createElement('span');text.textContent=record.text;row.append(time,text);box.append(row);
  }
  box.scrollTop=studioState.logAuto?0:scrollTop;
}
function toggleLogScroll(button) {studioState.logAuto=!studioState.logAuto;button.setAttribute('aria-pressed',String(studioState.logAuto));button.textContent='Tự cuộn: '+(studioState.logAuto?'Bật':'Tắt');}
function exportStudioLog() {
  const text=studioState.logs.slice().reverse().map(r=>`${r.at} [${r.level}] ${r.text}`).join('\n');
  const url=URL.createObjectURL(new Blob([text],{type:'text/plain;charset=utf-8'}));
  const anchor=document.createElement('a');anchor.href=url;anchor.download='deskbot-log-'+new Date().toISOString().slice(0,10)+'.txt';anchor.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
}
function studioHasDeviceDraft() {
  return studioState.eyeDirty || studioState.micDirty ||
    subtitleSnapshot() !== studioState.subtitleBaseline ||
    Boolean(studioState.editing) || studioState.uploadJobs.some(job => /queued|uploading|writing|staging/.test(job.status)) ||
    Boolean(studioState.voiceDeviceDirty);
}

function resetStudioDevice() {
  studioState.eyeDirty=false;
  if (document.getElementById('mediaPicker').hasAttribute('open')) closeMediaPicker();
  studioState.voiceLoadSeq++;
  studioState.voiceConfigDevice = '';
  studioState.voiceDeviceDirty = false;
  for (const field of document.querySelectorAll('input[id^="vgDev"], select[id^="vgDev"]')) {
    if (field.tagName === 'SELECT') field.selectedIndex = 0; else field.value = field.defaultValue;
  }
  document.getElementById('vgDeviceBanner').classList.add('hidden');
  document.getElementById('vgDevUsageText').textContent = '-- / -- phút';
  document.getElementById('vgDevBar').style.width = '0%';
  resetGraphicsV2Device();
  applySubtitleConfigToForm({ enabled:true, translate_to_vi:false, font_family:'flash',
    font_size:20, display_mode:'wrap', scroll_speed:40, text_color:'#FFFFFF', bg_opacity:170, sd_fonts:[] });
  studioState.subtitleBaseline=subtitleSnapshot();
  updateSubtitlePreview();
  chooseTheme('emo_classic',false);document.getElementById('eyeConfigStatus').textContent='Đang chờ cấu hình từ robot.';
  for(const id of ['eyeApplyBtn','subtitleSaveBtn','saveMicConfigButton'])document.getElementById(id).dataset.busy='false';
  clearTimeout(studioState.volumeTimer);studioState.volumeTimer=null;studioState.music=null;studioState.alarms=[];studioState.lastScenario='';
  studioState.timerConfirmed=0;studioState.timerTotal=0;studioState.timerDeadline=0;studioState.recordStarted=0;
  studioState.micBaseline=null;studioState.micDirty=false;
  for (const field of document.querySelectorAll('input[id^="micCfg"],select[id^="micCfg"]')) {
    if (field.type === 'checkbox') field.checked = field.defaultChecked;
    else if (field.tagName === 'SELECT') field.selectedIndex = Math.max(0, [...field.options].findIndex(option => option.defaultSelected));
    else field.value = field.defaultValue;
  }
  studioState.micBaseline=studioMicSnapshot();updateMicDirty();cancelAlarmEdit();
  for (const id of ['alHour','alMin','alLabel','alSound','alScen']) {
    const field = document.getElementById(id);
    field.value = field.defaultValue;
  }
  document.getElementById('alarmSounds').replaceChildren();
  document.getElementById('alarmScenarios').replaceChildren();
  chooseAlarmKind('alarm');
  studioState.uploadSequence++;cancelStudioUploads('Đã đổi hoặc kết nối lại thiết bị.');
  document.getElementById('quickMusicHint').textContent='Đang chờ trạng thái trình phát.';document.getElementById('quickAlarmHint').textContent='Mở Báo thức để xem lịch.';
  renderStudioTelemetry();renderStudioConnection();
}
function initStudio() {
  document.querySelectorAll('input[id^="vgDev"], select[id^="vgDev"]').forEach(field => {
    field.addEventListener('input', () => { if (studioState.voiceConfigDevice) studioState.voiceDeviceDirty = true; });
  });
  studioState.subtitleBaseline=subtitleSnapshot();
  renderThemeSwatches();document.getElementById('eyeThemeSel').addEventListener('change',()=>chooseTheme(document.getElementById('eyeThemeSel').value));
  document.querySelectorAll('[id^="micCfg"]').forEach(el=>{if(el.matches('input,select')){el.addEventListener('input',updateMicDirty);el.addEventListener('change',updateMicDirty);}});
  studioState.micBaseline=studioMicSnapshot();
  const endpoints=document.querySelectorAll('#endpointBlock dd');
  endpoints.forEach(dd=>{const text=dd.textContent;const button=document.createElement('button');studioLabel(button,'Sao chép','copy');button.onclick=()=>studioCopy(text,button);dd.append(button);});
  document.getElementById('mediaPicker').addEventListener('cancel',event=>{event.preventDefault();closeMediaPicker();});
  const dock=document.getElementById('sectionDock');document.getElementById('tab-home').append(dock);
  renderStudioTelemetry();renderStudioConnection();
  setInterval(()=>{renderStudioTimer();renderStudioRecordClock();},1000);
  setInterval(()=>{if(studioReady()&&document.getElementById('tab-rtc').classList.contains('active')&&!document.hidden)refreshStudioScheduler();},15000);
}
async function refreshStudioScheduler() {
  const generation=connectionGeneration,result=await sendRpc('alarm',{action:'list'});
  if(generation===connectionGeneration&&result.ok)updateStudioScheduler(result.data);
}

function renderStudioQueue() {
  const box=document.getElementById('uploadQueue');box.replaceChildren();
  const labels={preparing:'Đang chuyển đổi',ready:'Sẵn sàng',uploading:'Đang tải lên cloud',waiting:'Chờ robot xác nhận ghi SD',done:'Đã ghi xong trên SD',error:'Thất bại',cancelled:'Đã hủy'};
  for(const job of studioState.uploadJobs) {
    const row=document.createElement('div');row.className='upload-job'+(job.id===studioState.uploadSelected?' selected':'');
    const choose=document.createElement('button');choose.className='upload-job-name';choose.textContent=job.name || job.file.name;
    choose.disabled=studioState.uploadBusy||job.status==='preparing';choose.onclick=()=>selectStudioUpload(job.id);
    const state=document.createElement('span');state.className='job-state';state.dataset.state=job.status;state.textContent=labels[job.status] || job.status;
    const detail=document.createElement('small');detail.textContent=job.error || job.dst || '';
    row.append(choose,state,detail);
    if(job.status==='uploading') {
      const progress=document.createElement('progress');progress.max=100;progress.setAttribute('aria-label','Tiến độ truyền '+job.file.name+' lên cloud');
      if(Number.isFinite(job.percent))progress.value=job.percent;
      row.append(progress);
      if(Number.isFinite(job.percent)){const text=document.createElement('small');text.textContent=Math.round(job.percent)+'% đã truyền lên cloud';row.append(text);}
    }
    const remove=document.createElement('button');remove.className='job-remove';remove.setAttribute('aria-label','Bỏ '+job.file.name+' khỏi hàng đợi');remove.append(studioIcon('x'));
    remove.disabled=studioState.uploadBusy||job.status==='preparing';remove.onclick=()=>{
      studioState.uploadJobs=studioState.uploadJobs.filter(item=>item.id!==job.id);
      if(studioState.uploadSelected===job.id){studioState.uploadSelected=null;stagedPayload=null;document.getElementById('conversionPreview').classList.add('hidden');}
      renderStudioQueue();
    };row.append(remove);box.append(row);
  }
}
function selectStudioUpload(id) {
  const job=studioState.uploadJobs.find(item=>item.id===id);if(!job)return;
  studioState.uploadSelected=id;stagedPayload=job.bytes ? {bytes:job.bytes,name:job.name}:null;
  document.getElementById('dstPath').value=job.dst || '';document.getElementById('convPreset').value=job.preset;
  const figure=document.getElementById('conversionPreview');figure.classList.toggle('hidden',!job.preview);
  if(job.preview) {
    const canvas=document.getElementById('conversionCanvas');canvas.width=job.preview.width;canvas.height=job.preview.height;
    canvas.getContext('2d').drawImage(job.preview,0,0);
    document.getElementById('conversionCaption').textContent=job.preset==='raw'?'Khung ảnh đầu tiên · file gốc được giữ nguyên':`${canvas.width} × ${canvas.height} · ${job.preset==='wall466'?'mask tròn, nền đen':'RGBA'} · ảnh được đặt vừa khung, không kéo méo`;
  }
  renderStudioQueue();
}
async function prepareStudioUpload(file,preset) {
  if(Number(file.size)>32*1024*1024)throw Error('File vượt giới hạn staging 32 MB.');
  const base=file.name.replace(/\.[^.]+$/,'').replace(/[^a-zA-Z0-9_-]/g,'_').toLowerCase();
  const image=/\.(png|jpe?g|gif)$/i.test(file.name);
  let bitmap=null,canvas=null;
  try {
    if(preset!=='raw'||image) {
      try {bitmap=await createImageBitmap(file);
      const dim=preset==='raw'?Math.min(466,Math.max(bitmap.width,bitmap.height)):preset==='wall466'?466:preset==='eye120'?120:64;
      canvas=document.createElement('canvas');canvas.width=dim;canvas.height=dim;
      const context=canvas.getContext('2d');if(!context)throw Error('Trình duyệt không tạo được ảnh xem trước.');
      context.clearRect(0,0,dim,dim);
      if(preset==='wall466'){context.fillStyle='#000';context.fillRect(0,0,dim,dim);context.save();context.beginPath();context.arc(dim/2,dim/2,dim/2,0,Math.PI*2);context.clip();}
      const scale=Math.min(dim/bitmap.width,dim/bitmap.height),w=bitmap.width*scale,h=bitmap.height*scale;
      context.drawImage(bitmap,(dim-w)/2,(dim-h)/2,w,h);if(preset==='wall466')context.restore();
      } catch(error) {if(preset!=='raw')throw error;canvas=null;}
    }
    if(preset==='raw') {
      const bytes=await file.arrayBuffer();
      const folder=/\.(ogg|wav)$/i.test(file.name)?'music/lofi/':/\.dbs$/i.test(file.name)?'scenarios/custom/':/\.bin$/i.test(file.name)?'media/sprites/':'media/gifs/meme/';
      return {bytes,name:file.name,dst:folder+file.name,preview:canvas};
    }
    if(!image)throw Error('Chọn PNG/JPG/GIF để chuyển đổi ảnh LVGL9.');
    const bytes=encodeLvgl9Bin(canvas.getContext('2d').getImageData(0,0,canvas.width,canvas.height),preset!=='wall466');
    const folder=preset==='wall466'?'media/wallpapers/':preset==='eye120'?'media/eyes/overlays/':'media/sprites/';
    return {bytes,name:base+'.bin',dst:folder+base+'.bin',preview:canvas};
  } finally {bitmap?.close?.();}
}
async function handleStudioFile(file) {
  if(!file)return;
  if(studioState.uploadBusy)return toast('Chờ hàng đợi hiện tại hoàn tất trước khi thêm file.');
  if(studioState.uploadJobs.length>=20)return toast('Mỗi hàng đợi tối đa 20 file.');
  const reserved=studioState.uploadJobs.reduce((total,job)=>total+(job.bytes?.byteLength || Number(job.file.size) || 0),0);
  if(reserved+(Number(file.size)||0)>64*1024*1024)return toast('Hàng đợi giới hạn 64 MB để trình duyệt hoạt động ổn định.');
  const sequence=studioState.uploadSequence;
  const job={id:crypto.randomUUID(),file,preset:document.getElementById('convPreset').value,status:'preparing',percent:null};
  studioState.uploadJobs.push(job);renderStudioQueue();
  try {
    Object.assign(job,await prepareStudioUpload(file,job.preset));
    if(sequence!==studioState.uploadSequence){job.status='cancelled';renderStudioQueue();return;}
    job.status='ready';selectStudioUpload(job.id);
    document.getElementById('uploadInfo').textContent=`Sẵn sàng: ${job.name} (${job.bytes.byteLength.toLocaleString('vi-VN')} byte)`;
  } catch(error) {job.status='error';job.error=error.message;stagedPayload=null;renderStudioQueue();toast('Không chuẩn bị được file: '+error.message);}
}
async function queueStudioFiles(files) {for(const file of Array.from(files || []))await handleStudioFile(file);}
async function reconvertSelectedUpload() {
  const job=studioState.uploadJobs.find(item=>item.id===studioState.uploadSelected);if(!job||studioState.uploadBusy)return;
  const preset=document.getElementById('convPreset').value,sequence=studioState.uploadSequence;
  job.status='preparing';job.error='';stagedPayload=null;renderStudioQueue();
  try {Object.assign(job,await prepareStudioUpload(job.file,preset));if(sequence!==studioState.uploadSequence)return;job.preset=preset;job.status='ready';selectStudioUpload(job.id);}
  catch(error){job.status='error';job.error=error.message;document.getElementById('conversionPreview').classList.add('hidden');renderStudioQueue();toast(error.message);}
}
function uploadStudioBytes(url,bytes,job) {
  return new Promise((resolve,reject)=>{
    const xhr=new XMLHttpRequest();job.xhr=xhr;xhr.open('POST',url);xhr.withCredentials=true;xhr.responseType='json';xhr.timeout=120000;
    xhr.upload.onprogress=event=>{job.percent=event.lengthComputable&&event.total>0?event.loaded/event.total*100:null;renderStudioQueue();};
    xhr.onload=()=>{let body=xhr.response;try{if(typeof body!=='object')body=JSON.parse(xhr.responseText);}catch{reject(Error('Cloud trả phản hồi không hợp lệ.'));return;}resolve({ok:xhr.status>=200&&xhr.status<300,status:xhr.status,data:body});};
    xhr.onabort=()=>reject(Error('Đã hủy truyền file.'));
    xhr.onerror=()=>reject(Error('Không tải được file. Kiểm tra kết nối rồi thử lại.'));
    xhr.ontimeout=()=>reject(Error('Hết thời gian truyền file lên cloud.'));
    xhr.send(bytes);
  });
}
function studioUploadAck(message) {
  const pending=studioState.uploadAcks.get(message.file_id);
  if(!pending)return studioState.uploadJobs.some(job=>job.dst===message.dst_path);
  if(message.dst_path!==pending.job.dst)return true;
  clearTimeout(pending.timer);studioState.uploadAcks.delete(message.file_id);
  if(message.ok){pending.job.status='done';pending.job.error='';}else{pending.job.status='error';pending.job.error=message.error || 'Robot không ghi được file.';}
  renderStudioQueue();toast(message.ok ? `Deskbot đã ghi xong ${message.dst_path}` : `Ghi file thất bại: ${message.error || message.dst_path}`);pending.resolve({ok:Boolean(message.ok),error:message.error});return true;
}
function cancelStudioUploads(reason) {
  for(const pending of studioState.uploadAcks.values()){clearTimeout(pending.timer);pending.resolve({ok:false,error:reason});}
  studioState.uploadAcks.clear();
  for(const job of studioState.uploadJobs)if(!['done','error'].includes(job.status)){job.status='cancelled';job.error=reason;job.xhr?.abort?.();}
  renderStudioQueue();
}
async function runStudioUploadQueue() {
  if(studioState.uploadBusy)return;
  if(!studioReady())return toast('Kết nối Deskbot trước khi tải file.');
  const selected=studioState.uploadJobs.find(job=>job.id===studioState.uploadSelected);
  if(selected&&selected.status==='ready')selected.dst=document.getElementById('dstPath').value.trim();
  const jobs=studioState.uploadJobs.filter(job=>job.status==='ready');
  if(!jobs.length)return toast('Hãy chọn file trước.');
  if(jobs.some(job=>!job.dst))return toast('Nhập đường dẫn đích trên SD.');
  if(new Set(jobs.map(job=>job.dst)).size!==jobs.length)return toast('Các file trong hàng đợi cần đường dẫn đích khác nhau.');
  const target=activeDevice,generation=connectionGeneration,button=document.getElementById('uploadButton');
  studioState.uploadBusy=true;button.dataset.busy='true';for(const id of ['filePick','convPreset','dstPath'])document.getElementById(id).disabled=true;renderConnection();renderStudioQueue();
  try {
    for(const job of jobs) {
      if(generation!==connectionGeneration||!studioReady())break;
      job.status='uploading';job.percent=null;renderStudioQueue();
      let ack;
      try {
        const response=await uploadStudioBytes(`/api/device/${encodeURIComponent(target)}/stage?dst=${encodeURIComponent(job.dst)}`,job.bytes,job);
        if(generation!==connectionGeneration||!studioReady()){job.status='cancelled';break;}
        const data=response.data;if(!response.ok||!data?.ok)throw Error(data?.error || `Lỗi tải lên cloud (${response.status}).`);
        if(typeof data.file_id!=='string'||typeof data.dst_path!=='string')throw Error('Thông tin staging không hợp lệ.');
        job.dst=data.dst_path;job.fileId=data.file_id;
        job.status='waiting';renderStudioQueue();
        const ackPromise=new Promise(resolve=>{
          const timer=setTimeout(()=>{studioState.uploadAcks.delete(job.fileId);resolve({ok:false,error:'Hết thời gian chờ robot xác nhận ghi SD.'});},120000);
          studioState.uploadAcks.set(job.fileId,{job,resolve,timer});
        });
        const result=await sendRpc('sd_pull',{file_id:data.file_id,dst_path:data.dst_path,sha256:data.sha256,size:data.size});
        if(!result.ok){const pending=studioState.uploadAcks.get(job.fileId);if(pending){clearTimeout(pending.timer);pending.resolve({ok:false,error:result.error});studioState.uploadAcks.delete(job.fileId);}}
        if(result.ok)toast(`Đã gửi ${job.name}. Đang chờ xác nhận ghi file.`);
        ack=await ackPromise;
        if(generation!==connectionGeneration)break;
        if(!ack.ok)throw Error(ack.error || 'Chưa ghi được file trên SD.');
        job.status='done';renderStudioQueue();
      } catch(error) {
        if(generation!==connectionGeneration)break;
        job.status=studioReady()?'error':'cancelled';job.error=error.message;renderStudioQueue();toast(error.message);
        if(!studioReady())break;
      }
    }
  } finally {studioState.uploadBusy=false;delete button.dataset.busy;for(const id of ['filePick','convPreset','dstPath'])document.getElementById(id).disabled=false;renderStudioQueue();renderConnection();}
}

function vgFormatMinutes(sec) {
  const m = Math.max(0, Number(sec) || 0) / 60;
  return m.toLocaleString('vi-VN', { minimumFractionDigits: m > 0 && m < 10 ? 1 : 0, maximumFractionDigits: 1 });
}

function vgSetMeter(barId, usedSec, limitSec) {
  const bar = document.getElementById(barId);
  if (!bar) return;
  const pct = limitSec > 0 ? Math.min(100, Math.max(0, Math.round((Number(usedSec) || 0) / limitSec * 100))) : 0;
  bar.style.width = pct + '%';
  bar.setAttribute('aria-valuenow', String(pct));
  bar.classList.toggle('warn', pct >= 75 && pct < 95);
  bar.classList.toggle('clip', pct >= 95);
}

function vgFormatTime(unixSec) {
  const n = Number(unixSec);
  if (!Number.isFinite(n) || n <= 0) return '—';
  try {
    return new Date(n * 1000).toLocaleString('vi-VN', { hour: '2-digit', minute: '2-digit', second: '2-digit', day: '2-digit', month: '2-digit' });
  } catch { return String(unixSec); }
}

function vgIsErrorReason(reason) {
  const r = String(reason || '').toLowerCase();
  return r.startsWith('provider_') || r === 'ping_timeout' || r.startsWith('ws_err_') || r.includes('error') || r.includes('quota') || r.includes('invalid') || r.includes('disabled') || r.includes('revoked');
}

function vgReasonLabel(reason) {
  const r = String(reason || 'client_close');
  if (r === 'provider_billing_depleted') return 'Hết credit / vấn đề thanh toán Gemini';
  if (r === 'provider_auth_failed') return 'Lỗi xác thực Gemini API';
  if (r === 'provider_quota_exceeded') return 'Vượt hạn mức Gemini (429)';
  if (r === 'idle_timeout') return 'Tự đóng do im lặng';
  if (r === 'ping_timeout') return 'Mất phản hồi ping';
  if (r === 'client_close') return 'Thiết bị đóng';
  if (r === 'max_duration') return 'Hết thời lượng tối đa phiên';
  return r;
}

function renderVoiceOverview(data) {
  studioState.voiceOverview = data;
  const policy = data?.policy || {};
  const fleet = data?.fleet_today || {};
  const enabled = Boolean(policy.enabled);
  const badge = document.getElementById('vgPolicyBadge');
  badge.textContent = enabled ? 'Đang bật' : 'Đã tắt (Kill Switch)';
  badge.style.background = enabled ? '#e1f3ee' : '#fff0ef';
  badge.style.color = enabled ? '#1b6659' : '#a12630';

  const usedSec = Number(fleet.fleet_used_sec ?? fleet.duration_sec ?? 0);
  const limitSec = Number(fleet.fleet_limit_sec ?? (Number(policy.fleet_daily_minutes || 120) * 60));
  document.getElementById('vgFleetUsageText').textContent = `${vgFormatMinutes(usedSec)} / ${vgFormatMinutes(limitSec)} phút`;
  vgSetMeter('vgFleetBar', usedSec, limitSec);
  document.getElementById('vgFleetStats').textContent = `Phiên: ${Number(fleet.sessions || 0)} · Robot hoạt động: ${Number(fleet.active_devices_today || 0)} · Tokens: ${Number(fleet.input_tokens || 0)}/${Number(fleet.output_tokens || 0)} · Barge-in: ${Number(fleet.barge_in_count || 0)}`;

  document.getElementById('vgPolicyEnabled').checked = enabled;
  document.getElementById('vgPolicyWsUrl').value = String(policy.public_ws_url || '');
  document.getElementById('vgPolicyDevMin').value = String(policy.default_device_daily_minutes ?? 30);
  document.getElementById('vgPolicyFleetMin').value = String(policy.fleet_daily_minutes ?? 120);
  document.getElementById('vgPolicyMaxConc').value = String(policy.max_concurrent_sessions ?? 5);

  const devBox = document.getElementById('vgDeviceList');
  const devices = Array.isArray(data?.devices) ? data.devices : [];
  if (!devices.length) {
    listState('vgDeviceList', 'Chưa có thiết bị nào', 'Lưu cấu hình cho một robot để bắt đầu theo dõi.');
  } else {
    const nodes = devices.map(dev => {
      const item = document.createElement('div');
      item.className = 'item';
      const top = document.createElement('div');
      top.className = 'row';
      top.style.justifyContent = 'space-between';
      top.style.width = '100%';
      const title = document.createElement('strong');
      title.textContent = String(dev.device_id || '');
      const pill = document.createElement('span');
      pill.className = 'pill';
      pill.textContent = dev.mode === 'nemo_pilot' ? 'Nemo Voice' : 'XiaoZhi';
      top.append(title, pill);
      const u = dev.usage_today || {};
      const meta = document.createElement('div');
      meta.className = 'stat-sub mono';
      meta.textContent = `${dev.preset || 'vi_general'} · ${dev.language || 'vi-VN'} · ${vgFormatMinutes(u.used_sec)}/${vgFormatMinutes(u.limit_sec)} phút · ${Number(u.sessions || 0)} phiên`;
      item.append(top, meta);
      return item;
    });
    devBox.replaceChildren(...nodes);
  }

  const sessBox = document.getElementById('vgSessionList');
  const sessions = Array.isArray(data?.recent_sessions) ? data.recent_sessions : [];
  if (!sessions.length) {
    listState('vgSessionList', 'Chưa có phiên hội thoại nào', 'Dữ liệu chỉ lưu metadata (không lưu audio hay transcript).');
  } else {
    const nodes = sessions.map(s => {
      const item = document.createElement('div');
      const isErr = vgIsErrorReason(s.close_reason);
      item.className = 'item ' + (isErr ? 'is-error' : 'is-ok');
      const top = document.createElement('div');
      top.className = 'row';
      top.style.justifyContent = 'space-between';
      top.style.width = '100%';
      const left = document.createElement('strong');
      left.textContent = `${String(s.device_id || '-')} · ${Number(s.duration_sec || 0)}s`;
      const reason = document.createElement('span');
      reason.className = 'pill';
      reason.textContent = vgReasonLabel(s.close_reason);
      top.append(left, reason);
      const meta = document.createElement('div');
      meta.className = 'stat-sub';
      meta.textContent = `${vgFormatTime(s.created_at)} · tokens ${Number(s.input_tokens || 0)}/${Number(s.output_tokens || 0)} · barge-in ${Number(s.barge_in_count || 0)} · underrun ${Number(s.underruns || 0)}`;
      item.append(top, meta);
      return item;
    });
    sessBox.replaceChildren(...nodes);
  }
}

function renderDeviceVoiceConfig(cfg) {
  if (!cfg) return;
  document.getElementById('vgDeviceHeading').textContent = `Thiết bị: ${cfg.device_id || activeDevice}`;
  document.getElementById('vgDevMode').value = cfg.mode === 'nemo_pilot' ? 'nemo_pilot' : 'xiaozhi';
  document.getElementById('vgDevPreset').value = cfg.preset === 'english_practice' ? 'english_practice' : 'vi_general';
  document.getElementById('vgDevLang').value = cfg.language === 'en-US' ? 'en-US' : 'vi-VN';
  const voiceSelect = document.getElementById('vgDevVoice');
  const voice = String(cfg.voice || '');
  if (Array.isArray(cfg.voice_catalog?.voices)) {
    voiceSelect.replaceChildren(...Array.from(new Set([...cfg.voice_catalog.voices, voice]),
      (id) => new Option(id || 'Mặc định', id)));
  } else if (![...voiceSelect.options].some((option) => option.value === voice)) {
    voiceSelect.add(new Option(voice, voice));
  }
  voiceSelect.value = voice;
  studioState.voiceConfigVersion = cfg.config_version;
  studioState.voiceConfigDevice = cfg.device_id;
  document.getElementById('vgDevIdleSec').value = String(cfg.idle_seconds ?? 20);
  document.getElementById('vgDevMaxSec').value = String(cfg.max_seconds ?? 300);
  document.getElementById('vgDevQuotaOverride').value = cfg.daily_minutes_override != null ? String(cfg.daily_minutes_override) : '';
  const u = cfg.usage_today || {};
  document.getElementById('vgDevUsageText').textContent = `${vgFormatMinutes(u.used_sec)} / ${vgFormatMinutes(u.limit_sec)} phút`;
  vgSetMeter('vgDevBar', u.used_sec, u.limit_sec);

  const banner = document.getElementById('vgDeviceBanner');
  if (cfg.gateway_enabled === false) {
    banner.textContent = 'Gateway đang tắt toàn hệ thống (Kill Switch). Robot sẽ tự dùng XiaoZhi trực tiếp.';
    banner.classList.remove('hidden');
  } else {
    banner.classList.add('hidden');
  }
}

async function loadVoiceGatewayPanel(options = {}) {
  const preserveStatus = Boolean(options && options.preserveStatus);
  const seq = ++studioState.voiceLoadSeq;
  const target = activeDevice;
  document.getElementById('vgDeviceHeading').textContent = target ? `Thiết bị: ${target}` : 'Chọn thiết bị ở thanh kết nối';
  if (window.__previewFixtureActive) {
    if (!preserveStatus) document.getElementById('vgPolicyStatus').textContent = 'Bản xem trước không gọi API quản trị thật.';
    return;
  }
  try {
    const ovResp = await fetch('/api/admin/voice-gateway/overview', { credentials: 'include' });
    if (seq !== studioState.voiceLoadSeq) return;
    if (!ovResp.ok) throw Error(`HTTP ${ovResp.status}`);
    const ovData = await ovResp.json();
    if (seq !== studioState.voiceLoadSeq) return;
    renderVoiceOverview(ovData);
    if (!preserveStatus) {
      document.getElementById('vgPolicyStatus').textContent = `Cập nhật ngày ${ovData.day || '—'} · Không hiển thị API key hoặc token.`;
    }
  } catch (err) {
    if (seq !== studioState.voiceLoadSeq) return;
    document.getElementById('vgPolicyBadge').textContent = 'Lỗi tải';
    document.getElementById('vgPolicyStatus').textContent = 'Không tải được chính sách Voice Gateway: ' + (err?.message || 'lỗi mạng');
  }
  if (!target) {
    if (!preserveStatus) document.getElementById('vgDeviceStatus').textContent = 'Chọn Deskbot ở thanh kết nối để cấu hình riêng.';
    return;
  }
  try {
    const devResp = await fetch(`/api/device/${encodeURIComponent(target)}/voice-config`, { credentials: 'include', signal: connectionRequest.signal });
    if (seq !== studioState.voiceLoadSeq || target !== activeDevice) return;
    if (!devResp.ok) throw Error(`HTTP ${devResp.status}`);
    const devData = await devResp.json();
    if (seq !== studioState.voiceLoadSeq || target !== activeDevice) return;
    renderDeviceVoiceConfig(devData.config);
    studioState.voiceDeviceDirty = false;
    if (!preserveStatus) {
      document.getElementById('vgDeviceStatus').textContent = `Phiên bản cấu hình v${devData.config?.config_version ?? 1} · Token không bao giờ lộ ra trình duyệt.`;
    }
  } catch (err) {
    if (seq !== studioState.voiceLoadSeq || target !== activeDevice) return;
    document.getElementById('vgDeviceStatus').textContent = 'Không tải được cấu hình thiết bị: ' + (err?.message || 'lỗi mạng');
  }
}

async function saveVoicePolicy() {
  if (studioState.voiceBusy) return;
  const payload = {
    enabled: Boolean(document.getElementById('vgPolicyEnabled').checked),
    public_ws_url: document.getElementById('vgPolicyWsUrl').value.trim(),
    default_device_daily_minutes: Number(document.getElementById('vgPolicyDevMin').value),
    fleet_daily_minutes: Number(document.getElementById('vgPolicyFleetMin').value),
    max_concurrent_sessions: Number(document.getElementById('vgPolicyMaxConc').value),
  };
  if (!payload.public_ws_url) {
    document.getElementById('vgPolicyStatus').textContent = 'WSS Gateway URL không được để trống.';
    return;
  }
  if (!Number.isInteger(payload.default_device_daily_minutes) || payload.default_device_daily_minutes < 1 || payload.default_device_daily_minutes > 1440) {
    document.getElementById('vgPolicyStatus').textContent = 'Hạn mức mỗi robot phải là số nguyên 1..1440 phút/ngày.';
    return;
  }
  if (!Number.isInteger(payload.fleet_daily_minutes) || payload.fleet_daily_minutes < 1 || payload.fleet_daily_minutes > 14400) {
    document.getElementById('vgPolicyStatus').textContent = 'Tổng hạn mức hệ thống phải là số nguyên 1..14400 phút/ngày.';
    return;
  }
  if (!Number.isInteger(payload.max_concurrent_sessions) || payload.max_concurrent_sessions < 1 || payload.max_concurrent_sessions > 100) {
    document.getElementById('vgPolicyStatus').textContent = 'Số phiên đồng thời phải là số nguyên 1..100.';
    return;
  }
  studioState.voiceBusy = true;
  document.getElementById('vgSavePolicyBtn').disabled = true;
  try {
    const resp = await fetch('/api/admin/voice-gateway/policy', {
      method: 'PUT',
      credentials: 'include',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(payload),
    });
    const data = await resp.json();
    if (!resp.ok || !data.ok) throw Error(data.error || `HTTP ${resp.status}`);
    document.getElementById('vgPolicyStatus').textContent = payload.enabled ? 'Đã lưu chính sách Voice Gateway.' : 'Đã kích hoạt Kill Switch — mọi phiên mới sẽ bị chặn.';
    toast(payload.enabled ? 'Đã lưu chính sách Voice Gateway' : 'Đã tắt Voice Gateway toàn hệ thống');
    await loadVoiceGatewayPanel({ preserveStatus: true });
  } catch (err) {
    document.getElementById('vgPolicyStatus').textContent = 'Lưu chính sách thất bại: ' + (err?.message || 'lỗi mạng');
  } finally {
    studioState.voiceBusy = false;
    document.getElementById('vgSavePolicyBtn').disabled = false;
  }
}

async function saveDeviceVoiceConfig(rotateToken = false) {
  if (studioState.voiceBusy) return;
  const target = activeDevice;
  const signal = connectionRequest.signal;
  if (!/^[a-z0-9][a-z0-9-]{2,22}$/.test(target)) {
    document.getElementById('vgDeviceStatus').textContent = 'Hãy chọn mã thiết bị hợp lệ trước khi lưu.';
    return;
  }
  if (studioState.voiceConfigDevice !== target) {
    await loadVoiceGatewayPanel();
    return;
  }
  const overrideRaw = document.getElementById('vgDevQuotaOverride').value.trim();
  let quotaOverride = null;
  if (overrideRaw !== '') {
    quotaOverride = Number(overrideRaw);
    if (!Number.isInteger(quotaOverride) || quotaOverride < 1 || quotaOverride > 1440) {
      document.getElementById('vgDeviceStatus').textContent = 'Hạn mức riêng phải để trống hoặc là số nguyên 1..1440.';
      return;
    }
  }
  const idleSec = Number(document.getElementById('vgDevIdleSec').value);
  const maxSec = Number(document.getElementById('vgDevMaxSec').value);
  if (!Number.isInteger(idleSec) || idleSec < 5 || idleSec > 60) {
    document.getElementById('vgDeviceStatus').textContent = 'Thời gian tự đóng phải là số nguyên 5..60 giây.';
    return;
  }
  if (!Number.isInteger(maxSec) || maxSec < 30 || maxSec > 300) {
    document.getElementById('vgDeviceStatus').textContent = 'Giới hạn mỗi phiên phải là số nguyên 30..300 giây.';
    return;
  }
  const payload = {
    expected_config_version: studioState.voiceConfigVersion,
    mode: document.getElementById('vgDevMode').value,
    preset: document.getElementById('vgDevPreset').value,
    language: document.getElementById('vgDevLang').value,
    voice: document.getElementById('vgDevVoice').value,
    idle_seconds: idleSec,
    max_seconds: maxSec,
    daily_minutes_override: quotaOverride,
    ...(rotateToken ? { rotate_token: true } : {}),
  };
  studioState.voiceBusy = true;
  document.getElementById('vgSaveDevBtn').disabled = true;
  document.getElementById('vgRotateTokenBtn').disabled = true;
  try {
    const resp = await fetch(`/api/device/${encodeURIComponent(target)}/voice-config`, {
      method: 'PUT',
      credentials: 'include', signal,
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(payload),
    });
    const data = await resp.json();
    if (signal.aborted) return;
    if (resp.status === 409) {
      await loadVoiceGatewayPanel();
      throw Error('Cấu hình đã thay đổi. Kiểm tra bản mới trước khi lưu lại.');
    }
    if (!resp.ok || !data.ok) throw Error(data.error || `HTTP ${resp.status}`);
    renderDeviceVoiceConfig(data.config);
    studioState.voiceDeviceDirty = false;
    const syncMsg = data.pushed
      ? 'Đã lưu và gửi cài đặt kết nối tới robot.'
      : 'Đã lưu cấu hình. Giọng có hiệu lực ở phiên Nemo Voice tiếp theo.';
    document.getElementById('vgDeviceStatus').textContent = syncMsg;
    toast(syncMsg);
    await loadVoiceGatewayPanel({ preserveStatus: true });
  } catch (err) {
    if (!signal.aborted) document.getElementById('vgDeviceStatus').textContent = 'Lưu cấu hình thất bại: ' + (err?.message || 'lỗi mạng');
  } finally {
    studioState.voiceBusy = false;
    document.getElementById('vgSaveDevBtn').disabled = false;
    document.getElementById('vgRotateTokenBtn').disabled = false;
  }
}

async function probeDeviceVoiceRuntime() {
  const generation = connectionGeneration;
  const badge = document.getElementById('vgRuntimeBadge');
  badge.textContent = 'Đang đọc…';
  const reply = await sendRpc('voice_gateway_config', { action: 'get' }, 8000);
  if (generation !== connectionGeneration) return;
  if (!reply.ok || !reply.data) {
    badge.textContent = 'Không phản hồi';
    document.getElementById('vgDeviceStatus').textContent = 'Không đọc được runtime từ robot: ' + (reply.error || 'timeout');
    return;
  }
  const r = reply.data;
  badge.textContent = `${r.active_transport || 'idle'} · timeout ${r.hello_timeout_ms || 0}ms`;
  document.getElementById('vgDeviceStatus').textContent = `Runtime robot: mode=${r.mode} · fallback=${Number(r.fallback_count || 0)} · fail_streak=${Number(r.primary_fail_streak || 0)} · cooldown=${r.in_cooldown ? 'có' : 'không'} · has_token=${r.has_token ? 'có' : 'không'}`;
}

// =========================================================================
// Graphics V2 Catalog & Staging (P6-C — Web Nemo Sync, zero Voice conflict)
// =========================================================================
const gv2State = { catalog: null, selectedAnimId: 's01_morning_coffee', prefs: null, staging: null };

function resetGraphicsV2Device() {
  Object.assign(gv2State, { catalog:null, selectedAnimId:'s01_morning_coffee', prefs:null, staging:null });
  document.getElementById('gv2CountPill').textContent = '—';
  document.getElementById('gv2StagingMeta').textContent = 'Chọn Deskbot để xem trạng thái staging.';
  listState('gv2List', 'Chọn Deskbot', 'Tải catalog cho thiết bị đang chọn.');
  updateGv2PublishLock();
}

async function loadGraphicsV2Catalog() {
  const target = activeDevice;
  if (!target) return resetGraphicsV2Device();
  const signal = connectionRequest.signal;
  try {
    const resp = await fetch(`/api/v1/devices/${encodeURIComponent(target)}/graphics-v2/catalog`, { credentials:'include', signal });
    const data = await resp.json();
    if (signal.aborted) return;
    if (!resp.ok || !data.ok) throw Error(resp.status === 401 || resp.status === 403
      ? 'Catalog V2 yêu cầu phiên chủ thiết bị Nemo.' : data.error || `HTTP ${resp.status}`);
    gv2State.catalog = data;
    gv2State.prefs = data.device_prefs || { enabled_scenarios: [] };
    gv2State.staging = data.staging || { revision: 0, state: 'idle' };
    const c = data.counts || {};
    document.getElementById('gv2CountPill').textContent = `${c.props_total ?? '—'} props · ${c.animations_active ?? '—'} anims · ${c.foley_authored ?? '—'} Foley`;
    renderGraphicsV2List();
    renderGraphicsV2StagingMeta();
  } catch (err) {
    if (!signal.aborted) listState('gv2List', 'Chưa tải được catalog V2', err?.message || 'Hãy thử lại.');
  }
}

function updateGv2PublishLock() {
  const btn = document.getElementById('gv2PublishBtn');
  const meta = document.getElementById('gv2StagingMeta');
  if (!btn) return;
  const sel = (gv2State.catalog?.animations || []).find(a => a.id === gv2State.selectedAnimId);
  const blocked = !sel || sel.review_status !== 'approved';
  btn.disabled = blocked;
  btn.title = blocked
    ? 'Đã khóa publish: chỉ asset approved mới được phát hành staging'
    : 'Phát hành staging (yêu cầu Admin + ACK khớp hash/revision)';
  if (blocked && meta && sel) {
    meta.textContent = `Đã khóa publish: ${sel.id} đang review_required · fallback=${gv2State.staging?.rollback_target?.revision || 'Rev.12.1'}`;
  }
}

function renderGraphicsV2StagingMeta() {
  const st = gv2State.staging || { revision: 0, state: 'idle' };
  const pill = document.getElementById('gv2StatePill');
  if (pill) pill.textContent = `V2: ${st.default_runtime_v2 || 'OFF'} · ${st.state || 'idle'}`;
  const meta = document.getElementById('gv2StagingMeta');
  if (meta) {
    const fb = st.rollback_target?.revision || 'Rev.12.1';
    meta.textContent = `rev=${st.revision || 0} · state=${st.state || 'idle'} · applied=${st.applied_revision ?? 'none'} · fallback=${fb} · reserve ≥160 KiB`;
  }
  updateGv2PublishLock();
}

function renderGraphicsV2List() {
  const box = document.getElementById('gv2List');
  if (!box || !gv2State.catalog) return;
  const q = String(document.getElementById('gv2Search')?.value || '').trim().toLowerCase();
  const f = String(document.getElementById('gv2Filter')?.value || 'all');
  const enabled = new Set(gv2State.prefs?.enabled_scenarios || []);
  const items = (gv2State.catalog.animations || []).filter(a => {
    if (f !== 'all' && a.review_status !== f) return false;
    if (q && !`${a.id} ${a.title_vi || ''} ${a.category || ''}`.toLowerCase().includes(q)) return false;
    return true;
  });
  if (!items.length) { listState('gv2List', 'Không có kết quả', 'Thử đổi từ khóa hoặc bộ lọc.'); return; }
  const nodes = items.slice(0, 24).map(a => {
    const card = document.createElement('div');
    card.className = 'item' + (a.id === gv2State.selectedAnimId ? ' is-ok' : '');
    const title = document.createElement('strong');
    title.textContent = a.title_vi && a.title_vi !== a.id ? `${a.title_vi} (${a.id})` : a.id;
    const badge = document.createElement('span');
    badge.className = 'pill';
    badge.textContent = a.review_status === 'approved' ? 'Đã duyệt' : 'Chờ duyệt';
    const meta = document.createElement('div');
    meta.className = 'stat-sub mono';
    const memLabel = Number(a.psram_ring2_kib || 0) > 0 ? `${a.psram_ring2_kib} KiB` : 'eye-only';
    meta.textContent = `${a.duration_ms || 0} ms · ${memLabel}`;
    const row = document.createElement('div');
    row.className = 'row';
    const toggle = document.createElement('button');
    toggle.type = 'button';
    toggle.textContent = enabled.has(a.id) ? 'Đang bật' : 'Bật';
    toggle.onclick = async () => {
      const next = new Set(gv2State.prefs?.enabled_scenarios || []);
      if (next.has(a.id)) next.delete(a.id); else next.add(a.id);
      const target = activeDevice;
      if (!target) return;
      const signal = connectionRequest.signal;
      try {
        const r = await fetch(`/api/v1/devices/${encodeURIComponent(target)}/graphics-v2/prefs`, {
        method: 'PATCH', credentials: 'include', signal, headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ enabled_scenarios: Array.from(next) }),
      });
      const d = await r.json();
        if (signal.aborted) return;
        if (!r.ok || !d.ok) throw Error(d.error || `HTTP ${r.status}`);
        gv2State.prefs = d.device_prefs;
        renderGraphicsV2List();
      } catch (error) { if (!signal.aborted) toast(error.message); }
    };
    const pick = document.createElement('button');
    pick.type = 'button';
    pick.textContent = 'Chọn stage';
    pick.onclick = () => { gv2State.selectedAnimId = a.id; renderGraphicsV2List(); updateGv2PublishLock(); };
    row.append(badge, toggle, pick);
    card.append(title, meta, row);
    return card;
  });
  box.replaceChildren(...nodes);
  updateGv2PublishLock();
}

async function gv2StagingAction(action) {
  const target = activeDevice;
  if (!target || !gv2State.catalog) return;
  const signal = connectionRequest.signal;
  const body = action === 'draft'
    ? { anim_ids: [gv2State.selectedAnimId], expected_revision: gv2State.staging?.revision ?? 0 }
    : { expected_revision: gv2State.staging?.revision ?? 0 };
  try {
    const resp = await fetch(`/api/v1/devices/${encodeURIComponent(target)}/graphics-v2/staging/${action}`, {
      method: 'POST', credentials: 'include', signal, headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body),
    });
    const data = await resp.json();
    if (signal.aborted) return;
    if (!resp.ok || !data.ok) throw Error(data.error || `HTTP ${resp.status}`);
    gv2State.staging = data.staging;
    renderGraphicsV2StagingMeta();
    toast(`Graphics V2 staging: ${data.staging.state} (rev ${data.staging.revision})`);
  } catch (error) { if (!signal.aborted) toast(error.message); }
}
