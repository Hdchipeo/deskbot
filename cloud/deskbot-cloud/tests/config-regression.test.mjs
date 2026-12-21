import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import crypto from 'node:crypto';
import {configDashboard,dashboardSources,wait} from './helpers/config-dashboard.mjs';
const toast=w=>w.document.getElementById('toast').textContent;

test('old baseline fixtures match verified rolled-back production bytes',()=>{
  const manifest=JSON.parse(fs.readFileSync(new URL('fixtures/production-e7d9f281/manifest.json',import.meta.url)));
  const source=dashboardSources(true);
  for(const [key,name] of [['html','index.html'],['studio','studio.js']])assert.equal(crypto.createHash('sha256').update(source[key]).digest('hex'),manifest.files[name].sha256);
});

test('before/after: live telemetry synchronizes selected eyes',async t=>{
  for(const legacy of [true,false]){const w=await configDashboard(t,legacy);w.updateTelemetry({theme:'night_red'});assert.equal(w.document.getElementById('eyeThemeSel').value,legacy?'emo_classic':'night_red');}
});

test('before/after: ACK-only updates displayed eyes and does not force blink sound',async t=>{
  for(const legacy of [true,false]){const w=await configDashboard(t,legacy);let params;w.sendRpc=async(cmd,p)=>{params=p;return {ok:true,data:{theme:'cyber_mint'}}};w.document.getElementById('eyeThemeSel').value='cyber_mint';await w.applyEyeTheme();await wait(0);assert.equal(params.blink_sound,legacy?true:undefined);assert.match(w.document.getElementById('homeTheme').textContent,legacy?/emo classic/:/cyber mint/);}
});

test('rejects firmware fallback to a different eye theme instead of reporting success',async t=>{
  const w=await configDashboard(t);w.chooseTheme('night_red');w.sendRpc=async()=>({ok:true,data:{theme:'emo_classic',persisted:true}});await w.applyEyeTheme();assert.match(toast(w),/không khớp/);assert.equal(w.document.getElementById('eyeThemeSel').value,'night_red');
});

test('before/after: failed NVS is never displayed as a successful mic or subtitle save',async t=>{
  for(const legacy of [true,false]){const w=await configDashboard(t,legacy);w.sendRpc=async()=>({ok:true,data:{persisted:false}});await w.saveSubtitleConfig();assert.match(toast(w),legacy?/Đã áp dụng.*NVS/:/thất bại/);await w.saveMicConfig();assert.match(toast(w),legacy?/Đã áp dụng.*NVS/:/thất bại/);}
});

test('empty legacy ACK requires readback; readback never proves NVS persistence',async t=>{
  const w=await configDashboard(t);const calls=[];w.chooseTheme('night_red');w.sendRpc=async(cmd,p)=>{calls.push(cmd);return cmd==='get_status'?{ok:true,data:{theme:'night_red',persisted:true}}:{ok:true,data:{}}};await w.applyEyeTheme();assert.deepEqual(calls,['set_eye_theme','get_status']);assert.match(toast(w),/chưa xác nhận lưu NVS/);
});

test('mismatched mic echo preserves requested edit and warns instead of accepting defaults',async t=>{
  const w=await configDashboard(t);const el=w.document.getElementById('micCfgGain1');el.value='21';el.dispatchEvent(new w.Event('input'));w.sendRpc=async(cmd,p)=>({ok:true,data:{...p,mic1_gain_db:24,persisted:true}});await w.saveMicConfig();assert.match(toast(w),/không khớp/);assert.equal(el.value,'21');assert.equal(w.document.getElementById('micDirtyBadge').classList.contains('hidden'),false);
});

test('cached or stale online status must be probed before any configuration write',async t=>{
  const w=await configDashboard(t);const now=w.Date.now();w.Date.now=()=>now+60000;const calls=[];w.sendRpc=async(cmd)=>{calls.push(cmd);return {ok:false,error:'No live device'}};await w.applyEyeTheme();assert.deepEqual(calls,['get_status']);assert.match(toast(w),/No live device/);
});

test('legacy readback failure preserves eye draft and never retries a write',async t=>{
  const w=await configDashboard(t);w.chooseTheme('night_red');const calls=[];w.sendRpc=async cmd=>{calls.push(cmd);return cmd==='get_status'?{ok:false,error:'read timeout'}:{ok:true,data:{}}};await w.applyEyeTheme();assert.deepEqual(calls,['set_eye_theme','get_status']);assert.match(toast(w),/chưa đọc lại được.*read timeout/);assert.equal(w.document.getElementById('eyeThemeSel').value,'night_red');
});

test('stale preflight cannot send a write after switching devices',async t=>{
  const w=await configDashboard(t);const now=w.Date.now();w.Date.now=()=>now+60000;let resolve;const calls=[];w.sendRpc=cmd=>{calls.push(cmd);return new Promise(r=>resolve=r)};const saving=w.applyEyeTheme();w.document.getElementById('deviceId').value='deskbot-02';w.connectWs();resolve({ok:true,data:{theme:'night_red'}});await saving;assert.deepEqual(calls,['get_status']);assert.equal(w.document.getElementById('eyeApplyBtn').dataset.busy,'false');
});

test('subtitle color comparison accepts hex case but rejects missing echo plus unavailable readback',async t=>{
  const w=await configDashboard(t);w.sendRpc=async(cmd,p)=>({ok:true,data:{...p,text_color:String(p.text_color).toUpperCase(),persisted:true}});await w.saveSubtitleConfig();assert.match(toast(w),/Đã áp dụng.*lưu.*NVS/);
  w.sendRpc=async(cmd,p)=>p.action==='set'?{ok:true,data:{}}:{ok:false,error:'read failed'};await w.saveSubtitleConfig();assert.match(toast(w),/thất bại.*read failed/);
});

test('before/after: a matching legacy config ACK never proves that NVS was written',async t=>{
  for(const legacy of [true,false]){
    const w=await configDashboard(t,legacy);w.sendRpc=async(cmd,p)=>({ok:true,data:{...p}});
    await w.saveMicConfig();assert.match(toast(w),legacy?/Đã áp dụng.*lưu NVS/:/chưa xác nhận lưu NVS/);
    await w.saveSubtitleConfig();assert.match(toast(w),legacy?/Đã áp dụng.*NVS/:/chưa xác nhận lưu NVS/);
  }
});
