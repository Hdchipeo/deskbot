#!/usr/bin/env python3
"""Host fault-injection check of the board's real NVS write/verify helper."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
board = root / 'firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot'
with tempfile.TemporaryDirectory(prefix='deskbot-nvs-check-') as tmp:
    tmp = Path(tmp)
    (tmp / 'esp_log.h').write_text('#pragma once\n#define ESP_LOGE(...) ((void)0)\n')
    (tmp / 'nvs.h').write_text('''#pragma once
#include <cstddef>
using esp_err_t=int; using nvs_handle_t=int;
constexpr int ESP_OK=0, ESP_FAIL=-1, NVS_READWRITE=1, NVS_READONLY=0;
const char* esp_err_to_name(int);
int nvs_open(const char*,int,int*); int nvs_set_blob(int,const char*,const void*,size_t);
int nvs_commit(int); int nvs_get_blob(int,const char*,void*,size_t*); void nvs_close(int);
''')
    (tmp / 'test.cc').write_text('''#include "deskbot_nvs.h"
#include <cassert>
#include <cstdio>
int fail=0, step=0, closed=0; bool corrupt=false, short_read=false; unsigned stored=0, pending=0;
const char* esp_err_to_name(int){return "injected";}
int next(){return ++step==fail ? ESP_FAIL:ESP_OK;}
int nvs_open(const char*,int,int* h){*h=1; return next();}
int nvs_set_blob(int,const char*,const void* v,size_t){int e=next(); if(!e)std::memcpy(&pending,v,sizeof(pending));return e;}
int nvs_commit(int){int e=next();if(!e)stored=pending;return e;}
int nvs_get_blob(int,const char*,void* v,size_t* len){int e=next();unsigned r=stored+(corrupt?1:0);std::memcpy(v,&r,sizeof(r));if(short_read)--*len;return e;}
void nvs_close(int){++closed;}
int main(){
 const unsigned value=42;
 assert(deskbot_fw::SaveVerifiedNvsBlob("ui","v1",value)); assert(step==5 && closed==2);
 for(fail=1;fail<=5;++fail){step=0;closed=0;assert(!deskbot_fw::SaveVerifiedNvsBlob("ui","v1",value));assert(closed==(fail==1?0:fail==4?1:fail==5?2:1));}
 // A failed commit leaves the previous committed value intact in this transactional fake.
 fail=0;step=0;const unsigned previous=17;assert(deskbot_fw::SaveVerifiedNvsBlob("ui","v1",previous));
 fail=3;step=0;assert(!deskbot_fw::SaveVerifiedNvsBlob("ui","v1",value));assert(stored==previous);
 // Reopening after losing staged RAM reads only committed state (simulated reboot, not real flash).
 pending=0;unsigned loaded=0;size_t len=sizeof(loaded);int handle=0;fail=0;step=0;
 assert(nvs_open("ui",NVS_READONLY,&handle)==ESP_OK);assert(nvs_get_blob(handle,"v1",&loaded,&len)==ESP_OK);nvs_close(handle);assert(loaded==previous);
 fail=0;step=0;corrupt=true;assert(!deskbot_fw::SaveVerifiedNvsBlob("ui","v1",value));
 corrupt=false;short_read=true;step=0;assert(!deskbot_fw::SaveVerifiedNvsBlob("ui","v1",value));
 puts("PASS NVS: success, open/set/commit/reopen/read failures, corrupt blob, size mismatch and transactional restart");
}
''')
    binary = tmp / 'check'
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I'+str(tmp), '-I'+str(board), str(tmp/'test.cc'), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
