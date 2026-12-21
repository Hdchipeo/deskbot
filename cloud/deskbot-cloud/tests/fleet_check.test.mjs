import test from 'node:test';
import assert from 'node:assert/strict';
import {inspectFleet} from '../src/fleet_check.mjs';

test('Hub preflight never associates an unclaimed device or returns endpoints',async()=>{
  const env={MCP_HUB_API_KEY:'fixture-key',NEMO_DB:{prepare:()=>({all:async()=>({results:[
    {device_id:'bot-a',claimed:1,mcp_device_id:'fixture-a'},
    {device_id:'bot-b',claimed:0,mcp_device_id:null}
  ]})})}};
  const a={id:'fixture-a',endpoint:'fixture-private-url'};
  const check=devices=>inspectFleet(env,async(url,init)=>{
    assert.equal(init.headers['X-API-Key'],'fixture-key');
    assert.equal(init.method,'GET');
    return Response.json(devices);
  });
  const result=await check([a]);
  assert.equal(result.devices[0].binding,'distinct_in_inventory');
  assert.equal(result.devices[1].binding,'pending_link');
  assert(!JSON.stringify(result).includes('fixture'));
  assert.equal((await check([a,{...a,id:'fixture-b'}])).devices[0].binding,'shared_endpoint');
  assert.equal((await check([])).devices[0].binding,'missing_or_ambiguous');
});

import {auditMemoryScope} from '../src/hub_scope.mjs';
test('detects shared or foreign memory grants and fails closed on incomplete inventory',async()=>{
  const rows=[{device_id:'bot-a',mcp_device_id:'first'},{device_id:'bot-b',mcp_device_id:'second'}];
  const check=fn=>auditMemoryScope({MCP_HUB_API_KEY:'test'},[{id:'first'},{id:'second'}],rows,fn);
  const result=await check(async()=>Response.json([{id:'nemo_memory_bot-a',is_enabled:true}]));
  assert.equal(result[0].other_devices_with_tool,1);
  assert.equal(result[1].foreign_grants_on_device,1);
  assert.equal(result[1].own_tool_enabled,false);
  const missing=await check(async()=>new Response(null,{status:401}));
  assert.equal(missing[0].verified_inventory,false);
});

import {enrollHub} from '../src/hub_enrollment.mjs';
import {createHash} from 'node:crypto';
test('paired board requires explicit approval, distinct agent, isolation and matching key',async()=>{
  const endpoint=n=>'wss://api.xiaozhi.me/mcp/?token=a.'+Buffer.from(JSON.stringify({
    purpose:'mcp-endpoint',agentId:n,endpointId:'agent_'+n,exp:2e9
  })).toString('base64url')+'.test';
  const body=JSON.stringify({id:'bot-b',name:'B',endpoint:endpoint(2),deadline:Date.now()+10000});
  const key='b'.repeat(43),hash=s=>createHash('sha256').update(s).digest('hex');
  const request=()=>new Request('https://local.test/',{method:'POST',body,headers:{'X-Device-Secret':key}});
  let linked=false;
  const env={MCP_HUB_API_KEY:'fixture',DESKBOT_DO:{getByName:()=>({disconnectClients:async()=>{}})},
    NEMO_DB:{prepare:sql=>({bind:()=>({first:async()=>{
      if(sql.startsWith('SELECT key_hash'))return {key_hash:hash(key),key_version:1};
      if(sql.startsWith('SELECT owner_user_id'))return {owner_user_id:'owner',ownership_version:1};
      if(sql.startsWith('SELECT count'))return {n:0};
      if(sql.startsWith('UPDATE devices')){linked=true;return {device_id:'bot-b'};}
      throw Error(sql);
    }})})}};
  const devices=[{id:'bot-a',endpoint_url:endpoint(2)}];
  const stub=async(url,init)=>{
    if(url.endsWith('/api/devices')){
      if(init.method==='POST')devices.push({...JSON.parse(init.body),status:'online'});
      return Response.json(devices);
    }
    const id=url.includes('/bot-a/')?'bot-a':'bot-b';
    return Response.json([{id:'nemo_memory_'+id,is_device_enabled:true}]);
  };
  assert.equal((await enrollHub(request(),env,stub)).reason,'not_approved');
  env.FLEET_APPROVAL=hash(body);
  Object.defineProperty(crypto.subtle,'timingSafeEqual',{value:(a,b)=>Buffer.from(a).equals(Buffer.from(b)),configurable:true});
  try{
    assert.equal((await enrollHub(request(),env,stub)).reason,'agent_in_use');
    assert.equal(linked,false);
    devices[0].endpoint_url=endpoint(1);
    assert.equal((await enrollHub(request(),env,stub)).ok,true);
    assert.equal(linked,true);
  }finally{delete crypto.subtle.timingSafeEqual;}
});
