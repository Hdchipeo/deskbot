import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import { Script } from "node:vm";
import { JSDOM } from "jsdom";

const html = fs.readFileSync(new URL("../public/index.html", import.meta.url), "utf8");
const fixture = fs.readFileSync(new URL("../scripts/preview-fixture.js", import.meta.url), "utf8");
const studio = fs.readFileSync(new URL("../public/assets/studio.js", import.meta.url), "utf8");
const script = studio + "\n" + [...html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)].map(m => m[1]).join("\n");
const wait = ms => new Promise(resolve => setTimeout(resolve, ms));

async function boot(t, preview = true, setup) {
  // Execute trusted local scripts without a browser or any network resource loader.
  const dom = new JSDOM(html, { url: "http://localhost/", runScripts: "outside-only" });
  t.after(() => dom.window.close());
  const w = dom.window;
  assert.equal(w.document.getElementById("deviceId").value, "");
  w.localStorage.setItem("nemo-studio-device:preview:Dữ liệu minh họa", "deskbot-01");
  w.confirm = () => true;
  const css=w.document.createElement("style");css.textContent=fs.readFileSync(new URL("../public/assets/studio.css",import.meta.url),"utf8");w.document.head.append(css);
  w.scrollTo = () => {};
  w.HTMLElement.prototype.scrollIntoView = () => {};
  const errors = [];
  w.addEventListener("error", e => errors.push(e.error));
  if (preview) w.eval(fixture);
  else w.fetch = async () => ({ ok: true, json: async () => ({ authenticated: false }) });
  setup?.(w);
  w.eval(script + `

    // Bind only the trusted local markup, keeping inline handlers in the same lexical scope.
    for(const element of document.querySelectorAll("*")) for(const attr of element.attributes) {
      if(/^on/.test(attr.name)) element[attr.name]=eval("(function(event){"+attr.value+"})");
    }
  `);
  await wait(400);
  assert.deepEqual(errors, []);
  return w;
}

test("production starts behind auth; preview fixtures are never embedded", async t => {
  const w = await boot(t, false);
  assert.equal(w.document.getElementById("appView").classList.contains("hidden"), true);
  assert.equal(w.document.getElementById("loginView").classList.contains("hidden"), false);
  assert.equal(w.document.getElementById("previewBanner").classList.contains("hidden"), true);
  assert.equal(html.includes("class PreviewWebSocket"), false);
  const { DASHBOARD_HTML } = await import("../src/dashboard_ui.mjs");
  assert.equal(DASHBOARD_HTML, html);
  assert.equal(DASHBOARD_HTML.includes("/__preview/fixture.js"), false);
});

test("overview uses telemetry and renders three suggestions from the device catalogue", async t => {
  const w = await boot(t);
  assert.equal(w.document.querySelector(".panel.active").id, "tab-home");
  assert.equal(w.document.getElementById("homeBatt").textContent, "86%");
  assert.equal(w.document.getElementById("homeScenarios").textContent, "223");
  assert.equal(w.document.querySelectorAll("#featuredScenarios .scenario-card").length, 3);
  assert.equal(w.document.querySelectorAll("#scenList .scenario-card").length, 9);
  assert.equal(w.document.getElementById("previewBanner").classList.contains("hidden"), false);
});

test("all old views and their handlers remain reachable with valid unique IDs", async t => {
  const w = await boot(t);
  for (const id of ["ctrl", "sd", "music", "rtc", "mic", "pair", "home"]) {
    w.navigate(id);
    assert.equal(w.document.querySelector(".panel.active").id, "tab-" + id);
    assert.equal(w.document.querySelectorAll(".panel.active").length, 1);
    assert.equal(w.document.querySelector('[aria-current="page"]').dataset.tab, id);
  }
  const legacy = ["connectWs", "refreshStatus", "loadSdDir", "mkdirSd", "handleFileSelect", "encodeLvgl9Bin", "stageAndPushFile", "applyEyeTheme", "applySoundPack", "showMedia", "loadScenarios", "loadTracks", "loadAlarms", "addAlarm", "syncBrowserTime", "refreshMicStatus", "loadMicConfig", "saveMicConfig", "resetMicConfig", "startMicRecord", "stopMicRecord", "loadMicRecordings", "pushRecordingToWeb", "doLogin", "doLogout"];
  for (const name of legacy) assert.equal(typeof w[name], "function", name);
  const ids = [...w.document.querySelectorAll("[id]")].map(e => e.id);
  assert.equal(new Set(ids).size, ids.length);
  for (const match of html.matchAll(/document\.getElementById\("([^"\n]+)"\)/g)) {
    assert.ok(w.document.getElementById(match[1]), "Missing DOM node: " + match[1]);
  }
  for (const el of w.document.querySelectorAll("*")) for (const attr of el.attributes) {
    if (/^on/.test(attr.name)) new Script(`(function(event){${attr.value}})`);
  }
});

test("category and tag search use the firmware contract; empty results are explained", async t => {
  const w = await boot(t);
  w.document.getElementById("scenCategory").value = "music";
  await w.loadScenarios();
  assert.equal(w.document.querySelectorAll("#scenList .scenario-card").length, 2);
  assert.equal(w.document.querySelectorAll("#featuredScenarios .scenario-card").length, 3);
  assert.equal(w.__previewRequests.at(-1).params.category, "music");
  w.document.getElementById("scenTag").value = "lofi";
  await w.loadScenarios();
  assert.equal(w.document.querySelectorAll("#scenList .scenario-card").length, 1);
  w.document.getElementById("scenTag").value = "does-not-exist";
  await w.loadScenarios();
  assert.match(w.document.getElementById("scenList").textContent, /Chưa tìm thấy/);
  w.document.getElementById("scenCategory").value = "all";
  w.document.getElementById("scenTag").value = "Xin chào";
  await w.loadScenarios();
  assert.equal(w.document.querySelectorAll("#scenList .scenario-card").length, 1);
});

test("play and stop update the UI only after acknowledgement", async t => {
  const w = await boot(t);
  const button = w.document.querySelector("#scenList button");
  button.click();
  assert.equal(button.disabled, true);
  assert.doesNotMatch(w.document.getElementById("currentAction").textContent, /Đã phát:/);
  await wait(140);
  assert.match(w.document.getElementById("currentAction").textContent, /Đã phát: Xin chào/);
  const play = w.__previewRequests.find(r => r.cmd === "play_scenario");
  assert.deepEqual(JSON.parse(JSON.stringify(play.params)), { name: "greet_hello", duration_sec: 0 });
  await w.stopScenario();
  assert.match(w.document.getElementById("currentActionDetail").textContent, /xác nhận dừng/);
});

