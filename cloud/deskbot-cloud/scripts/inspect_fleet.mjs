// Read-only operator verification. Run with node --env-file=.env.local scripts/inspect_fleet.mjs ID_A ID_B
import {isValidDeviceId} from '../src/device_auth.mjs';
import assert from 'node:assert/strict';
const ids=process.argv.slice(2);
assert(ids.length>=2 && ids.every(isValidDeviceId) && new Set(ids).size===ids.length,'Pass distinct device IDs');
const base='https://deskbot-api.chotdiy.store';
const key=process.env.DASHBOARD_ADMIN_KEY;
assert(key,'Missing admin key');
const request=(path,init={})=>fetch(base+path,{...init,redirect:'error',signal:AbortSignal.timeout(30000)});
const path='/api/fleet/mcp-check';
assert.equal((await request(path)).status,403,'Anonymous Hub inspection should be denied');
const login=await request('/api/auth/login',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({key})});
assert.equal(login.status,200,'Admin authentication failed');
const headers={Cookie:login.headers.get('set-cookie').split(';')[0]};
const res=await request(path,{headers});
assert.equal(res.status,200,'Hub not available');
const audit=await res.json();
assert(audit.ok && audit.hub_count>=ids.length);
const results=await Promise.all(ids.map(async id=>{
  const binding=audit.devices.find(d=>d.device_id===id);
  const permissions=audit.scope.find(d=>d.device_id===id);
  const status=await (await request('/api/device/'+id+'/status',{headers})).json();
  return {id,cloud:status.device_id===id && status.online===true,claimed:binding?.claimed===true,
    hub:binding?.online===true,distinct:binding?.binding==='distinct_in_inventory',
    isolated:permissions?.verified_inventory===true && permissions.own_tool_enabled===true &&
      permissions.foreign_grants_on_device===0 && permissions.other_devices_with_tool===0};
}));
console.log(JSON.stringify({at:new Date().toISOString(),hub_count:audit.hub_count,results}));
if(results.some(({id,...checks})=>!Object.values(checks).every(Boolean)))process.exitCode=1;
