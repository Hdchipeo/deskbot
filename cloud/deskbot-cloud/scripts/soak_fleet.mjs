// Read-only paired exercise. Keep output outside the repository. No speech or credentials logged.
import {DeviceClient} from './deploy_sd_bundle.mjs';
import {setTimeout as sleep} from 'node:timers/promises';
import {randomUUID} from 'node:crypto';
import assert from 'node:assert/strict';

const [a,b,duration='3600']=process.argv.slice(2);
assert(a && b && a!==b && Number(duration)>0);
const ids=[a,b],clients=[],start=Date.now(),end=start+Number(duration)*1000;
const counts=ids.map(()=>({ok:0,fail:0,min_dma:null,min_sram:null}));
async function sample(i,req_id){
  const id=ids[i],begin=Date.now();
  let c=clients[i];
  try{
    if(c?.ws?.readyState!==1){
      c=new DeviceClient('https://deskbot-api.chotdiy.store',id,{timeoutMs:12000});
      clients[i]=c;
      await c.connect(process.env.DASHBOARD_ADMIN_KEY);
    }
    const response=c.wait('rpc:'+req_id,8000);
    c.ws.send(JSON.stringify({type:'rpc',device_id:id,req_id,cmd:'get_status',params:{}}));
    const r=await response;
    if(!r.ok) throw Error('rejected');
    if(r.device_id!==id || (r.data.device_id && r.data.device_id!==id))throw Error('WRONG DEVICE');
    const {dma_free,internal_free,sd_mounted,scenarios,voice_state,ble_adv_name}=r.data;
    counts[i].ok++;
    counts[i].min_dma=Math.min(counts[i].min_dma??Infinity,dma_free);
    counts[i].min_sram=Math.min(counts[i].min_sram??Infinity,internal_free);
    return {id,ok:true,ms:Date.now()-begin,dma_free,internal_free,sd_mounted,scenarios,voice_state,ble_adv_name};
  }catch(e){
    c?.ws?.terminate();clients[i]=null;
    if(e.message==='WRONG DEVICE')throw e;
    counts[i].fail++;
    return {id,ok:false,ms:Date.now()-begin,reason:e.message.includes('timeout')?'timeout':'unavailable'};
  }
}
try{
  for(;;){
    const time=Date.now(),rid=randomUUID();
    const results=await Promise.all(ids.map((_,i)=>sample(i,rid)));
    console.log(JSON.stringify({at:new Date(time).toISOString(),results}));
    if(time>=end)break;
    await sleep(Math.min(Math.max(500,time+30000-Date.now()),Math.max(0,end-Date.now())));
  }
  console.log(JSON.stringify({elapsed_ms:Date.now()-start,counts}));
  if(counts.some(c=>c.fail>0))process.exitCode=1;
}finally{for(const client of clients)client?.ws?.terminate();}