test("offline state disables commands; reconnect restores controls and stale cache is labelled", async t => {
  const w = await boot(t);
  w.previewToggleConnection();
  assert.equal(w.document.getElementById("devState").textContent, "Robot ngoại tuyến");
  const before = w.__previewRequests.length;
  const result = await w.sendRpc("play_scenario", { name: "greet_hello" });
  assert.equal(result.ok, false);
  assert.equal(w.__previewRequests.length, before);
  assert.equal(w.document.querySelector("#scenList button").disabled, true);
  w.previewToggleConnection();
  assert.equal(w.document.querySelector("#scenList button").disabled, false);
  const now = w.Date.now();
  w.Date.now = () => now + 60000;
  w.renderConnection();
  assert.match(w.document.getElementById("freshnessLabel").textContent, /đã cũ/);
  w.updateTelemetry({ batt: 99 }, true);
  assert.notEqual(w.document.getElementById("homeBatt").textContent, "99%");
});

test("switching devices cancels in-flight commands and ignores the previous socket", async t => {
  const w = await boot(t);
  const old = [...w.__previewSockets][0];
  const pending = w.sendRpc("play_scenario", { name: "old-device" });
  w.document.getElementById("deviceId").value = "deskbot-02";
  w.connectWs();
  assert.equal((await pending).ok, false);
  assert.equal(old.readyState, 3);
  assert.equal(w.document.getElementById("homeBatt").textContent, "—");
  await wait(350);
  assert.equal(w.document.getElementById("overviewDevice").textContent, "Nemo Góc Đọc Sách");
  assert.doesNotMatch(w.document.getElementById("currentAction").textContent, /old-device/);
});

test("Studio scopes the remembered robot to the account and handles empty/one/many discoveries", async t => {
  for (const count of [0, 1, 2]) {
    const w = await boot(t, true, window => {
      const fetchFixture = window.fetch;
      window.fetch = async (...args) => {
        const response = await fetchFixture(...args);
        if (args[0] === "/api/auth/me") {
          return { ...response, json:async () => ({ ...(await response.json()), email:"another fixture account" }) };
        }
        if (args[0] !== "/api/studio/devices") return response;
        return { ...response, json:async () => ({ devices:(await response.json()).devices.slice(0, count) }) };
      };
    });
    const picker = w.document.getElementById("deviceId");
    assert.equal(picker.options.length, count + 1);
    assert.equal(picker.value, count === 1 ? "deskbot-01" : "");
    assert.equal(w.__previewSockets.size, count === 1 ? 1 : 0);
    if (!count) assert.equal(w.document.getElementById("devState").textContent, "Chưa có thiết bị");
    const writes = w.__previewRequests.filter(request => request.params?.action === "set" || request.cmd.startsWith("set_"));
    assert.equal(writes.length, 0);
  }
});

test("Studio switches safely, refuses an unlisted ID, and respects unsupported robot capabilities", async t => {
  const w = await boot(t);
  const picker = w.document.getElementById("deviceId");
  const previous = [...w.__previewSockets][0];
  const oldMessage = previous.onmessage;
  const staleRpc = w.sendRpc("get_status");
  const alternate = "deskbot-02";
  w.chooseTheme("night_red");
  w.confirm = () => false;
  picker.value = alternate;
  w.connectWs();
  assert.equal(picker.value, "deskbot-01");
  assert.equal(previous.readyState, 1);
  w.confirm = () => true;
  picker.value = alternate;
  w.connectWs();
  assert.equal((await staleRpc).ok, false);
  await wait(200);
  assert.equal(w.__previewSockets.size, 1);
  const current = [...w.__previewSockets][0];
  oldMessage({ data:JSON.stringify({ type:"telemetry", device_id:"deskbot-01", batt:99 }) });
  current.onmessage({ data:JSON.stringify({ type:"telemetry", device_id:"deskbot-01", batt:98 }) });
  assert.equal(w.document.getElementById("homeBatt").textContent, "62%");
  current.onmessage({data:JSON.stringify({type:"telemetry", device_id:alternate, capabilities:{ music:false }})});
  assert.match(w.document.querySelector("#tab-music .studio-unsupported").textContent, /Chưa hỗ trợ/);
  const before = w.__previewRequests.length;
  assert.equal((await w.sendRpc("jukebox",{action:"status"})).ok, false);
  picker.append(new w.Option("unlisted", "unlisted"));
  picker.value = "unlisted";
  w.connectWs();
  assert.equal(picker.value, alternate);
  assert.equal(w.__previewRequests.length, before);
});

test("Studio rejects expired sessions and distinguishes registry 403 and 503", async t => {
  const w = await boot(t);
  const fetchFixture = w.fetch;
  for (const [status, label] of [[503,"Không kết nối được cloud"],[403,"Không có quyền truy cập"],[401,"Phiên đăng nhập hết hạn"]]) {
    w.fetch = async (...args) => args[0] === "/api/studio/devices"
      ? { status, ok:false } : fetchFixture(...args);
    if (status === 503) {
      const socket = [...w.__previewSockets][0];
      w.dispatchEvent(new w.Event("offline"));
      assert.equal(socket.readyState, 3);
    }
    await w.loadStudioDevices(true);
    assert.equal(w.document.getElementById("devState").textContent, label);
    assert.equal(w.__previewSockets.size, 0);
  }
  assert.equal(w.document.getElementById("loginView").classList.contains("hidden"), false);
});

test("scenario metadata is treated as text, not executable HTML", async t => {
  const w = await boot(t);
  const hostile = { family: '<img src=x onerror="alert(1)">', tags: "<script>alert(1)</script>", category: "idle_play", variants: 1 };
  const card = w.createScenarioCard(hostile, 0);
  assert.equal(card.querySelectorAll("script,[onerror]").length, 0);
  assert.equal(card.querySelectorAll("img").length, 1);
  assert.match(card.querySelector("img").getAttribute("src"), /^\/assets\/deskbot\/img_\d+\.webp$/);
  assert.match(card.textContent, /<script>/);
});

test("legacy SD/music/alarm/microphone actions still issue their original RPCs", async t => {
  const w = await boot(t);
  await w.loadSdDir(); assert.ok(w.document.querySelector("#sdList .item"));
  await w.loadTracks(); assert.equal(w.document.querySelectorAll("#trackList .item").length, 3);
  await w.loadAlarms(); assert.equal(w.document.querySelectorAll("#alarmList .item").length, 1);
  await w.loadMicRecordings(); assert.equal(w.document.querySelectorAll("#micRecList .item").length, 1);
  await w.loadMicConfig();
  await w.refreshMicStatus();
  assert.equal(w.document.getElementById("micStartBtn").disabled, false);
  await w.startMicRecord();
  assert.equal(w.document.getElementById("micStopBtn").disabled, false);
  await w.stopMicRecord();
  assert.equal(w.document.getElementById("micStartBtn").disabled, false);
  const commands = new Set(w.__previewRequests.map(r => r.cmd));
  for (const command of ["sd_list", "jukebox", "alarm", "mic_debug"]) assert.ok(commands.has(command));
});

