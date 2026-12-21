const activeStates = "('approved','downloading','verifying','rebooting')";
const idPattern = /^[a-z0-9-]{1,64}$/;
const reply = (body, status = 200) => new Response(JSON.stringify(body), {
  status, headers: {"Content-Type": "application/json", "Cache-Control": "no-store"},
});
const error = (message, status) => reply({ok: false, error: message}, status);
const now = () => Math.floor(Date.now() / 1000);
const publicRelease = "r.release_id,r.build_number,r.version,r.size,r.notes";
const publicJob = "j.job_id,j.release_id,j.state,j.progress,j.error,j.created_at,j.updated_at,r.version,r.build_number";

async function readObject(request) {
  try { return await request.json(); } catch { return null; }
}
function parseVersion(version) {
  const match = typeof version === "string" && /^2\.6\.0-nemo\.([1-9][0-9]{0,8})$/.exec(version);
  return match ? Number(match[1]) : 0;
}
async function eligibleRelease(db, deviceId, build, releaseId = null) {
  return db.prepare(`SELECT ${publicRelease} FROM ota_releases r
    JOIN ota_release_devices a ON a.release_id=r.release_id
    WHERE a.device_id=? AND r.enabled=1 AND r.build_number>?
    AND r.build_number>COALESCE((SELECT MAX(pr.build_number) FROM ota_jobs pj
      JOIN ota_releases pr USING(release_id) WHERE pj.device_id=a.device_id AND pj.state='valid'),0)
    AND (? IS NULL OR r.release_id=?) ORDER BY r.build_number DESC LIMIT 1`)
    .bind(deviceId,build,releaseId,releaseId).first();
}
async function jobForOwner(db, device) {
  return db.prepare(`SELECT ${publicJob} FROM ota_jobs j JOIN ota_releases r USING(release_id)
    WHERE j.device_id=? AND j.owner_user_id=? AND j.ownership_version=?
    ORDER BY j.created_at DESC,j.rowid DESC LIMIT 1`)
    .bind(device.device_id,device.owner_user_id,device.ownership_version).first();
}

export async function handleOwnerOta(request, env, device) {
  const db = env.NEMO_DB;
  const version = await db.prepare("SELECT build_number,version,seen_at FROM ota_device_versions WHERE device_id=?")
    .bind(device.device_id).first();
  if (request.method === "GET") {
    const release = version && await eligibleRelease(db,device.device_id,version.build_number);
    const history=await db.prepare(`SELECT ${publicJob} FROM ota_jobs j JOIN ota_releases r USING(release_id)
      WHERE j.device_id=? AND j.owner_user_id=? AND j.ownership_version=?
      ORDER BY j.created_at DESC,j.rowid DESC LIMIT 10`)
      .bind(device.device_id,device.owner_user_id,device.ownership_version).all();
    const confirmed=await db.prepare(`SELECT r.build_number,r.version,j.updated_at AS confirmed_at
      FROM ota_jobs j JOIN ota_releases r USING(release_id)
      WHERE j.device_id=? AND j.state='valid' ORDER BY r.build_number DESC,j.updated_at DESC LIMIT 1`)
      .bind(device.device_id).first();
    return reply({ok:true, current:version, last_confirmed:confirmed || null,
      version_mismatch:Boolean(version && confirmed && version.build_number<confirmed.build_number),
      release:release || null, job:history.results[0] || null,history:history.results});
  }
  if (request.method !== "POST") return error("Method not allowed",405);
  const body=await readObject(request);
  if (!body || !idPattern.test(body.release_id || "")) return error("Invalid release",400);
  if (!version) return error("Device has not reported OTA capability",409);
  const release=await eligibleRelease(db,device.device_id,version.build_number,body.release_id);
  if (!release) return error("Release unavailable",409);
  const jobId=crypto.randomUUID();
  const timestamp=now();
  // Atomic owner and release scope checks, with a unique active-job index.
  const result=await db.prepare(`INSERT OR IGNORE INTO ota_jobs
    (job_id,device_id,release_id,owner_user_id,ownership_version,previous_build,state,created_at,updated_at)
    SELECT ?,d.device_id,r.release_id,d.owner_user_id,d.ownership_version,v.build_number,'approved',?,?
    FROM devices d JOIN ota_device_versions v USING(device_id)
    JOIN ota_release_devices a USING(device_id) JOIN ota_releases r USING(release_id)
    WHERE d.device_id=? AND d.owner_user_id=? AND d.ownership_version=? AND r.release_id=?
      AND r.enabled=1 AND r.build_number>v.build_number
      AND r.build_number>COALESCE((SELECT MAX(pr.build_number) FROM ota_jobs pj
        JOIN ota_releases pr USING(release_id) WHERE pj.device_id=d.device_id AND pj.state='valid'),0)`)
    .bind(jobId,timestamp,timestamp,device.device_id,device.owner_user_id,device.ownership_version,body.release_id).run();
  const job=await jobForOwner(db,device);
  if (!result.meta?.changes && (!job || job.release_id!==body.release_id || !["approved","downloading","verifying","rebooting"].includes(job.state)))
    return error("Another update is active or release changed",409);
  return reply({ok:true,job},result.meta?.changes ? 201 : 200);
}

