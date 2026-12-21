#!/usr/bin/env python3
"""Exercise the actual board fragment sender and deferred control-frame mailbox."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
board = root / 'firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot'
with tempfile.TemporaryDirectory(prefix='deskbot-cloud-frames-') as tmp:
    tmp = Path(tmp)
    source = tmp / 'check.cc'
    source.write_text('''#include "deskbot_cloud_frames.h"
#include <cassert>
#include <string>
#include <vector>
#include <cstdio>
int main(){
 using namespace deskbot_fw;
 for(size_t length:std::vector<size_t>{0,1,1023,1024,1025,7393,65536,256*1024}){
  std::string input(length,'a'),output;std::vector<bool> fins;
  if(length>1028)input.replace(1022,6,u8"Đẹp");
  const bool ok=SendCloudTextFrames(input.data(),input.size(),[&](const char* p,size_t n,bool fin){assert(n<=1024);output.append(p,n);fins.push_back(fin);return true;});
  assert(ok&&output==input&&!fins.empty());
  for(size_t i=0;i<fins.size();i++)assert(fins[i]==(i+1==fins.size()));
 }
 std::string data(7393,'x');int calls=0;
 assert(!SendCloudTextFrames(data.data(),data.size(),[&](const char*,size_t,bool){return ++calls!=3;}));assert(calls==3);
 assert(!SendCloudTextFrames(nullptr,1,[](const char*,size_t,bool){assert(false);return true;}));
 assert(!SendCloudTextFrames(data.data(),256*1024+1,[](const char*,size_t,bool){assert(false);return true;}));
 DeferredCloudPong pong;std::array<uint8_t,125> bytes{};size_t size=999;
 assert(!pong.Take(bytes,size));assert(pong.Store(nullptr,0));assert(pong.Take(bytes,size)&&size==0);assert(!pong.Take(bytes,size));
 assert(pong.Store("first",5));assert(pong.Store("latest",6));assert(pong.Take(bytes,size)&&size==6&&std::string(reinterpret_cast<char*>(bytes.data()),size)=="latest");
 std::string full(125,'p');assert(pong.Store(full.data(),full.size()));assert(!pong.Store(full.data(),126));assert(!pong.Store(nullptr,1));
 assert(pong.Take(bytes,size)&&size==125&&std::string(reinterpret_cast<char*>(bytes.data()),size)==full);
 assert(pong.Store("old",3));pong.Reset();assert(!pong.Take(bytes,size));
 puts("PASS Cloud frames: exact byte reassembly/UTF-8, bounded TLS frames, FIN sequence, failure short-circuit, deferred Pong bounds/latest/reset");
}
''')
    binary = tmp / 'check'
    subprocess.run(['c++','-std=c++17','-Wall','-Wextra','-Werror','-I'+str(board),str(source),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