test("upload completion waits for the device write acknowledgement", async t => {
  const w = await boot(t);
  await w.handleFileSelect({ name: "custom.dbs", arrayBuffer: async () => new ArrayBuffer(32) });
  const uploading = w.stageAndPushFile();
  await wait(140);
  assert.match(w.document.getElementById("toast").textContent, /chờ xác nhận/);
  assert.doesNotMatch(w.document.getElementById("toast").textContent, /đã ghi xong/);
  await uploading;
  assert.match(w.document.getElementById("toast").textContent, /đã ghi xong/);
});

test("mobile drawer exposes its expanded state and can close with Escape", async t => {
  const w = await boot(t);
  w.innerWidth = 360;
  w.toggleMenu(true);
  assert.equal(w.document.getElementById("menuToggle").getAttribute("aria-expanded"), "true");
  w.document.dispatchEvent(new w.KeyboardEvent("keydown", { key: "Escape" }));
  assert.equal(w.document.getElementById("menuToggle").getAttribute("aria-expanded"), "false");
  assert.equal(w.document.getElementById("sidebar").inert, true);
});

test("Drive photos appear in the hero, scenario cards and keyboard-accessible gallery", async t => {
  const w = await boot(t);
  assert.equal(w.document.querySelectorAll(".hero-visual svg").length, 0);
  assert.match(w.document.querySelector(".hero-photo").getAttribute("src"), /img_7439\.webp$/);
  assert.equal(w.document.querySelectorAll("#deskbotPhotos .photo-button").length, 12);
  const opener = w.document.querySelector("#deskbotPhotos .photo-button");
  opener.click();
  assert.equal(w.document.getElementById("photoDialog").open, true);
  assert.equal(w.document.getElementById("photoDialogCount").textContent, "1 / 12");
  w.document.dispatchEvent(new w.KeyboardEvent("keydown", { key: "ArrowRight" }));
  assert.equal(w.document.getElementById("photoDialogCount").textContent, "2 / 12");
  w.showPhoto(-1);
  assert.equal(w.document.getElementById("photoDialogCount").textContent, "12 / 12");
  w.closePhoto();
  assert.equal(w.document.getElementById("photoDialog").open, false);
  assert.equal(w.document.activeElement, opener);
});


test("landing navigation adapts on scroll and preserves quick access to existing views", async t => {
  const w = await boot(t);
  assert.equal(w.document.body.dataset.page, "home");
  assert.equal(w.document.body.classList.contains("is-scrolled"), false);
  assert.equal(w.document.getElementById("sectionDock").classList.contains("hidden"), true);
  w.scrollY = 950;
  w.updateNavAppearance();
  assert.equal(w.document.body.classList.contains("is-scrolled"), true);
  assert.equal(w.document.getElementById("sectionDock").classList.contains("hidden"), false);
  w.navigate("sd");
  assert.equal(w.document.body.dataset.page, "sd");
  assert.equal(w.document.getElementById("sectionDock").classList.contains("hidden"), true);
  w.openCustomization();
  assert.equal(w.document.body.dataset.page, "ctrl");
  assert.equal(w.document.getElementById("customizationPanel").open, true);
  assert.equal(w.document.activeElement.tagName, "SUMMARY");
  w.innerWidth = 768;
  w.toggleMenu(false);
  assert.equal(w.document.getElementById("sidebar").inert, true);
  w.toggleMenu(true);
  assert.equal(w.document.body.classList.contains("menu-open"), true);
  w.navigate("music");
  assert.equal(w.document.body.classList.contains("menu-open"), false);
  assert.equal(w.document.getElementById("sidebar").inert, true);
});

test("music play, transport, volume and playlist options preserve the jukebox contract", async t => {
  const w = await boot(t);
  w.navigate("music"); await wait(140);
  w.document.getElementById("jbShuffle").checked = true;
  w.document.getElementById("jbRepeat").checked = true;
  w.document.querySelector("#trackList button").click();
  await wait(140);
  const request = w.__previewRequests.findLast(r => r.cmd === "jukebox" && r.params.action === "play");
  assert.deepEqual(JSON.parse(JSON.stringify(request.params)), {action:"play",query:"music/lofi/rainy_coffee.ogg",genre:"all",volume_pct:72,shuffle:true,repeat_one:true});
  assert.equal(w.document.getElementById("jbNow").textContent, "Rainy Coffee");
  for (const action of ["pause","resume","next","prev","stop"]) {
    await w.jukeboxAction(action);
    assert.equal(w.__previewRequests.at(-1).params.action, action);
  }
  assert.equal(w.document.getElementById("jbNow").textContent, "Đã dừng nhạc");
  w.document.getElementById("jbVol").value = "65";
  await w.setJukeboxVolume();
  assert.equal(w.__previewRequests.at(-1).params.volume_pct, 65);
  w.document.getElementById("jbGenre").value = "ambient";
  await w.loadTracks();
  assert.equal(w.document.querySelectorAll("#trackList .item").length, 1);
  assert.match(w.document.getElementById("trackList").textContent, /Evening Light/);
});

test("alarm create/delete, browser time sync and timer preserve the scheduler contract", async t => {
  const w = await boot(t);
  w.document.getElementById("alHour").value = "8";
  w.document.getElementById("alMin").value = "30";
  w.document.getElementById("alLabel").value = "Tập trung";
  w.document.getElementById("alSound").value = "alarms/sunrise_harp.ogg";
  w.document.getElementById("alScen").value = "morning_wakeup";
  await w.addAlarm();
  const request = w.__previewRequests.findLast(r => r.cmd === "alarm" && r.params.action === "set");
  assert.deepEqual(JSON.parse(JSON.stringify(request.params)), {action:"set",hour:8,minute:30,kind:"alarm",label:"Tập trung",sound:"alarms/sunrise_harp.ogg",scenario:"morning_wakeup",days:127});
  assert.equal(w.document.querySelectorAll("#alarmList .item").length,2);
  assert.match(w.document.getElementById("rtcClock").textContent,/^\d{2}:\d{2}:\d{2}$/);
  w.document.querySelectorAll("#alarmList button.danger")[1].click();
  await wait(250);
  assert.equal(w.document.querySelectorAll("#alarmList .item").length,1);
  w.syncBrowserTime(); await wait(250);
  const sync = w.__previewRequests.findLast(r => r.params.action === "set_time");
  assert.ok(Number.isInteger(sync.params.epoch_utc));
  assert.ok(Number.isFinite(sync.params.tz_offset_hr));
  await w.setTimer();
  assert.deepEqual(JSON.parse(JSON.stringify(w.__previewRequests.at(-1).params)), {action:"timer",timer_min:15,label:"Pomodoro"});
});

test("invalid hours, minutes and timers never send an RPC", async t => {
  const w = await boot(t);
  const before = w.__previewRequests.length;
  w.document.getElementById("alHour").value = "24";
  await w.addAlarm();
  w.document.getElementById("alHour").value = "7";
  w.document.getElementById("alMin").value = "60";
  await w.addAlarm();
  w.document.getElementById("tmMin").value = "0";
  await w.setTimer();
  assert.equal(w.__previewRequests.length,before);
});