async function currentJob(db,deviceId,jobId) {
  return db.prepare(`SELECT j.*,r.version,r.build_number,r.manifest,r.signature,r.size,r.sha256,r.artifact_key,r.enabled,
    EXISTS(SELECT 1 FROM ota_release_devices a WHERE a.device_id=j.device_id AND a.release_id=j.release_id) allowed
    FROM ota_jobs j JOIN ota_releases r USING(release_id) JOIN devices d USING(device_id)
    WHERE j.device_id=? AND j.job_id=? AND j.owner_user_id=d.owner_user_id
      AND j.ownership_version=d.ownership_version`).bind(deviceId,jobId).first();
}

export async function handleDeviceOta(request, env, deviceId, operation, jobId, verifyDeviceAuth) {
  if (!(await verifyDeviceAuth(request,env,deviceId))) return error("Unauthorized device",401);
  const db=env.NEMO_DB;
  if (operation==="artifact" && request.method==="GET") {
    const job=await currentJob(db,deviceId,jobId);
    if (!job || !job.enabled || !job.allowed || job.state!=="downloading") return error("Job unavailable",403);
    const object=await env.SD_STAGING.get(job.artifact_key);
    if (!object || object.size!==job.size) return error("Artifact unavailable",503);
    let body=object.body;
    // Workers derives Content-Length from a fixed-size stream instead of trusting a manual header.
    if (typeof FixedLengthStream === "function") {
      const stream=new FixedLengthStream(job.size);
      object.body.pipeTo(stream.writable).catch(() => {});
      body=stream.readable;
    }
    return new Response(body,{headers:{"Content-Type":"application/octet-stream","Content-Length":String(job.size),"Cache-Control":"no-store"}});
  }
  if (request.method!=="POST") return error("Method not allowed",405);
  const body=await readObject(request);
  const build=parseVersion(body?.version);
  if (!build) return error("Invalid firmware version",400);
  const timestamp=now();
  const rememberVersion=async()=> {
    await db.prepare(`INSERT INTO ota_device_versions VALUES (?,?,?,?) ON CONFLICT(device_id)
    DO UPDATE SET build_number=excluded.build_number,version=excluded.version,seen_at=excluded.seen_at`)
    .bind(deviceId,build,body.version,timestamp).run();
  };
  if (operation==="report") {
    const job=await currentJob(db,deviceId,jobId);
    if (!job) return error("Job unavailable",404);
    const state=body.state;
    const transitions={approved:["downloading","failed"],downloading:["downloading","verifying","failed"],
      verifying:["verifying","rebooting","failed"],rebooting:["rebooting","valid","rolled_back","failed"]};
    if (job.state===state && ["valid","rolled_back","failed"].includes(state)) {
      if (state==="valid" && build!==job.build_number) return error("Target version not confirmed",409);
      if (state==="rolled_back" && build!==job.previous_build) return error("Previous version not running",409);
      // A replayed terminal report can arrive after another boot. Keep the newest poll authoritative.
      return reply({ok:true});
    }
    if (!transitions[job.state]?.includes(state)) return error("Invalid state transition",409);
    if (state==="valid" && build!==job.build_number) return error("Target version not confirmed",409);
    if (state==="rolled_back" && build!==job.previous_build) return error("Previous version not running",409);
    if (["downloading","verifying","rebooting"].includes(state) && (!job.enabled || !job.allowed))
      return error("Release paused",409);
    const progress=state==="valid"?100:Math.max(job.progress,Math.min(99,Number.isInteger(body.progress)?body.progress:0));
    const changed=await db.prepare(`UPDATE ota_jobs SET state=?,progress=?,error=?,updated_at=?
      WHERE job_id=? AND state=? AND EXISTS(SELECT 1 FROM devices d WHERE d.device_id=ota_jobs.device_id
        AND d.owner_user_id=ota_jobs.owner_user_id AND d.ownership_version=ota_jobs.ownership_version)
      AND (?=0 OR EXISTS(SELECT 1 FROM ota_releases r JOIN ota_release_devices a USING(release_id)
        WHERE r.release_id=ota_jobs.release_id AND r.enabled=1 AND a.device_id=ota_jobs.device_id))`)
      .bind(state,progress,String(body.error||"").slice(0,160),timestamp,jobId,job.state,
        ["downloading","verifying","rebooting"].includes(state)?1:0).run();
    if (!changed.meta?.changes) return error("Job changed",409);
    await rememberVersion();
    return reply({ok:true});
  }
  if (operation!=="poll") return error("Unknown operation",404);
  await rememberVersion();
  // Polling without a local job record after a long interruption recovers the server-side lock.
  await db.prepare(`UPDATE ota_jobs SET state='failed',error='interrupted',updated_at=?
    WHERE device_id=? AND state IN ('downloading','verifying','rebooting') AND updated_at<?`)
    .bind(timestamp,deviceId,timestamp-600).run();
  // Invalidate stale owner approvals before finding a job. A disconnected old owner cannot start an update.
  await db.prepare(`UPDATE ota_jobs SET state='cancelled',updated_at=? WHERE device_id=? AND state IN ${activeStates}
    AND NOT EXISTS(SELECT 1 FROM devices d WHERE d.device_id=ota_jobs.device_id
      AND d.owner_user_id=ota_jobs.owner_user_id AND d.ownership_version=ota_jobs.ownership_version)`)
    .bind(timestamp,deviceId).run();
  await db.prepare(`UPDATE ota_jobs SET state='cancelled',updated_at=? WHERE device_id=? AND state='approved'
    AND NOT EXISTS(SELECT 1 FROM ota_releases r JOIN ota_release_devices a USING(release_id)
      WHERE r.release_id=ota_jobs.release_id AND r.enabled=1 AND a.device_id=ota_jobs.device_id
       AND r.build_number>? AND r.build_number>COALESCE((SELECT MAX(pr.build_number)
         FROM ota_jobs pj JOIN ota_releases pr USING(release_id)
         WHERE pj.device_id=ota_jobs.device_id AND pj.state='valid'),0))`).bind(timestamp,deviceId,build).run();
  const job=await db.prepare(`SELECT j.job_id,r.release_id,r.manifest,r.signature,r.size,r.sha256,r.version,r.build_number
    FROM ota_jobs j JOIN ota_releases r USING(release_id) JOIN ota_release_devices a
    ON a.release_id=r.release_id AND a.device_id=j.device_id
    JOIN devices d ON d.device_id=j.device_id AND d.owner_user_id=j.owner_user_id AND d.ownership_version=j.ownership_version
    WHERE j.device_id=? AND j.state='approved' AND r.enabled=1 AND r.build_number>?
      AND r.build_number>COALESCE((SELECT MAX(pr.build_number) FROM ota_jobs pj
        JOIN ota_releases pr USING(release_id) WHERE pj.device_id=j.device_id AND pj.state='valid'),0) LIMIT 1`)
    .bind(deviceId,build).first();
  return reply({ok:true,job:job || null});
}

// Progress is informational and cannot confirm a release or advance its state.
export async function reportOtaProgress(env, deviceId, params) {
  if (!params || !idPattern.test(params.job_id || "") || !Number.isInteger(params.progress) ||
      params.progress < 0 || params.progress > 90 || !env.NEMO_DB) return;
  await env.NEMO_DB.prepare(`UPDATE ota_jobs SET progress=MAX(progress,?),updated_at=?
    WHERE job_id=? AND device_id=? AND state='downloading'
    AND EXISTS(SELECT 1 FROM devices d WHERE d.device_id=ota_jobs.device_id
      AND d.owner_user_id=ota_jobs.owner_user_id AND d.ownership_version=ota_jobs.ownership_version)`)
    .bind(params.progress,now(),params.job_id,deviceId).run();
}
