import test from "node:test";
import assert from "node:assert/strict";
import { DatabaseSync } from "node:sqlite";
import { readFileSync } from "node:fs";
import { handleOwnerOta,handleDeviceOta,reportOtaProgress } from "../src/nemo_ota_api.mjs";

const device = {device_id:"deskbot-02",owner_user_id:"owner-2",ownership_version:1};
const release = "nemo-4";
const req = (body,method="POST") => new Request("https://local/test",{method,...(method==="GET"?{}:{body:JSON.stringify(body)})});
function fixture() {
  const sqlite=new DatabaseSync(":memory:");
  sqlite.exec("CREATE TABLE devices(device_id TEXT PRIMARY KEY,owner_user_id TEXT,ownership_version INTEGER)");
  sqlite.exec(readFileSync(new URL("../migrations/0005_nemo_ota.sql",import.meta.url),"utf8"));
  sqlite.exec("INSERT INTO devices VALUES('deskbot-02','owner-2',1),('deskbot-01','owner-1',1)");
  sqlite.exec("INSERT INTO ota_releases VALUES('nemo-4',4,'2.6.0-nemo.4','manifest','sig','hash',4096,'nemo-ota/nemo-4.bin','pilot',1)");
  sqlite.exec("INSERT INTO ota_release_devices VALUES('nemo-4','deskbot-02')");
  const env={NEMO_DB:{prepare(sql){const s=sqlite.prepare(sql);return{bind(...args){return{first:async()=>s.get(...args),all:async()=>({results:s.all(...args)}),run:async()=>({meta:s.run(...args)})}}}}},
    SD_STAGING:{get:async key=>key==="nemo-ota/nemo-4.bin"?{body:new Uint8Array(4096),size:4096}:null}};
  const verify=async(_,__,id)=>id==="deskbot-02"||id==="deskbot-01";
  const dev=(op,body,id="deskbot-02",jobId,method="POST")=>handleDeviceOta(req(body,method),env,id,op,jobId,verify);
  const own=(method,body,d=device)=>handleOwnerOta(req(body,method),env,d);
  return {sqlite,dev,own,env};
}
test("device-scoped approval, idempotence, artifact access and confirmed update",async()=>{
 const {dev,own,env}=fixture();
 assert.equal((await own("POST",{release_id:release})).status,409);
 await dev("poll",{version:"2.6.0-nemo.3"});
 await dev("poll",{version:"2.6.0-nemo.3"},"deskbot-01");
 const other={device_id:"deskbot-01",owner_user_id:"owner-1",ownership_version:1};
 assert.equal((await own("POST",{release_id:release},other)).status,409);
 const created=await (await own("POST",{release_id:release})).json();
 const id=created.job.job_id;
 assert.equal((await (await own("POST",{release_id:release})).json()).job.job_id,id);
 const polled=await (await dev("poll",{version:"2.6.0-nemo.3"})).json();
 assert.equal(polled.job.job_id,id);
 assert.equal((await dev("artifact",null,"deskbot-02",id,"GET")).status,403);
 const report=(state,version="2.6.0-nemo.3")=>dev("report",{state,version},"deskbot-02",id);
 assert.equal((await report("downloading")).status,200);
 assert.equal((await dev("artifact",null,"deskbot-01",id,"GET")).status,403);
 assert.equal((await dev("artifact",null,"deskbot-02",id,"GET")).status,200);
 await reportOtaProgress(env,"deskbot-01",{job_id:id,progress:80});
 assert.equal((await (await own("GET")).json()).job.progress,0);
 await reportOtaProgress(env,"deskbot-02",{job_id:id,progress:30});
 await reportOtaProgress(env,"deskbot-02",{job_id:id,progress:10});
 assert.equal((await (await own("GET")).json()).job.progress,30);
 assert.equal((await report("valid","2.6.0-nemo.4")).status,409);
 assert.equal((await report("verifying")).status,200);
 assert.equal((await report("rebooting")).status,200);
 assert.equal((await report("valid")).status,409);
 assert.equal((await report("valid","2.6.0-nemo.4")).status,200);
 assert.equal((await report("valid","2.6.0-nemo.4")).status,200);
 assert.equal((await (await own("GET")).json()).job.state,"valid");
 assert.equal((await (await own("GET")).json()).release,null);
 // A stale terminal report may not overwrite the version confirmed by a later boot.
 assert.equal((await report("valid","2.6.0-nemo.3")).status,409);
 assert.equal((await (await own("GET")).json()).current.version,"2.6.0-nemo.4");
 // A genuine later boot of an older image must remain visible, but never re-offer
 // the release already confirmed successfully on this hardware.
 await dev("poll",{version:"2.6.0-nemo.3"});
 const mismatch=await (await own("GET")).json();
 assert.equal(mismatch.current.version,"2.6.0-nemo.3");
 assert.equal(mismatch.last_confirmed.version,"2.6.0-nemo.4");
 assert.equal(mismatch.version_mismatch,true);
 assert.equal(mismatch.release,null);
 assert.equal((await own("POST",{release_id:release})).status,409);
});
test("owner change invalidates approval and release pause blocks delivery",async()=>{
 const {sqlite,dev,own}=fixture();
 await dev("poll",{version:"2.6.0-nemo.3"});
 const {job}=await (await own("POST",{release_id:release})).json();
 sqlite.exec("UPDATE ota_releases SET enabled=0");
 assert.equal((await (await dev("poll",{version:"2.6.0-nemo.3"})).json()).job,null);
 assert.equal((await dev("artifact",null,"deskbot-02",job.job_id,"GET")).status,403);
 sqlite.exec("UPDATE ota_releases SET enabled=1; UPDATE devices SET owner_user_id='new',ownership_version=2 WHERE device_id='deskbot-02'");
 assert.equal((await (await dev("poll",{version:"2.6.0-nemo.3"})).json()).job,null);
 assert.equal(sqlite.prepare("SELECT state FROM ota_jobs").get().state,"cancelled");
 assert.equal((await dev("report",{version:"2.6.0-nemo.3",state:"downloading"},"deskbot-02",job.job_id)).status,404);
});
