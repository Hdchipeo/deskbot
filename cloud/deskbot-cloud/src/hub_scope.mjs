import { DEFAULT_MCP_HUB_BASE_URL, memoryToolIdForDevice } from "./mcp_hub_client.mjs";

export async function hubRequest(env,path,body,fetchImpl=fetch) {
  if(!env.MCP_HUB_API_KEY) throw Error("Missing Hub key");
  const base=(env.MCP_HUB_BASE_URL || DEFAULT_MCP_HUB_BASE_URL).replace(/\/+$/,"");
  return fetchImpl(base+path,{
    method:body ? "POST" : "GET", redirect:"manual",signal:AbortSignal.timeout(8000),
    headers:{"X-API-Key":env.MCP_HUB_API_KEY,"Content-Type":"application/json"},
    body:body ? JSON.stringify(body) : undefined
  });
}

// Never return names, content, endpoint tokens or logs in the operator report.
export async function memoryGrants(env,hubId,fetchImpl=fetch) {
  if(!hubId || hubId==="." || hubId==="..") return null;
  try{
    const response=await hubRequest(env,"/api/devices/"+encodeURIComponent(hubId)+"/tools",null,fetchImpl);
    if(!response.ok)return null;
    const data=await response.json();
    const tools=Array.isArray(data)?data:data?.tools;
    if(!Array.isArray(tools))return null;
    const enabled=[];
    for(const entry of tools){
      const tool=entry.tool_id || entry.id;
      if(typeof tool!=="string")return null;
      if(!tool.startsWith("nemo_memory_"))continue;
      const grant=entry.is_device_enabled ?? entry.is_enabled ?? entry.enabled;
      if(![false,true,0,1].includes(grant))return null;
      if(grant)enabled.push(tool);
    }
    return enabled;
  }catch{return null;}
}

export async function auditMemoryScope(env,inventory,rows,fetchImpl=fetch) {
  const grants=new Map();
  for(const entry of inventory){
    grants.set(entry.id,await memoryGrants(env,entry.id,fetchImpl));
  }
  return rows.map(row=>{
    const id=memoryToolIdForDevice(row.device_id);
    const own=grants.get(row.mcp_device_id);
    return {
      device_id:row.device_id,
      verified_inventory:grants.size===inventory.length && [...grants.values()].every(Boolean),
      own_tool_enabled:own?.includes(id) ?? null,
      foreign_grants_on_device:own?.filter(tool=>tool!==id).length ?? null,
      other_devices_with_tool:[...grants].filter(([hub,tools])=>hub!==row.mcp_device_id && tools?.includes(id)).length
    };
  });
}