test("eye themes, sound packs, display and microphone config retain their RPC payloads", async t => {
  const w = await boot(t);
  w.document.getElementById("eyeThemeSel").value = "cyber_mint";
  w.applyEyeTheme(); await wait(140);
  assert.equal(w.__previewRequests.at(-1).params.theme,"cyber_mint");
  assert.match(w.document.getElementById("homeTheme").textContent,/cyber mint/);
  w.document.getElementById("packSel").value = "synth";
  w.applySoundPack(); await wait(140);
  assert.equal(w.__previewRequests.at(-1).params.pack,"synth");
  w.document.getElementById("mediaPath").value = "wallpapers/custom.bin";
  w.document.getElementById("mediaLayer").value = "background";
  w.showMedia(); await wait(140);
  assert.deepEqual(JSON.parse(JSON.stringify(w.__previewRequests.at(-1).params)), {path:"wallpapers/custom.bin",layer:"background",duration_sec:15});
  w.document.getElementById("micCfgGain1").value = "21";
  w.document.getElementById("micCfgAec").checked = false;
  await w.saveMicConfig(); await wait(140);
  const config = w.__previewRequests.findLast(r=>r.cmd==="mic_debug" && r.params.action==="set_config");
  assert.equal(config.params.mic1_gain_db,21);
  assert.equal(config.params.aec_enabled,false);
  await w.loadMicConfig();
  assert.equal(w.document.getElementById("micCfgGain1").value,"21");
  assert.equal(w.document.getElementById("micCfgAec").checked,false);
});

test("lists explain empty/error results and never execute metadata markup", async t => {
  const w = await boot(t);
  const original = w.sendRpc;
  w.sendRpc = async () => ({ok:true,data:{tracks:[],alarms:[],items:[],recordings:[]}});
  await w.loadTracks(); await w.loadAlarms(); await w.loadSdDir(); await w.loadMicRecordings();
  for (const id of ["trackList","alarmList","sdList","micRecList"]) assert.ok(w.document.querySelector(`#${id} .list-state`));
  w.sendRpc = async () => ({ok:false,error:'<img src=x onerror="alert(1)">'});
  await w.loadTracks(); await w.loadAlarms(); await w.loadSdDir(); await w.loadMicRecordings();
  for (const id of ["trackList","alarmList","sdList","micRecList"]) {
    assert.ok(w.document.querySelector(`#${id} .is-error`));
    assert.equal(w.document.querySelectorAll(`#${id} img`).length,0);
  }
  const hostile = '<img src=x onerror="alert(1)">';
  w.sendRpc = async () => ({ok:true,data:{tracks:[{title:hostile,genre:hostile,path:hostile}],alarms:[{id:1,time:hostile,label:hostile,sound:hostile}]}});
  await w.loadTracks(); await w.loadAlarms();
  assert.equal(w.document.querySelectorAll("#trackList img,#alarmList img").length,0);
  assert.ok(w.document.getElementById("trackList").textContent.includes(hostile));
  w.sendRpc = original;
});

test("a later folder request wins and switching devices clears stale list responses", async t => {
  const w = await boot(t);
  const original = w.sendRpc;
  const waiting = [];
  w.sendRpc = () => new Promise(resolve => waiting.push(resolve));
  w.document.getElementById("sdPath").value = "music";
  const first = w.loadSdDir();
  w.document.getElementById("sdPath").value = "media";
  const second = w.loadSdDir();
  waiting[1]({ok:true,data:{items:[{name:"new.bin",size:8}]}}); await second;
  waiting[0]({ok:true,data:{items:[{name:"old.ogg",size:8}]}}); await first;
  assert.match(w.document.getElementById("sdList").textContent,/new.bin/);
  assert.doesNotMatch(w.document.getElementById("sdList").textContent,/old.ogg/);
  const pending = w.loadTracks();
  w.sendRpc = original;
  w.document.getElementById("deviceId").value = "deskbot-02";
  w.connectWs();
  waiting[2]({ok:true,data:{tracks:[{title:"OLD DEVICE",path:"old.ogg"}]}}); await pending;
  assert.doesNotMatch(w.document.getElementById("trackList").textContent,/OLD DEVICE/);
});

test("mobile navigation traps focus, restores the trigger and releases content when resized", async t => {
  const w = await boot(t);
  for (const width of [320,390,768,1024]) {
    w.innerWidth = width; w.toggleMenu(true);
    const nav = w.document.getElementById("sidebar");
    const buttons = nav.querySelectorAll("button");
    assert.equal(w.document.getElementById("mainContent").inert,true);
    buttons[buttons.length-1].focus();
    w.document.dispatchEvent(new w.KeyboardEvent("keydown",{key:"Tab",bubbles:true,cancelable:true}));
    assert.equal(w.document.activeElement,buttons[0]);
    w.document.dispatchEvent(new w.KeyboardEvent("keydown",{key:"Tab",shiftKey:true,bubbles:true,cancelable:true}));
    assert.equal(w.document.activeElement,buttons[buttons.length-1]);
    w.toggleMenu(false);
    assert.equal(w.document.activeElement.id,"menuToggle");
    assert.equal(w.document.getElementById("mainContent").inert,false);
  }
  w.innerWidth = 1440; w.dispatchEvent(new w.Event("resize"));
  assert.equal(w.document.getElementById("sidebar").inert,false);
  assert.equal(w.document.body.classList.contains("menu-open"),false);
});

test("every form control has an accessible name and upload works from the keyboard", async t => {
  const w = await boot(t);
  for (const el of w.document.querySelectorAll("input,select,audio")) {
    if (el.type === "hidden" || el.tagName === "AUDIO") continue;
    assert.ok(el.getAttribute("aria-label") || el.getAttribute("aria-labelledby") || el.labels?.length, el.id || el.outerHTML);
  }
  let picks = 0;
  w.document.getElementById("filePick").click = () => {picks++;};
  for (const key of ["Enter"," "]) w.document.getElementById("dropzone").dispatchEvent(new w.KeyboardEvent("keydown",{key,bubbles:true,cancelable:true}));
  assert.equal(picks,2);
  w.document.querySelector(".app-header").getBoundingClientRect = () => ({height:184});
  w.measureHeader();
  assert.equal(w.document.documentElement.style.getPropertyValue("--header-height"),"184px");
});

test("SD directory creation, media preview and confirmed delete use original paths", async t => {
  const w = await boot(t);
  w.prompt = () => "media/test_folder";
  await w.mkdirSd(); await wait(140);
  assert.ok(w.__previewRequests.some(r => r.cmd==="sd_mkdir" && r.params.path==="media/test_folder"));
  w.jumpSd("media/gifs/meme"); await wait(140);
  w.document.querySelector("#sdList button.pri").click(); await wait(140);
  const show = w.__previewRequests.findLast(r=>r.cmd==="show_media");
  assert.equal(show.params.path,"gifs/meme/mind_blown.gif");
  w.confirm = () => false;
  const before = w.__previewRequests.length;
  w.document.querySelector("#sdList button.danger").click(); await wait(10);
  assert.equal(w.__previewRequests.length,before);
  w.confirm = () => true;
  w.document.querySelector("#sdList button.danger").click(); await wait(250);
  assert.ok(w.__previewRequests.some(r=>r.cmd==="sd_delete" && r.params.path==="media/gifs/meme/mind_blown.gif"));
  assert.match(w.document.getElementById("sdList").textContent,/Thư mục đang trống/);
});

