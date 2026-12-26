import jpeg from "jpeg-js";

const encoder = new TextEncoder();
const norm = value => typeof value === "string" ?
  value.normalize("NFC").toLowerCase().replace(/[^\p{L}\p{N}]+/gu," ").trim() : "";

export function validTrack(t) {
  return !!t && Number.isSafeInteger(t.generation) && t.generation >= 0 &&
    [t.title,t.artist].every(v => typeof v === "string" && v.length <= 100 && !!norm(v)) &&
    typeof t.album === "string" && t.album.length <= 100 &&
    Number.isInteger(t.duration_ms) && t.duration_ms >= 1000 && t.duration_ms <= 86400000 &&
    typeof t.lyrics === "boolean" && typeof t.cover === "boolean" && (t.lyrics || t.cover);
}

const filmTitle = v => typeof v === "string" ? v.replace(/\s*\(from\s+[^()]+\)\s*$/iu,"").trim() : "";
const albumKey = v => norm(v).replace(/ (single|ep)$/u,"");

// Fail closed on ambiguous versions. Never guess live/remix titles by substring.
export function match(rows,t,art) {
  const album = row => norm(art ? row.collectionName : row.albumName);
  const delta = row => Math.abs((art ? row.trackTimeMillis : row.duration*1000)-t.duration_ms);
  let hits = rows.filter(r => r && norm(filmTitle(r.trackName))===norm(filmTitle(t.title)) &&
    norm(r.artistName)===norm(t.artist) && delta(r)<=(art && norm(t.album) ? 5000 : 2000));
  const exact=hits.filter(r=>norm(r.trackName)===norm(t.title));
  if (exact.length) hits=exact;
  const albumHits=hits.filter(r=>albumKey(album(r))===albumKey(t.album));
  if (albumHits.length) hits=albumHits;
  else if (art && norm(t.album) && filmTitle(t.title)===t.title) return null;
  else if (!art && norm(t.album)) {
    // The same recording may appear on a single, a soundtrack and a compilation.
    // Require the same artist, exact version title and a tighter time window.
    hits=hits.filter(r=>delta(r)<=1500 && norm(r.trackName)===norm(t.title));
    hits.sort((a,b)=>delta(a)-delta(b));
    return hits[0] ?? null;
  }
  hits.sort((a,b)=>delta(a)-delta(b));
  if (new Set(hits.map(album)).size>1 &&
      (filmTitle(t.title)===t.title || delta(hits[0])===delta(hits[1]))) return null;
  return hits[0] ?? null;
}

