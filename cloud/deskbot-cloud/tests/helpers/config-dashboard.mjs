import fs from 'node:fs';
import {gunzipSync} from 'node:zlib';
import {JSDOM} from 'jsdom';
const root=new URL('../../',import.meta.url);
export const wait=ms=>new Promise(resolve=>setTimeout(resolve,ms));
export function dashboardSources(legacy=false){
  const read=(name,path)=>legacy?gunzipSync(fs.readFileSync(new URL('tests/fixtures/production-e7d9f281/'+name+'.gz',root))).toString():fs.readFileSync(new URL(path,root),'utf8');
  return {html:read('index.html','public/index.html'),studio:read('studio.js','public/assets/studio.js')};
}
export async function configDashboard(t,legacy=false){
  const {html,studio}=dashboardSources(legacy);const dom=new JSDOM(html,{url:'http://local.test/',runScripts:'outside-only'});t.after(()=>dom.window.close());const w=dom.window;
  if (legacy) w.document.getElementById("deviceId").value="deskbot-01";
  w.localStorage.setItem("nemo-studio-device:preview:Dữ liệu minh họa", "deskbot-01");
  w.confirm = () => true;
  w.scrollTo=()=>{};w.HTMLElement.prototype.scrollIntoView=()=>{};
  w.eval(fs.readFileSync(new URL('scripts/preview-fixture.js',root),'utf8'));
  w.eval(studio+'\n'+[...html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)].map(m=>m[1]).join('\n'));
  await wait(400);return w;
}