test("recordings support speaker play, web audio, download and confirmed deletion", async t => {
  const w = await boot(t);
  w.HTMLMediaElement.prototype.play = async () => {};
  w.HTMLMediaElement.prototype.pause = () => {};
  w.HTMLMediaElement.prototype.load = () => {};
  const downloads = [];
  w.HTMLAnchorElement.prototype.click = function(){downloads.push({href:this.getAttribute("href"),name:this.download});};
  await w.loadMicRecordings();
  const buttons = w.document.querySelectorAll("#micRecList button");
  buttons[0].click(); await wait(140);
  assert.ok(w.__previewRequests.some(r=>r.cmd==="mic_debug" && r.params.action==="play" && r.params.path==="recordings/mic_test.wav"));
  buttons[1].click(); await wait(140);
  assert.match(w.document.getElementById("micAudioPlayer").getAttribute("src"),/^\/api\/device\/deskbot-01\/download\/[0-9a-f]{16}$/);
  buttons[2].click(); await wait(140);
  assert.equal(downloads.length,1); assert.equal(downloads[0].name,"mic_test.wav"); assert.match(downloads[0].href,/\?dl=1$/);
  w.confirm = () => true;
  buttons[3].click(); await wait(250);
  assert.match(w.document.getElementById("micRecList").textContent,/Chưa có bản ghi/);
  await w.stopDeskbotAudio();
  assert.equal(w.__previewRequests.at(-1).params.action,"stop_play");
});

test("upload failures restore the action and offline preview never stages files", async t => {
  const w = await boot(t);
  await w.handleFileSelect({name:"new.dbs",arrayBuffer:async()=>new ArrayBuffer(32)});
  const original = w.fetch;
  let uploads = 0;
  w.fetch = async () => {uploads++; throw new Error("network unavailable");};
  await w.stageAndPushFile();
  assert.match(w.document.getElementById("toast").textContent,/Không tải được file/);
  assert.equal(w.document.getElementById("uploadButton").disabled,false);
  assert.equal(w.document.getElementById("uploadButton").dataset.busy,undefined);
  w.previewToggleConnection();
  await w.stageAndPushFile();
  assert.equal(uploads,1);
  w.fetch = original;
});

test("review fixes keep dark buttons legible, brand visible and dock in normal flow", async t => {
  const w=await boot(t);
  const luminance=color=>{
    const channels=color.match(/[\d.]+/g).slice(0,3).map(Number).map(c=>{const v=c/255;return v<=.04045?v/12.92:((v+.055)/1.055)**2.4;});
    return channels[0]*.2126+channels[1]*.7152+channels[2]*.0722;
  };
  const composite=(color,base)=>{
    const channels=color.match(/[\d.]+/g).map(Number),alpha=channels[3]??1;
    return `rgb(${channels.slice(0,3).map((channel,i)=>channel*alpha+base[i]*(1-alpha)).join(',')})`;
  };
  const contrast=(a,b)=>{const x=luminance(a),y=luminance(b);return (Math.max(x,y)+.05)/(Math.min(x,y)+.05);};
  const buttons=w.document.querySelectorAll('.clock-card [data-device-action]');
  for(const button of buttons){const style=w.getComputedStyle(button);assert.ok(contrast(style.color,composite(style.backgroundColor,[11,11,14]))>=4.5,button.textContent);}
  w.previewToggleConnection();
  for(const button of [...buttons,w.document.getElementById('uploadButton')]){
    const style=w.getComputedStyle(button);assert.equal(style.opacity,'1');assert.ok(contrast(style.color,style.backgroundColor)>=3,button.textContent);
  }
  const brand=w.getComputedStyle(w.document.querySelector('.app-header .wordmark small'));
  assert.ok(contrast(composite(brand.color,[11,11,14]),'rgb(11,11,14)')>=4.5);
  assert.equal(w.getComputedStyle(w.document.getElementById('sectionDock')).position,'static');
  assert.ok(w.document.querySelector('.device-refresh svg use[href="#icon-refresh-cw"]'));
  assert.ok(w.document.querySelector('.device-refresh').title);
  assert.equal(w.document.querySelector('.about-deskbot').open,false);
  w.document.querySelector('#connectionNotice button').click();assert.equal(w.document.body.dataset.page,'pair');
  for(const panel of w.document.querySelectorAll('.panel'))assert.equal(panel.parentElement.id,'mainContent');
});

test("telemetry uses true battery thresholds and never invents total RAM or SD capacity", async t=>{
  const w=await boot(t);
  for(const [battery,level] of [[75,'good'],[50,'warn'],[20,'warn'],[19,'low'],[-1,'unknown']]){
    w.updateTelemetry({batt:battery});assert.equal(w.document.getElementById('homeBatteryBar').dataset.level,level);
  }
  w.updateTelemetry({theme:'cyber_mint'});
  assert.match(w.document.getElementById('homePack').textContent,/cyber_mint/);
  assert.doesNotMatch(w.document.getElementById('homePack').textContent,/sound pack/i);
  assert.equal(w.document.getElementById('sdCapacityBar').classList.contains('hidden'),true);
  assert.match(w.document.getElementById('sdCapacityNote').textContent,/chưa có tổng/);
  w.updateTelemetry({sd_free_mb:1024,sd_total_mb:4096});
  assert.equal(w.document.getElementById('sdCapacityBar').value,75);
  assert.equal(w.document.getElementById('sdCapacityBar').classList.contains('hidden'),false);
});

test("eight theme swatches are drafts until Apply and scenario cards can stop playback",async t=>{
  const w=await boot(t),before=w.__previewRequests.length;
  const swatches=w.document.querySelectorAll('.theme-swatch');assert.equal(swatches.length,8);
  swatches[3].click();assert.equal(w.document.getElementById('eyeThemeSel').value,'cyber_mint');
  assert.equal(w.__previewRequests.length,before);assert.equal(swatches[3].getAttribute('aria-pressed'),'true');
  w.applyEyeTheme();await wait(140);assert.equal(w.__previewRequests.at(-1).params.theme,'cyber_mint');
  w.document.querySelector('#scenList button').click();await wait(140);
  assert.equal(w.document.getElementById('quickScenarioBtn').disabled,false);
  const stop=w.document.querySelector('#scenList .is-playing button');assert.match(stop.textContent,/Dừng/);
  stop.click();await wait(140);assert.equal(w.__previewRequests.at(-1).cmd,'stop_scenario');
});

