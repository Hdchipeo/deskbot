// Loaded exclusively by scripts/preview.mjs; never bundled into the Worker.
(() => {
  const samples = [
    ["greet_hello", "idle_play", "hello,friendly,conversation"],
    ["lofi_cafe_chill", "music", "lofi,cafe,chill"],
    ["curious_ask", "idle_play", "curious,question,conversation"],
    ["celebrate_win", "idle_play", "happy,celebrate,win"],
    ["rainy_day_mood", "weather", "rain,calm,weather"],
    ["kawaii_cafe_chill", "food", "cafe,kawaii,coffee"],
    ["relax_breathe", "relax", "relax,breathing,calm"],
    ["neon_music_party", "music", "neon,music,dance"],
    ["christmas_magic", "holiday", "christmas,holiday,magic"],
  ].map(([family, category, tags]) => ({ family, category, tags, variants: 4, ctx: "full" }));
  const telemetry = { batt: 86, chg: false, heap: 162816, psram: 5242880, sd_mounted: true, sd_free_mb: 12642, scenarios: 223, pack: "deskbot_core", theme: "emo_classic" };
  const tracks = [
    { title: "Rainy Coffee", genre: "lofi", bpm: 88, path: "music/lofi/rainy_coffee.ogg" },
    { title: "Little Circuit", genre: "chiptune", bpm: 112, path: "music/chiptune/little_circuit.ogg" },
    { title: "Evening Light", genre: "ambient", bpm: 72, path: "music/ambient/evening_light.ogg" },
  ];
  let online = true, authenticated = true, recording = false;
  let currentTrack = -1, playing = false, paused = false, volume = 72;
  let recordingPath = "recordings/mic_test.wav", recordingMode = "mic_out";
  let timerDeadline = 0, shuffle = false, repeatOne = false;
  let recordings = [{ name: "mic_test.wav", path: "recordings/mic_test.wav", size: 48044, mtime: 1796947200 }];
  const files = new Map([
    ["scenarios/custom", {dir:true}], ["scenarios/greet_hello__v1.dbs", {size:2048}],
    ...tracks.map(t => [t.path, {size:345600}]),
    ["media/gifs/meme/mind_blown.gif", {size:32768}], ["media/sprites/custom.bin", {size:12300}],
    ["sounds/alarms/sunrise_harp.ogg", {size:96000}], ["recordings/mic_test.wav", {size:48044}],
  ]);
  const musicStatus = () => ({...(tracks[currentTrack] || {title:"",path:"",genre:"all",bpm:0}),active:playing || paused,playing,paused,volume_pct:volume,shuffle,repeat_one:repeatOne});
  const sdItems = input => {
    const path = String(input || "").replace(/^\/+|\/+$/g, "");
    const prefix = path ? path + "/" : "";
    const items = new Map();
    for (const [file,meta] of files) {
      if (!file.startsWith(prefix)) continue;
      const rest = file.slice(prefix.length), name = rest.split("/")[0];
      if (!name) continue;
      const dir = rest.includes("/") || Boolean(meta.dir);
      items.set(name,{name,dir,size:dir ? 0 : meta.size});
    }
    return [...items.values()];
  };
  let alarms = [{ id: 1, days:127, kind:0, time: "07:00", label: "Chào buổi sáng", enabled: true, sound: "alarms/sunrise_harp.ogg", scenario: "morning_wakeup" }];
  let micConfig = { mic_mode: "dual_sum", mic1_gain_db: 24, mic2_gain_db: 24, ref_gain_db: 3, digital_gain_db: 3, speaker_volume: 75, hpf_enabled: true, noise_gate_enabled: true, noise_gate_db: -48, limiter_enabled: true, aec_enabled: true };
  let subtitleConfig = {
    enabled: true,
    translate_to_vi: false,
    font_family: "flash",
    font_size: 20,
    display_mode: "wrap",
    scroll_speed: 40,
    text_color: "#FFFFFF",
    bg_opacity: 170,
    auto_hide_ms: 3000,
    sd_font_active: false,
    sd_fonts: [
      { name: "be_vietnam_20.bin", size_kb: 64 },
      { name: "noto_sans_20.bin", size_kb: 68 },
      { name: "nunito_20.bin", size_kb: 62 },
    ],
  };
  const sockets = new Set();
  const clone = value => JSON.parse(JSON.stringify(value));
  const emit = (socket, value) => {
    if (socket.readyState === 1) socket.onmessage?.({ data: JSON.stringify({ ...value, device_id: socket.device }) });
  };
  const capabilities = { scenarios:true, resources:true, music:true, alarms:true, audio:true };
  const robotTelemetry = id => ({ ...telemetry, batt:id === "deskbot-02" ? 62 : telemetry.batt });
  const response = (body, status = 200) => ({ ok: status >= 200 && status < 300, status, json: async () => clone(body) });
  const defaultMicConfig = clone(micConfig);
  const defaultSubtitleConfig = clone(subtitleConfig);
  const recordingList = () => clone(recordings);
  const micStatus = () => ({
    ...micConfig, input_active: true, sd_mounted: true, recording,
    state: recording ? "recording" : "idle", mode:recordingMode, active_path: recording ? recordingPath : "",
    last_path: recording ? "" : recordings.at(-1)?.path || "", last_bytes: 48044, last_duration_ms: 1000,
    sample_rate: 24000, measured_sr: 24000, mic1_dbfs: -32, mic2_dbfs: -34,
    mic_dbfs: -29, mic_rms: 0.035, mic1_peak: 1900, mic2_peak: 1700, mic_peak: 2100,
    ref_dbfs: -50, ref_peak: 104, ref_clips: 0, duration_limit_sec: 15,
    elapsed_ms: recording ? 1000 : 0, bytes_written: recording ? 48000 : 0,
  });

  function rpc(cmd, p) {
    if (!online) return { ok: false, error: "Thiết bị minh họa đang offline." };
    let data = {};
    if (cmd === "get_status" || cmd === "sd_rescan") data = telemetry;
    else if (cmd === "list_scenarios") data.sd_families = samples.filter(f => (p.category === "all" || !p.category || p.category === f.category) && (!p.tag || `${f.family} ${f.tags}`.toLowerCase().includes(p.tag.toLowerCase())));
    else if (cmd === "set_eye_theme") { telemetry.theme = p.theme; data = {theme:p.theme,persisted:true}; }
    else if (cmd === "set_sound_pack") { telemetry.pack = p.pack; data = telemetry; }
    else if (cmd === "sd_list") data.items = sdItems(p.path);
    else if (cmd === "sd_mkdir") files.set(p.path.replace(/\/+$/, ""), {dir:true});
    else if (cmd === "sd_delete") { files.delete(p.path); recordings = recordings.filter(r => r.path !== p.path); }
    else if (cmd === "sd_pull") files.set(p.dst_path, {size:p.size});
    else if (cmd === "sd_push") data = {size:files.get(p.src_path)?.size || 48044};
    else if (cmd === "jukebox") {
      if (p.action === "list") data = {tracks:tracks.filter(t => p.genre === "all" || !p.genre || p.genre === t.genre)};
      else {
        if (p.action === "play") { currentTrack = Math.max(0,tracks.findIndex(t=>t.path===p.query)); playing = true; paused = false; }
        if (p.action === "next") { currentTrack = (currentTrack+1)%tracks.length; playing = true; paused = false; }
        if (p.action === "prev") { currentTrack = (currentTrack+tracks.length-1)%tracks.length; playing = true; paused = false; }
        if (p.action === "resume") { playing = true; paused = false; }
        if (p.action === "pause") { playing = false; paused = true; }
        if (p.action === "stop") { playing = false; paused = false; }
        if (p.volume_pct !== undefined) volume = p.volume_pct;
        if(p.shuffle!==undefined)shuffle=p.shuffle;if(p.repeat_one!==undefined)repeatOne=p.repeat_one;
        data = musicStatus();
      }
    }
    else if (cmd === "alarm") {
      if (p.action === "delete") alarms = alarms.filter(a => a.id !== p.id);
      if (p.action === "set") {
        const existing=alarms.findIndex(a=>a.id===p.id);
        const id=p.id || Array.from({length:8},(_,i)=>i+1).find(i=>!alarms.some(a=>a.id===i));
        if (id === undefined) return {ok:false,error:"Đã dùng đủ 8 lịch minh họa."};
        const alarm={id,time:`${String(p.hour).padStart(2,"0")}:${String(p.minute).padStart(2,"0")}`,...p,kind:{alarm:0,reminder:1,relax:2}[p.kind] ?? 0,enabled:true};
        if(existing>=0)alarms[existing]=alarm;else alarms.push(alarm);
      }
      if(p.action==="timer")timerDeadline=Date.now()+p.timer_min*60000;
      if(["enable","disable"].includes(p.action))return {ok:false,error:"Cloud RPC chưa hỗ trợ bật/tắt lịch."};
      data = { local_time: new Date().toLocaleString("sv-SE"), rtc_present: true, tz_offset_min: 420, ringing: false, timer_sec:Math.max(0,Math.ceil((timerDeadline-Date.now())/1000)), alarms };
    } else if (cmd === "mic_debug") {
      if (p.action === "get_config") data = micConfig;
      else if (p.action === "set_config") { micConfig = { ...micConfig, ...p }; data = micConfig; }
      else if (p.action === "reset_config") { micConfig = clone(defaultMicConfig); data = micConfig; }
      else if (p.action === "list") data.recordings = recordingList();
      else if (p.action === "start") {
        recording = true; recordingMode = p.mode;
        const name = String(p.filename || "mic_test.wav").replace(/[^a-zA-Z0-9_.-]/g,"_");
        recordingPath = "recordings/" + (name.endsWith(".wav") ? name : name + ".wav");
        data = micStatus();
      }
      else if (p.action === "stop") {
        recording = false;
        if (!recordings.some(r=>r.path===recordingPath)) recordings.push({name:recordingPath.split("/").pop(),path:recordingPath,size:48044,mtime:1796947200});
        files.set(recordingPath,{size:48044}); data = micStatus();
      }
      else data = micStatus();
    }
    else if (cmd === "subtitle_config") {
      if (p.action === "reset") subtitleConfig = clone(defaultSubtitleConfig);
      else if (p.action === "set") {
        subtitleConfig = {
          ...subtitleConfig,
          enabled: p.enabled !== undefined ? Boolean(p.enabled) : subtitleConfig.enabled,
          translate_to_vi: p.translate_to_vi !== undefined ? Boolean(p.translate_to_vi) : subtitleConfig.translate_to_vi,
          font_family: p.font_family || subtitleConfig.font_family,
          font_size: Number(p.font_size) || subtitleConfig.font_size,
          display_mode: p.display_mode || subtitleConfig.display_mode,
          scroll_speed: p.scroll_speed !== undefined ? Number(p.scroll_speed) : subtitleConfig.scroll_speed,
          text_color: p.text_color || subtitleConfig.text_color,
          bg_opacity: p.bg_opacity !== undefined ? Number(p.bg_opacity) : subtitleConfig.bg_opacity,
        };
      }
      data = subtitleConfig;
    }
    else if (!["show_media","play_scenario","stop_scenario"].includes(cmd)) return {ok:false,error:"Lệnh chưa được hỗ trợ trong preview: " + cmd};
    return { ok: true, data: clone(data) };
  }

  class PreviewWebSocket {
    static OPEN = 1;
    constructor(url) {
      this.url = url; this.device = new URL(url).searchParams.get("device"); this.readyState = 0; sockets.add(this);
      setTimeout(() => {
        if (this.readyState === 3) return;
        this.readyState = 1; this.onopen?.();
        emit(this, { type:"status_snapshot", online, telemetry:robotTelemetry(this.device), capabilities });
        if (online) emit(this, { type:"telemetry", ...robotTelemetry(this.device), capabilities });
      }, 40);
    }
    send(raw) {
      const message = JSON.parse(raw);
      window.__previewRequests.push(clone(message));
      const result = rpc(message.cmd, message.params || {});
      setTimeout(() => {
        emit(this, { type: "rpc_reply", req_id: message.req_id, ...result });
        if (online && ["set_sound_pack", "get_status"].includes(message.cmd)) emit(this, { type: "telemetry", ...robotTelemetry(this.device), capabilities });
        if (online && message.cmd === "sd_pull") setTimeout(() => emit(this, { type: "sd_pull_ack", ok: true, file_id:message.params.file_id, dst_path: message.params.dst_path }), 200);
      }, 100);
    }
    close() { this.readyState = 3; sockets.delete(this); this.onclose?.(); }
  }

  // Keep XHR upload simulation on the same fake Fetch transport; never contact a live API.
  class PreviewXMLHttpRequest {
    constructor(){this.upload={};this.status=0;}
    open(method,url){this.method=method;this.url=url;}
    abort(){this.aborted=true;this.onabort?.();}
    send(body){
      setTimeout(async()=>{
        if(this.aborted)return;
        try {
          const result=await window.fetch(this.url,{method:this.method,body});
          this.status=result.status;this.response=await result.json();
          this.upload.onprogress?.({lengthComputable:true,loaded:body.byteLength,total:body.byteLength});
          this.onload?.();
        } catch {this.onerror?.();}
      },5);
    }
  }
  window.XMLHttpRequest=PreviewXMLHttpRequest;
  window.__previewRequests = [];
  window.__previewSockets = sockets;
  window.WebSocket = PreviewWebSocket;
  window.fetch = async (input, options = {}) => {
    const url = new URL(String(input), location.origin);
    if (url.origin !== location.origin) throw new Error("Preview does not allow remote requests");
    if (url.pathname === "/api/auth/me") return response({ authenticated, mode: "preview", email: "Dữ liệu minh họa" });
    if (url.pathname === "/api/auth/login") { authenticated = true; return response({ ok: true }); }
    if (url.pathname === "/api/auth/logout") { authenticated = false; return response({ ok: true }); }
    if (url.pathname === "/api/studio/devices") return response({ devices: [
      { device_id:"deskbot-01", name:"Nemo Bàn Làm Việc", presence:online ? "online" : "offline" },
      { device_id:"deskbot-02", name:"Nemo Góc Đọc Sách", presence:online ? "online" : "offline" },
    ] });
    if (url.pathname.endsWith("/status")) {
      const id = url.pathname.split("/").at(-2);
      return response({ device_id:id, online, presence:online ? "online" : "offline", telemetry:robotTelemetry(id), capabilities });
    }
    if (url.pathname.endsWith("/stage")) return response({ ok: true, file_id: crypto.randomUUID().replaceAll("-","").slice(0,16), dst_path: url.searchParams.get("dst"), sha256: "0".repeat(64), size: options.body?.byteLength || 0 });
    if (url.pathname.includes("/download/")) return response({ ok: true });
    throw new Error("Unmocked preview request: " + url.pathname);
  };
  window.previewToggleConnection = () => {
    online = !online;
    for (const socket of sockets) {
      emit(socket, { type: "presence", online });
      if (online) emit(socket, { type: "telemetry", ...robotTelemetry(socket.device), capabilities });
    }
    document.getElementById("previewConnectionBtn").textContent = online ? "Thử mất kết nối" : "Kết nối lại robot mẫu";
  };
  setInterval(() => { if (online) for (const socket of sockets) emit(socket, { type: "telemetry", ...robotTelemetry(socket.device), capabilities }); }, 15000);
  document.getElementById("previewBanner")?.classList.remove("hidden");
})();
