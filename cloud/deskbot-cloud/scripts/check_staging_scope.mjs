// Test temporary storage only. No firmware command, actuator, SD write or WS replacement.
import {readFileSync,statSync} from 'node:fs';
import {randomUUID} from 'node:crypto';
import assert from 'node:assert/strict';
import {isValidDeviceId} from '../src/device_auth.mjs';
const credentials=process.argv.slice(2).map(path=>{
  assert.equal(statSync(path).mode & 0o077,0);
  const record=JSON.parse(readFileSync(path,'utf8'));
  assert(isValidDeviceId(record.device_id));return record;
});
assert(credentials.length===2 && credentials[0].device_id!==credentials[1].device_id);
const file=randomUUID().replaceAll('-','').slice(0,16);
const request=async (i,j,body)=>{
  const id=credentials[i].device_id;
  const url='https://deskbot-api.chotdiy.store/device/'+(body?'push':'pull')+'/'+id+'/'+file;
  return fetch(url,{method:body?'POST':'GET',body,redirect:'error',signal:AbortSignal.timeout(12000),
    headers:{'X-Device-Id':id,'X-Device-Secret':credentials[j].secret,'X-Src-Path':'recordings/p4-'+file+'.wav'}});
};
const bytes=[0,1].map(()=>Buffer.from('P4 '+randomUUID()));
for(const i of [0,1]){
  assert.equal((await request(i,1-i,bytes[i])).status,401);
  assert.equal((await request(i,i,bytes[i])).status,200);
}
for(const i of [0,1]){
  assert.equal((await request(i,1-i)).status,401);
  const response=await request(i,i);
  assert.equal(response.status,200);
  assert(Buffer.from(await response.arrayBuffer()).equals(bytes[i]));
  console.log('PASS',credentials[i].device_id,'cross-key rejection, distinct payload with shared file ID');
}