test("volume sliders debounce one command, synchronize and cancel when disconnected",async t=>{
  const w=await boot(t),before=w.__previewRequests.length,input=w.document.getElementById('homeVolume');
  for(const volume of [45,55,65]){input.value=String(volume);w.syncVolumeInput(input);w.scheduleVolume(input);}
  assert.equal(w.document.getElementById('jbVol').value,'65');assert.equal(w.__previewRequests.length,before);
  await wait(450);
  const requests=w.__previewRequests.slice(before).filter(r=>r.cmd==='jukebox');assert.equal(requests.length,1);assert.equal(requests[0].params.volume_pct,65);
  input.value='35';w.scheduleVolume(input);w.previewToggleConnection();const offline=w.__previewRequests.length;await wait(350);assert.equal(w.__previewRequests.length,offline);
});

test("Pomodoro starts from confirmed timer_sec and becomes unavailable offline",async t=>{
  const w=await boot(t),button=w.document.querySelectorAll('.timer-presets button')[1];button.click();
  assert.equal(w.document.getElementById('tmMin').value,'25');assert.equal(button.getAttribute('aria-pressed'),'true');
  assert.equal(w.document.getElementById('timerCountdown').textContent,'--:--');
  await w.setTimer();assert.equal(w.__previewRequests.at(-1).params.timer_min,25);
  assert.match(w.document.getElementById('timerCountdown').textContent,/25:00|24:59/);
  const now=w.Date.now();w.Date.now=()=>now+5000;w.renderStudioTimer();assert.match(w.document.getElementById('timerCountdown').textContent,/24:5[45]/);
  w.previewToggleConnection();assert.equal(w.document.getElementById('timerCountdown').textContent,'--:--');
});

test("editing an alarm preserves its ID and day mask rather than creating a duplicate",async t=>{
  const w=await boot(t);await w.loadAlarms();
  w.editStudioAlarm({id:1,time:'07:00',days:2,kind:1,label:'Lịch cũ',enabled:true});
  w.document.getElementById('alHour').value='9';w.document.getElementById('alMin').value='15';await w.addAlarm();
  const request=w.__previewRequests.findLast(r=>r.cmd==='alarm'&&r.params.action==='set');
  assert.equal(request.params.id,1);assert.equal(request.params.days,2);assert.equal(request.params.kind,'reminder');
  assert.equal(w.document.querySelectorAll('#alarmList .alarm-card').length,1);assert.match(w.document.getElementById('alarmList').textContent,/09:15/);
  const unsupported=await w.sendRpc('alarm',{action:'disable',id:1});assert.equal(unsupported.ok,false);
});

test("SD media chooser traverses folders and selects a path without displaying it prematurely",async t=>{
  const w=await boot(t);await w.openMediaPicker();
  const folder=[...w.document.querySelectorAll('#mediaPickerList button')].find(button=>button.textContent==='meme');assert.ok(folder);folder.click();await wait(140);
  const image=[...w.document.querySelectorAll('#mediaPickerList button')].find(button=>/mind_blown/.test(button.textContent));assert.ok(image);image.click();
  assert.equal(w.document.getElementById('mediaPath').value,'gifs/meme/mind_blown.gif');assert.equal(w.document.getElementById('mediaPicker').open,false);
  assert.equal(w.__previewRequests.some(r=>r.cmd==='show_media'),false);
  w.jumpSd('media/gifs/meme');await wait(140);assert.match(w.document.getElementById('sdBreadcrumb').textContent,/mediagifsmeme/);
});

test("microphone edits stay dirty across reload requests, and clip/drop counters raise alerts",async t=>{
  const w=await boot(t);await w.loadMicConfig();
  const gain=w.document.getElementById('micCfgGain1');gain.value='21';gain.dispatchEvent(new w.Event('change'));
  assert.equal(w.document.getElementById('micDirtyBadge').classList.contains('hidden'),false);
  await w.loadMicConfig();assert.equal(gain.value,'21');
  await w.saveMicConfig();assert.equal(w.document.getElementById('micDirtyBadge').classList.contains('hidden'),true);
  gain.value='24';gain.dispatchEvent(new w.Event('change'));const saving=w.saveMicConfig();gain.value='30';gain.dispatchEvent(new w.Event('change'));await saving;
  assert.equal(gain.value,'30');assert.equal(w.document.getElementById('micDirtyBadge').classList.contains('hidden'),false);
  w.renderStudioMic({mic_clips:2,ref_clips:3,ring_drops:1,mic1_dbfs:-8,mic2_dbfs:-12,mic_dbfs:-3,ref_dbfs:-2,recording:false});
  assert.equal(w.document.querySelectorAll('#micDiagnosticChips .is-alert').length,3);
  assert.equal(w.document.getElementById('mic1Bar').getAttribute('aria-valuenow'),'-8');
});

test("copying endpoints/MCP and exporting filtered logs never includes a real pairing secret",async t=>{
  const w=await boot(t),copied=[];
  Object.defineProperty(w.navigator,'clipboard',{value:{writeText:async text=>copied.push(text)},configurable:true});
  await w.copyMcpConfig();const config=JSON.parse(copied[0]);assert.deepEqual(config.arguments,{action:'status'});
  w.document.querySelector('#endpointBlock dd button').click();await wait(5);assert.equal(copied[1],'ws://localhost/ws/device');
  w.addLog('Không thể kết nối cloud');w.addLog('rpc play_scenario OK','command');w.document.getElementById('logFilter').value='error';w.renderStudioLogs();
  assert.equal(w.document.querySelectorAll('#logBox .item').length,1);assert.match(w.document.getElementById('logBox').textContent,/Không thể/);
  let blob;w.URL.createObjectURL=value=>{blob=value;return 'blob:local-log';};w.URL.revokeObjectURL=()=>{};
  let download;w.HTMLAnchorElement.prototype.click=function(){download=this.download;};w.exportStudioLog();assert.equal(blob.type,'text/plain;charset=utf-8');assert.match(download,/^deskbot-log-.*\.txt$/);
});

test("multiple upload files run serially and finish only after their own SD acknowledgements",async t=>{
  const w=await boot(t);await w.queueStudioFiles([{name:'first.dbs',arrayBuffer:async()=>new ArrayBuffer(32)},{name:'second.dbs',arrayBuffer:async()=>new ArrayBuffer(64)}]);
  assert.equal(w.document.querySelectorAll('.upload-job').length,2);
  const uploading=w.stageAndPushFile();await wait(140);
  assert.equal(w.document.querySelectorAll('.job-state[data-state=done]').length,0);
  assert.equal(w.document.querySelectorAll('.job-state[data-state=waiting]').length,1);
  assert.equal(w.__previewRequests.filter(r=>r.cmd==='sd_pull').length,1);
  await uploading;assert.equal(w.document.querySelectorAll('.job-state[data-state=done]').length,2);
  assert.equal(w.__previewRequests.filter(r=>r.cmd==='sd_pull').length,2);
});

