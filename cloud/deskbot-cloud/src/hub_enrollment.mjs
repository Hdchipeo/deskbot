import {verifyDeviceAuth} from './device_auth.mjs';
import {listMcpDevices,memoryToolIdForDevice,syncDeviceMemoryTool} from './mcp_hub_client.mjs';
import {hubRequest,memoryGrants,auditMemoryScope} from './hub_scope.mjs';

// Compare routing identities only. The Hub authenticates the endpoint with XiaoZhi.
export function endpointIdentity(endpoint){
  try {
    const url=new URL(endpoint);
    if(url.origin!=='wss://api.xiaozhi.me'||url.username||url.password||url.hash||
       !/^\/mcp\/?$/.test(url.pathname)||[...url.searchParams].length!==1)return null;
    const token=url.searchParams.get('token');
    if(!token || !/^[\w-]+\.[\w-]+\.[\w-]+$/.test(token))return null;
    const payload=token.split('.')[1].replace(/-/g,'+').replace(/_/g,'/');
    const claims=JSON.parse(atob(payload.padEnd(Math.ceil(payload.length/4)*4,'=')));
    if(claims.purpose!=='mcp-endpoint'||!claims.agentId||!claims.endpointId)return null;
    return {agent:String(claims.agentId),endpoint:claims.endpointId,expires:claims.exp};
  } catch{return null;}
}

export async function enrollHub(request,env,fetchImpl=fetch){
  const fail=reason=>({ok:false,reason});
  if(!env.FLEET_APPROVAL || !env.MCP_HUB_API_KEY)return fail('not_approved');
  const raw=await request.text();
  if(raw.length>4096)return fail('invalid_request');
  const hash=new Uint8Array(await crypto.subtle.digest('SHA-256',new TextEncoder().encode(raw)));
  if(Array.from(hash,b=>b.toString(16).padStart(2,'0')).join('')!==env.FLEET_APPROVAL)return fail('not_approved');
  const {id,endpoint,name,deadline}=JSON.parse(raw);
  if(!(deadline>Date.now())||!(await verifyDeviceAuth(request,env,id)))return fail('expired_or_invalid');
  const identity=endpointIdentity(endpoint);
  if(!identity || !(identity.expires>Date.now()/1000))return fail('invalid_endpoint');
  const device=await env.NEMO_DB.prepare('SELECT owner_user_id,mcp_device_id,ownership_version FROM devices WHERE device_id=?').bind(id).first();
  if(!device?.owner_user_id || device.mcp_device_id)return fail('not_pending');
  const fetchSafe=(url,init)=>fetchImpl(url,{...init,redirect:'manual',signal:AbortSignal.timeout(8000)});
  const inventory=()=>listMcpDevices({apiKey:env.MCP_HUB_API_KEY,baseUrl:env.MCP_HUB_BASE_URL,fetchImpl:fetchSafe});
  const hub=await inventory();
  if(!hub.ok)return fail('hub_unavailable');
  for(const d of hub.devices){
    if(d.id===id){
      if(d.endpoint!==endpoint)return fail('id_in_use');
      continue;
    }
    const other=endpointIdentity(d.endpoint);
    if(!other)return fail('unverifiable_existing_endpoint');
    if(identity.agent===other.agent||identity.endpoint===other.endpoint)return fail('agent_in_use');
  }
  if(!hub.devices.some(d=>d.id===id)){
    const created=await hubRequest(env,'/api/devices',{id,name,endpoint_url:endpoint},fetchImpl);
    if(!created.ok)return fail('creation_failed');
  }
  const after=await inventory();
  const target=after.devices.find(d=>d.id===id && d.endpoint===endpoint);
  if(!target)return fail('verify_registration');
  const tool=memoryToolIdForDevice(id);
  const grants=await memoryGrants(env,id,fetchImpl);
  if(!grants)return fail('unverified_permissions');
  for(const foreign of grants.filter(t=>t!==tool)){
    const disabled=await hubRequest(env,'/api/devices/'+id+'/tools/'+encodeURIComponent(foreign),{is_enabled:false},fetchImpl);
    if(!disabled.ok)return fail('cannot_isolate');
  }
  if(!target.online)return fail('waiting_for_xiaozhi');
  const [scope]=await auditMemoryScope(env,after.devices,[{device_id:id,mcp_device_id:id}],fetchImpl);
  if(!scope.verified_inventory||scope.other_devices_with_tool||scope.foreign_grants_on_device!==0)return fail('unsafe_grants');
  // Bootstrap only an empty tool. Personal content requires a separate owner sync.
  const existing=await env.NEMO_DB.prepare('SELECT count(*) AS n FROM user_memories WHERE device_id=?').bind(id).first();
  if(!existing.n && !scope.own_tool_enabled){
    const result=await syncDeviceMemoryTool({deviceId:id,mcpDeviceId:id,memories:[],apiKey:env.MCP_HUB_API_KEY,
      baseUrl:env.MCP_HUB_BASE_URL,fetchImpl:fetchSafe});
    if(!result.ok)return fail('tool_setup_failed');
    const [final]=await auditMemoryScope(env,after.devices,[{device_id:id,mcp_device_id:id}],fetchImpl);
    if(!final.verified_inventory||final.other_devices_with_tool||!final.own_tool_enabled||final.foreign_grants_on_device!==0)return fail('tool_scope_failed');
  }
  const linked=await env.NEMO_DB.prepare(
    'UPDATE devices SET mcp_device_id=? WHERE device_id=? AND owner_user_id=? AND ownership_version=? AND mcp_device_id IS NULL RETURNING device_id'
  ).bind(id,id,device.owner_user_id,device.ownership_version).first();
  if(!linked)return fail('binding_changed');
  await env.DESKBOT_DO.getByName(id).disconnectClients();
  return {ok:true,device_id:id};
}
