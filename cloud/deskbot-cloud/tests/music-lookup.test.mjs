import test from "node:test";
import assert from "node:assert/strict";
import jpeg from "jpeg-js";
import {MusicLookup,match,timedLyrics,lookup,validTrack} from "../src/music_lookup.mjs";

const t={title:"Đêm",artist:"Nemo",album:"Demo",duration_ms:24000,lyrics:true,cover:true,generation:1};
const row={trackName:"ĐÊM",artistName:"nemo",albumName:"Demo",duration:24,
  syncedLyrics:"[00:01.20]Một\r\n[00:03]Hai",collectionName:"Demo",trackTimeMillis:24000,
  artworkUrl100:"https://is1-ssl.mzstatic.com/cover.jpg"};
const mock=async url=>{
  if (url.hostname==="lrclib.net") return Response.json([row]);
  if (url.hostname==="itunes.apple.com") return Response.json({results:[row]});
  return new Response(jpeg.encode({width:1,height:1,data:Buffer.from([255,0,0,255])}).data);
};

test("Album, Unicode, duration, ambiguous albums and versions",()=>{
  assert.ok(validTrack(t));
  assert.equal(validTrack({...t,artist:""}),false);
  assert.equal(match([row],{...t,title:t.title.normalize("NFD")},false),row);
  assert.equal(match([row],{...t,title:"Đêm live"},false),null);
  assert.equal(match([row],{...t,duration_ms:27000},false),null);
  assert.equal(match([row],{...t,duration_ms:27000},true),row);
  assert.equal(match([row,{...row,albumName:"Single"}],{...t,album:""},false),null);
});
test("Timed lyrics reject invalid, plain, oversize and unsorted data",()=>{
  for (const bad of ["text","[00:65]bad","[00:02]x\n[00:01]y","[00:01]"+"A".repeat(1025)])
    assert.equal(timedLyrics(bad,24000),null);
  assert.equal(timedLyrics(row.syncedLyrics,24000),"[00:01.20]Một\n[00:03]Hai");
});
test("Independent replies, little-endian RGB565 and per-session cache",async()=>{
  const a=new MusicLookup(),b=new MusicLookup(),sent=[];
  let calls=0;
  const request=u=>{calls++;return mock(u)};
  await a.deliver(t,v=>sent.push(v),request);
  assert.equal(sent.length,2);
  const raw=Buffer.from(sent.find(v=>v.cover565).cover565,"base64");
  assert.equal(raw.length,5408);
  assert.equal(raw.readUInt16LE(0),0xf800);
  assert.equal(calls,3);
  await a.resolve(t,false,request);
  assert.equal(calls,3);
  await b.resolve(t,false,request);
  assert.equal(calls,4);
});
test("No cover query if phone supplied one, no stale reply after skip",async()=>{
  const a=new MusicLookup(),sent=[];
  let release;
  const pending=a.deliver({...t,cover:false},v=>sent.push(v),url=>{
    assert.equal(url.hostname,"lrclib.net");
    return new Promise(resolve=>{release=()=>resolve(mock(url))});
  });
  a.last=0;
  await a.deliver({...t,title:"Other",generation:2},v=>sent.push(v),mock);
  release();
  await pending;
  assert.deepEqual(sent,[]);
});
test("Block other hosts, tolerate lyrics outage, avoid unwanted lookup",async()=>{
  let calls=0;
  assert.equal(await lookup(t,true,async()=>{
    calls++;
    return Response.json({results:[{...row,artworkUrl100:"https://invalid.example/"}]});
  }),null);
  assert.equal(calls,2);
  const out=[];
  await new MusicLookup().deliver(t,v=>out.push(v),u=>u.hostname==="lrclib.net" ?
    new Response(null,{status:503}) : mock(u));
  assert.equal(out.length,1);
  assert.ok(out[0].cover565);
  await new MusicLookup().deliver({...t,lyrics:false,cover:false},()=>{},()=>{calls++});
  assert.equal(calls,2);
});
test("Film credit and single suffix do not hide a synced track",()=>{
 const track={...t,title:"Đêm (From “Nemo”)",album:"Demo - Single"};
 assert.equal(match([row],track,false),row);
 assert.equal(match([{...row,trackName:"Đêm (Live)"}],track,false),null);
});
test("Allow a compilation only for tightly matched lyrics, not other covers",()=>{
 const compilation={...t,album:"Greatest hits"};
 assert.equal(match([row],compilation,false),row);
 assert.equal(match([row],compilation,true),null);
 assert.equal(match([row],{...compilation,duration_ms:25600},false),null);
});

test("429 skips Apple across sessions until Retry-After, then resumes",async context=>{
  context.mock.timers.enable({apis:["Date"],now:100000});
  let apple=0;
  const request=async u=>{
    if (u.hostname==="itunes.apple.com" && ++apple===1)
      return new Response(null,{status:429,headers:{"Retry-After":"120"}});
    if (u.hostname==="api.deezer.com") return Response.json({data:[{
      title:t.title,artist:{name:t.artist},duration:24,
      album:{title:t.album,cover_small:"https://cdn-images.dzcdn.net/images/cover/a.jpg"}
    }]});
    return mock(u);
  };
  for (const count of [1,1,2]) {
    assert.ok(await new MusicLookup().resolve(t,true,request));
    assert.equal(apple,count);
    context.mock.timers.tick(61000);
  }
});

test("Deezer refuses another album and untrusted image URLs after Apple failure",async()=>{
  for (const album of [
    {title:"Other",cover_small:"https://cdn-images.dzcdn.net/images/cover/a.jpg"},
    {title:t.album,cover_small:"https://cdn-images.dzcdn.net.example/images/cover/a.jpg"}
  ]) {
    const hosts=[];
    const result=await lookup(t,true,async u=>{
      hosts.push(u.hostname);
      if(u.hostname==="itunes.apple.com") return new Response(null,{status:503});
      return Response.json({data:[{title:t.title,artist:{name:t.artist},duration:24,album}]});
    });
    assert.equal(result,null);
    assert.deepEqual(hosts,["itunes.apple.com","api.deezer.com"]);
  }
});