test("negative or late acknowledgements never turn cancelled/error upload jobs into completed ones",async t=>{
  const w=await boot(t);await w.handleFileSelect({name:'fail.dbs',arrayBuffer:async()=>new ArrayBuffer(32)});
  const socket=[...w.__previewSockets][0],original=socket.onmessage;
  socket.onmessage=event=>{const message=JSON.parse(event.data);if(message.type==='sd_pull_ack'){message.ok=false;message.error='SD write failed';}original({data:JSON.stringify(message)});};
  await w.stageAndPushFile();assert.equal(w.document.querySelectorAll('.job-state[data-state=error]').length,1);assert.equal(w.document.querySelectorAll('.job-state[data-state=done]').length,0);
  socket.onmessage=original;
  await w.handleFileSelect({name:'cancel.dbs',arrayBuffer:async()=>new ArrayBuffer(32)});
  const uploading=w.stageAndPushFile();await wait(140);w.previewToggleConnection();await uploading;await wait(250);
  assert.equal(w.document.querySelectorAll('.job-state[data-state=done]').length,0);assert.ok(w.document.querySelector('.job-state[data-state=cancelled]'));
});

test("LVGL9 conversion preview uses the same dimensions and RGB565 data as the staged payload",async t=>{
  const w=await boot(t);let closed=0,clipped=0;
  w.createImageBitmap=async()=>({width:100,height:200,close(){closed++;}});
  w.HTMLCanvasElement.prototype.getContext=function(){const canvas=this;return {clearRect(){},fillRect(){},save(){},restore(){},beginPath(){},arc(){},clip(){clipped++;},drawImage(){},getImageData(){const data=new w.Uint8ClampedArray(canvas.width*canvas.height*4);for(let i=0;i<data.length;i+=4){data[i]=255;data[i+3]=128;}return {width:canvas.width,height:canvas.height,data};}};};
  const file={name:'portrait.png',arrayBuffer:async()=>new ArrayBuffer(8)};
  const converted=await w.prepareStudioUpload(file,'wall466');const view=new DataView(converted.bytes);
  assert.equal(view.getUint16(4,true),466);assert.equal(view.getUint16(6,true),466);assert.equal(converted.preview.width,466);
  assert.equal(view.getUint8(1),0x12);assert.equal(view.getUint16(12,true),0xf800);assert.equal(converted.bytes.byteLength,12+466*466*2);assert.equal(clipped,1);
  const alpha=await w.prepareStudioUpload(file,'sprite64');assert.equal(new DataView(alpha.bytes).getUint8(1),0x14);assert.equal(new Uint8Array(alpha.bytes)[12+64*64*2],128);assert.equal(closed,2);
});


test("upload acknowledgement must match both the staged file_id and destination",async t=>{
  const w=await boot(t);await w.handleFileSelect({name:'match.dbs',arrayBuffer:async()=>new ArrayBuffer(32)});
  const uploading=w.stageAndPushFile();await wait(140);
  const request=w.__previewRequests.findLast(r=>r.cmd==='sd_pull'),socket=[...w.__previewSockets][0];
  socket.onmessage({data:JSON.stringify({type:'sd_pull_ack',ok:true,file_id:'WRONGFILE0000000',dst_path:request.params.dst_path})});
  assert.equal(w.document.querySelectorAll('.job-state[data-state=done]').length,0);
  socket.onmessage({data:JSON.stringify({type:'sd_pull_ack',ok:true,file_id:request.params.file_id,dst_path:'wrong.bin'})});
  assert.equal(w.document.querySelectorAll('.job-state[data-state=waiting]').length,1);
  await uploading;assert.equal(w.document.querySelectorAll('.job-state[data-state=done]').length,1);
});

test("subtitle display mode and speed controls update preview and send RPC payload",async t=>{
  const w=await boot(t);const d=w.document;
  await w.loadSubtitleConfig();
  assert.equal(d.getElementById('subCfgMode').value,'wrap');
  assert.equal(d.getElementById('subCfgSpeed').disabled,true);
  d.getElementById('subCfgMode').value='scroll_circular';
  d.getElementById('subCfgSpeed').value='65';
  w.updateSubtitlePreview();
  const pill=d.getElementById('subPreviewPill');
  assert.equal(pill.dataset.mode,'scroll_circular');
  assert.equal(d.getElementById('subCfgSpeed').disabled,false);
  assert.equal(d.getElementById('subCfgSpeedVal').textContent,'65 px/s');
  await w.saveSubtitleConfig();
  const req=w.__previewRequests.findLast(r=>r.cmd==='subtitle_config'&&r.params?.action==='set');
  assert.equal(req.params.display_mode,'scroll_circular');
  assert.equal(req.params.scroll_speed,65);
  await w.resetSubtitleConfig();
  assert.equal(d.getElementById('subCfgMode').value,'wrap');
  assert.equal(d.getElementById('subCfgSpeed').value,'40');
});

test('eye config synchronizes real ACK-only replies and telemetry without overwriting drafts',async t=>{
  const w=await boot(t);const d=w.document;
  w.updateTelemetry({theme:'night_red'});
  assert.equal(d.getElementById('eyeThemeSel').value,'night_red');
  assert.equal(d.querySelector('[data-theme="night_red"]').getAttribute('aria-pressed'),'true');
  w.chooseTheme('cyber_mint');w.updateTelemetry({theme:'warm_amber'});
  assert.equal(d.getElementById('eyeThemeSel').value,'cyber_mint');
  const saving=w.applyEyeTheme();assert.equal(d.getElementById('eyeApplyBtn').disabled,true);
  await w.applyEyeTheme();await saving;
  const requests=w.__previewRequests.filter(r=>r.cmd==='set_eye_theme');
  assert.equal(requests.length,1);assert.deepEqual(Object.keys(requests[0].params),['theme']);
  assert.match(d.getElementById('homeTheme').textContent,/cyber mint/);
  assert.match(d.getElementById('eyeConfigStatus').textContent,/lưu.*NVS/);
  w.updateTelemetry({theme:'ice_crystal'});
  assert.equal(d.getElementById('eyeThemeSel').value,'ice_crystal');
});

test('eye saves preserve newer drafts, ignore old device replies and expose NVS failures',async t=>{
  const w=await boot(t);const d=w.document;let resolve;
  w.sendRpc=()=>new Promise(r=>resolve=r);w.chooseTheme('night_red');
  let saving=w.applyEyeTheme();w.chooseTheme('warm_amber');
  resolve({ok:true,data:{theme:'night_red',persisted:true}});await saving;
  assert.equal(d.getElementById('eyeThemeSel').value,'warm_amber');
  assert.match(d.getElementById('eyeConfigStatus').textContent,/chưa áp dụng/);
  w.sendRpc=async()=>({ok:false,error:'NVS commit failed'});await w.applyEyeTheme();
  assert.match(d.getElementById('eyeConfigStatus').textContent,/NVS commit failed/);
  assert.match(d.getElementById('homeTheme').textContent,/night red/);
  w.sendRpc=async()=>({ok:true,data:{theme:'warm_amber'}});await w.applyEyeTheme();
  assert.match(d.getElementById('eyeConfigStatus').textContent,/chưa xác nhận lưu NVS/);
  w.sendRpc=()=>new Promise(r=>resolve=r);saving=w.applyEyeTheme();
  d.getElementById('deviceId').value='deskbot-02';w.connectWs();
  resolve({ok:true,data:{theme:'night_red',persisted:true}});await saving;
  assert.doesNotMatch(d.getElementById('homeTheme').textContent,/night red/);
  assert.equal(d.getElementById('eyeApplyBtn').dataset.busy,'false');
});

