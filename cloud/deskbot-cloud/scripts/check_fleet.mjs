// Live test. Read-only unless --volume-test is explicitly selected.
import assert from 'node:assert/strict';
import {setTimeout as wait} from 'node:timers/promises';
import {DeviceClient} from './deploy_sd_bundle.mjs';

const [a,b,...flags]=process.argv.slice(2);
assert(a && b && a!==b && flags.every(f=>f==='--volume-test'), 'Specify two distinct device IDs [--volume-test]');
const key=process.env.DASHBOARD_ADMIN_KEY;
assert(key,'Missing admin key');
const clients=[a,b].map(id=>new DeviceClient('https://deskbot-api.chotdiy.store',id,{timeoutMs:20000}));
const parallel=fn=>Promise.all(clients.map(fn));
const volume=(c,v)=>c.rpc('set_audio_config',v===undefined ? {} : {volume_pct:v}).then(r=>r.volume_pct);
const levels=()=>parallel(c=>volume(c));
try {
  const status=await parallel(c=>c.connect(key));
  for(const [i,s] of status.entries()){
    console.log(clients[i].device,s.ble_adv_name,s.voice_state??'unknown',s.sd_mounted,s.scenarios,s.dma_free);
    assert.equal(s.mic_rec,false);
  }
  if(flags.includes('--volume-test')){
    const initial=await levels();
    assert(initial.every(n=>Number.isInteger(n)&&n>=0&&n<=100));
    console.log('original',initial);
    try{
      for(const i of [0,1]){
        const expected=[...initial];
        expected[i]=[1,2,3].map(n=>initial[i]>3 ? initial[i]-n : initial[i]+n).find(v=>!initial.includes(v));
        assert.equal(await volume(clients[i],expected[i]),expected[i]);
        await wait(400);
        const actual=await levels();
        console.log('target',clients[i].device,actual);
        assert.deepEqual(actual,expected);
        await volume(clients[i],initial[i]);
        assert.deepEqual(await levels(),initial);
      }
    } finally {
      const restored=await Promise.allSettled(clients.map(async(c,i)=>{
        if(await volume(c)!==initial[i])await volume(c,initial[i]);
      }));
      assert(restored.every(x=>x.status==='fulfilled'),'Check volume restoration');
      assert.deepEqual(await levels(),initial);
      console.log('restored',initial);
    }
  }
}finally{for(const c of clients)c.ws?.terminate();}