export function timedLyrics(raw,duration) {
  if (typeof raw !== "string" || raw.length > 65536) return null;
  const out=[];
  let last=-1;
  for (const line of raw.split(/\r?\n/)) {
    if (!line.trim() || /^\[(ti|ar|by|al):/i.test(line)) continue;
    const m=/^\[(\d{1,3}):([0-5]\d)(?:\.(\d{1,3}))?\](.*)$/.exec(line);
    if (!m) return null;
    const ms=(Number(m[1])*60+Number(m[2]))*1000+Number((m[3]||"").padEnd(3,"0"));
    if (ms>duration) continue;
    if (ms<=last || out.length>=300 || encoder.encode(m[4]).length>1024 ||
        /[\x00-\x08\x0b-\x1f]/.test(line) || m[4].startsWith("[")) return null;
    last=ms;
    out.push(line);
  }
  const result=out.join("\n");
  return result && encoder.encode(result).length<=32768 ? result : null;
}

export function thumbnail(bytes) {
  const {width,height,data}=jpeg.decode(bytes,{useTArray:true,maxResolutionInMP:0.1,maxMemoryUsageInMB:8});
  const size=Math.min(width,height);
  if (!size) throw new Error("Empty artwork");
  let raw="";
  for (let y=0;y<52;y++) for (let x=0;x<52;x++) {
    const sx=Math.floor((width-size)/2+(x+0.5)*size/52);
    const sy=Math.floor((height-size)/2+(y+0.5)*size/52);
    const i=(sy*width+sx)*4;
    const v=((data[i]>>3)<<11)|((data[i+1]>>2)<<5)|(data[i+2]>>3);
    raw+=String.fromCharCode(v&255,v>>8);
  }
  return btoa(raw);
}

async function read(url,limit,request,signal) {
  const res=await request(url,{redirect:"manual",signal,headers:{"User-Agent":"Deskbot-Nemo/1.0"}});
  if (!res.ok || !res.body || Number(res.headers.get("content-length"))>limit) {
    await res.body?.cancel();
    const retry=res.headers.get("retry-after");
    const delay=/^[0-9]+$/.test(retry) ? Number(retry)*1000 : Date.parse(retry)-Date.now();
    throw Object.assign(new Error("HTTP "+res.status),{status:res.status,delay});
  }
  const reader=res.body.getReader(), chunks=[];
  let length=0;
  while (true) {
    const {value,done}=await reader.read();
    if (done) break;
    length+=value.length;
    if (length>limit) {
      await reader.cancel();
      throw new Error("Provider response too large");
    }
    chunks.push(value);
  }
  const bytes=new Uint8Array(length);
  let offset=0;
  for (const part of chunks) { bytes.set(part,offset); offset+=part.length; }
  return bytes;
}

const cooldowns=new WeakMap();
export async function lookup(t,art,request=fetch) {
  if (!validTrack(t)) return null;
  if (!art) return query(t,false,request,false);
  // Share only provider backoff within a Worker isolate, never user metadata.
  if (!cooldowns.has(request)) cooldowns.set(request,[0,0]);
  const until=cooldowns.get(request);
  for (const index of [0,1]) {
    if (Date.now()<until[index]) continue;
    try {
      const result=await query(t,true,request,index===1);
      if (result) return result;
    } catch (err) {
      if (err.status===429 || err.status===403)
        until[index]=Date.now()+Math.max(60000,err.delay||0);
      console.warn("NemoLookup cover",index?"Deezer":"iTunes",err.status||err.name);
    }
  }
  return null;
}

async function query(t,art,request,deezer) {
  const controller=new AbortController();
  const timer=setTimeout(()=>controller.abort(),art ? 4000 : 9000);
  try {
    const url=new URL(deezer ? "https://api.deezer.com/search" : art ? "https://itunes.apple.com/search" : "https://lrclib.net/api/search");
    url.search=new URLSearchParams(deezer ? {q:filmTitle(t.title)+" "+t.artist,limit:"20"} : art ?
      {term:filmTitle(t.title)+" "+t.artist,entity:"song",country:"VN",limit:"20"} :
      {track_name:filmTitle(t.title),artist_name:t.artist});
    const json=JSON.parse(new TextDecoder().decode(await read(url,1024*1024,request,controller.signal)));
    const rows=deezer ? json.data?.map(r=>({
      trackName:r?.title,artistName:r?.artist?.name,collectionName:r?.album?.title,
      trackTimeMillis:r?.duration*1000,artworkUrl100:r?.album?.cover_small
    })) : art ? json.results : json;
    if (!Array.isArray(rows)) return null;
    const hit=match(art ? rows : rows.filter(r=>r?.syncedLyrics && timedLyrics(r.syncedLyrics,t.duration_ms)),t,art);
    if (!hit) return null;
    if (!art) return timedLyrics(hit.syncedLyrics,t.duration_ms);
    const image=new URL(hit.artworkUrl100);
    const trusted=deezer ? image.hostname==="cdn-images.dzcdn.net" &&
      image.pathname.startsWith("/images/cover/") : /^is\d+(-ssl)?\.mzstatic\.com$/.test(image.hostname);
    if (image.protocol!=="https:" || !trusted ||
        image.username || image.password || image.port) return null;
    return thumbnail(await read(image,128*1024,request,controller.signal));
  } finally { clearTimeout(timer); }
}

// One instance per authenticated device session. No durable history of listening.
export class MusicLookup {
  cache=new Map();
  async resolve(t,art,request=fetch) {
    const key=JSON.stringify([art,t.title,t.artist,t.album,t.duration_ms]);
    const now=Date.now(), old=this.cache.get(key);
    if (old && old.until>now) return old.value;
    if (this.cache.size>=12) this.cache.delete(this.cache.keys().next().value);
    const entry={until:now+9500};
    entry.value=lookup(t,art,request).then(result=>{
      if (result) entry.until=now+600000;
      return result;
    }).catch(err=>{
      const status=/^HTTP [0-9]+$/.test(err.message) ? err.message : err.name;
      console.warn("NemoLookup",art?"cover":"lyrics",status);
      return null;
    });
    this.cache.set(key,entry);
    return entry.value;
  }

  async deliver(t,send,request=fetch) {
    if (!validTrack(t)) return;
    const now=Date.now();
    if (this.last && now-this.last<900) return;
    this.last=now;
    this.current=t;
    await Promise.all([false,true].map(async art=>{
      if (!(art ? t.cover : t.lyrics)) return;
      const value=await this.resolve(t,art,request);
      if (value && this.current===t) await send({action:"auto_load",generation:t.generation,
        title:t.title,artist:t.artist,[art?"cover565":"lrc"]:value});
    }));
  }
}