test('subtitle loads and saves preserve edits made while waiting; legacy ACK does not claim NVS',async t=>{
  const w=await boot(t);const d=w.document;let resolve, sentParams;
  w.sendRpc=(cmd,params)=>{sentParams=params;return new Promise(r=>resolve=r);};
  const loading=w.loadSubtitleConfig();d.getElementById('subCfgSpeed').value='90';
  resolve({ok:true,data:{scroll_speed:40}});await loading;
  assert.equal(d.getElementById('subCfgSpeed').value,'90');
  const saving=w.saveSubtitleConfig();d.getElementById('subCfgSpeed').value='110';
  resolve({ok:true,data:{...sentParams,scroll_speed:90}});await saving;
  assert.equal(d.getElementById('subCfgSpeed').value,'110');
  assert.match(d.getElementById('toast').textContent,/chưa xác nhận lưu NVS/);
  w.sendRpc=async()=>({ok:false,error:'NVS failure'});await w.saveMicConfig();
  assert.match(d.getElementById('toast').textContent,/thất bại.*NVS failure/);
  assert.equal(d.getElementById('saveMicConfigButton').dataset.busy,'false');
});

test('scenario playback keeps authored duration and never invents a 12-second completion',async t=>{
  const w=await boot(t);const calls=[],timers=[];const original=w.setTimeout;
  w.setTimeout=(fn,ms,...args)=>{timers.push(ms);return original(fn,ms,...args)};
  w.sendRpc=async(cmd,params)=>{calls.push({cmd,params});return {ok:true,data:{duration_ms:48000,prepare_ms:800,loop:false}}};
  await w.playScenario({family:'act_birthday'});
  assert.equal(calls[0].params.duration_sec,0);assert.ok(timers.includes(48800));assert.equal(timers.includes(12000),false);
  timers.length=0;w.sendRpc=async()=>({ok:true,data:{duration_ms:6500,loop:true}});
  await w.playScenario({family:'mus_edm_rave__v1'});assert.equal(timers.includes(6500),false);
  timers.length=0;w.sendRpc=async()=>({ok:true,data:{ok:true}});
  await w.playScenario({family:'act_magic'});assert.equal(timers.includes(12000),false);
});

test('voice gateway admin tab renders overview safely without XSS, saves policy and device config',async t=>{
  const w=await boot(t);const d=w.document;
  const calls=[];
  w.fetch=async(url,opts={})=>{
    calls.push({url:String(url),method:opts.method||'GET',body:opts.body?JSON.parse(opts.body):null});
    if(String(url).includes('/api/admin/voice-gateway/overview')) {
      return {ok:true,status:200,json:async()=>({
        ok:true,day:'2026-12-23',
        policy:{enabled:true,public_ws_url:'wss://voice.chotdiy.store/voice',default_device_daily_minutes:30,fleet_daily_minutes:120,max_concurrent_sessions:5},
        fleet_today:{sessions:3,duration_sec:180,input_tokens:500,output_tokens:200,barge_in_count:1,active_devices_today:1,fleet_used_sec:180,fleet_limit_sec:7200},
        devices:[{device_id:'deskbot-01',mode:'nemo_pilot',preset:'vi_general',language:'vi-VN',usage_today:{used_sec:180,limit_sec:1800,sessions:3}}],
        recent_sessions:[{session_id:'s1',device_id:'deskbot-01',duration_sec:3,input_tokens:0,output_tokens:0,barge_in_count:0,underruns:0,close_reason:'<img src=x onerror=alert(1)>',created_at:1798005317}],
      })};
    }
    if(String(url).includes('/api/device/deskbot-01/voice-config') && (opts.method||'GET')==='GET') {
      return {ok:true,status:200,json:async()=>({
        ok:true,
        config:{device_id:'deskbot-01',mode:'nemo_pilot',preset:'vi_general',language:'vi-VN',voice:'Aoede',voice_catalog:{voices:['','Aoede','Leda']},idle_seconds:20,max_seconds:300,daily_minutes_override:null,config_version:3,gateway_enabled:true,usage_today:{used_sec:180,limit_sec:1800,sessions:3}},
      })};
    }
    if(String(url).includes('/api/admin/voice-gateway/policy') && opts.method==='PUT') {
      return {ok:true,status:200,json:async()=>({ok:true})};
    }
    if(String(url).includes('/api/device/deskbot-01/voice-config') && opts.method==='PUT') {
      return {ok:true,status:200,json:async()=>({
        ok:true,pushed:true,
        config:{device_id:'deskbot-01',mode:'nemo_pilot',preset:'english_practice',language:'en-US',voice:'Leda',idle_seconds:25,max_seconds:240,daily_minutes_override:15,config_version:4,gateway_enabled:true,usage_today:{used_sec:180,limit_sec:900,sessions:3}},
      })};
    }
    return {ok:false,status:404,json:async()=>({ok:false,error:'Not found'})};
  };

  w.navigate('voice');
  assert.equal(d.querySelector('.panel.active').id,'tab-voice');
  await w.loadVoiceGatewayPanel();
  assert.equal(d.getElementById('vgPolicyBadge').textContent,'Đang bật');
  assert.equal(d.getElementById('vgSessionList').querySelectorAll('img').length,0);
  assert.match(d.getElementById('vgSessionList').textContent,/<img src=x onerror=alert\(1\)>/);
  assert.equal(d.getElementById('vgDevVoice').value,'Aoede');

  // Toggle Kill Switch & save policy
  d.getElementById('vgPolicyEnabled').checked=false;
  await w.saveVoicePolicy();
  const polCall=calls.find(c=>c.method==='PUT'&&c.url.includes('/api/admin/voice-gateway/policy'));
  assert.ok(polCall);
  assert.equal(polCall.body.enabled,false);

  // Update per-device config
  d.getElementById('vgDevPreset').value='english_practice';
  d.getElementById('vgDevLang').value='en-US';
  d.getElementById('vgDevVoice').value='Leda';
  d.getElementById('vgDevIdleSec').value='25';
  d.getElementById('vgDevMaxSec').value='240';
  d.getElementById('vgDevQuotaOverride').value='15';
  await w.saveDeviceVoiceConfig(false);
  const devCall=calls.find(c=>c.method==='PUT'&&c.url.includes('/api/device/deskbot-01/voice-config'));
  assert.ok(devCall);
  assert.deepEqual(devCall.body,{expected_config_version:3,mode:'nemo_pilot',preset:'english_practice',language:'en-US',voice:'Leda',idle_seconds:25,max_seconds:240,daily_minutes_override:15});
  assert.match(d.getElementById('vgDeviceStatus').textContent,/gửi cài đặt kết nối/);
});
