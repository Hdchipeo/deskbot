import {auditMemoryScope} from "./hub_scope.mjs";
import { listMcpDevices } from "./mcp_hub_client.mjs";

// Operator report. Keep Hub IDs, endpoints, owners, and API keys out of the result.
export async function inspectFleet(env, fetchImpl = fetch) {
  if (!env.MCP_HUB_API_KEY) return {ok:false,reason:"hub_key_missing"};
  const hub = await listMcpDevices({
    baseUrl:env.MCP_HUB_BASE_URL || undefined,apiKey:env.MCP_HUB_API_KEY,
    fetchImpl:(url,init)=>fetchImpl(url,{...init,signal:AbortSignal.timeout(8000),redirect:"manual"})
  });
  if (!hub.ok) return {ok:false,reason:"hub_unavailable",status:hub.status};
  const rows = await env.NEMO_DB.prepare(
    `SELECT c.device_id,d.owner_user_id IS NOT NULL AS claimed,d.mcp_device_id
     FROM device_credentials c LEFT JOIN devices d USING(device_id)
     WHERE c.state='active' ORDER BY c.device_id`
  ).all();
  const devices = rows.results.map(row=>{
    const matches=hub.devices.filter(d=>d.id===row.mcp_device_id);
    let binding="pending_link";
    if(row.mcp_device_id){
      const endpoint=matches[0]?.endpoint;
      if(matches.length!==1) binding="missing_or_ambiguous";
      else if(!endpoint || endpoint.includes("***") || endpoint.includes("…")) binding="endpoint_not_visible";
      else binding=hub.devices.some(d=>d.id!==row.mcp_device_id && d.endpoint===endpoint)
        ? "shared_endpoint" : "distinct_in_inventory";
    }
    return {device_id:row.device_id,claimed:Boolean(row.claimed),binding,online:matches[0]?.online ?? null};
  });
  const scope=await auditMemoryScope(env,hub.devices,rows.results,fetchImpl);
  return {ok:true,hub_count:hub.devices.length,devices,scope};
}
