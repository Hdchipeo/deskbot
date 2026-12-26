#!/usr/bin/env python3
"""Exercise the actual board SD HTTP adapter against fault-injected SDK calls."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
board = root / 'firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot'
network = root / 'firmware/xiaozhi-esp32/managed_components/78__esp-ml307/include'
with tempfile.TemporaryDirectory(prefix='deskbot-sd-http-') as tmp:
    tmp = Path(tmp)
    (tmp / 'esp_err.h').write_text('''#pragma once
using esp_err_t=int;
constexpr int ESP_OK=0, ESP_FAIL=-1, ESP_ERR_INVALID_ARG=0x102, ESP_ERR_TIMEOUT=0x107;
''')
    (tmp / 'esp_crt_bundle.h').write_text('''#pragma once
#include "esp_err.h"
inline esp_err_t esp_crt_bundle_attach(void*){return ESP_OK;}
''')
    (tmp / 'esp_http_client.h').write_text('''#pragma once
#include "esp_err.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
enum esp_http_client_method_t{HTTP_METHOD_GET,HTTP_METHOD_POST};
struct esp_http_client_config_t{const char* url=nullptr; int timeout_ms=0; esp_err_t(*crt_bundle_attach)(void*)=nullptr; int buffer_size=0,buffer_size_tx=0; bool disable_auto_redirect=false;};
struct Fake{esp_http_client_config_t cfg;std::string url,body="font-data",written;std::map<std::string,std::string> headers;int timeout=0,length=-1,method=-1,opens=0,fetches=0,writes=0,closes=0,cleanups=0,open_error=0,header_error=0,max_write=3;bool init_fail=false,fetch_fail=false,write_fail=false;size_t offset=0;};
inline Fake fake;
inline long long esp_http_client_get_content_length(Fake* h){return h->body.size();}
inline bool esp_http_client_is_complete_data_received(Fake* h){return h->offset>=h->body.size();}
using esp_http_client_handle_t=Fake*;
inline auto esp_http_client_init(const esp_http_client_config_t* c){fake.cfg=*c;fake.url=c->url;fake.timeout=c->timeout_ms;return fake.init_fail?nullptr:&fake;}
inline int esp_http_client_cleanup(Fake* f){++f->cleanups;return ESP_OK;}
inline int esp_http_client_close(Fake* f){++f->closes;return ESP_OK;}
inline int esp_http_client_set_url(Fake* f,const char* url){f->url=url;return ESP_OK;}
inline int esp_http_client_set_method(Fake* f,esp_http_client_method_t m){f->method=m;return ESP_OK;}
inline int esp_http_client_set_timeout_ms(Fake* f,int t){f->timeout=t;return ESP_OK;}
inline int esp_http_client_set_header(Fake* f,const char* k,const char* v){f->headers[k]=v;return f->header_error;}
inline int esp_http_client_open(Fake* f,int n){++f->opens;f->length=n;return f->open_error;}
inline int64_t esp_http_client_fetch_headers(Fake* f){++f->fetches;return f->fetch_fail?-1:static_cast<int64_t>(f->body.size());}
inline int esp_http_client_get_status_code(Fake*){return 200;}
inline int esp_http_client_read(Fake* f,char* out,int size){auto n=std::min(f->body.size()-f->offset,static_cast<size_t>(size));std::memcpy(out,f->body.data()+f->offset,n);f->offset+=n;return static_cast<int>(n);}
inline int esp_http_client_write(Fake* f,const char* data,int size){++f->writes;if(f->write_fail)return 0;int n=std::min(f->max_write,size);f->written.append(data,n);return n;}
''')
    source = tmp / 'test.cc'
    source.write_text('''#include "deskbot_sd_http.h"
#include <cassert>
#include <cstdio>
NetworkError NetworkError::FromEsp(esp_err_t e){return {NetworkErrc::HttpFailed,e};}
NetworkError NetworkError::FromErrno(int e){return {NetworkErrc::Unknown,e};}
int main(){
 using deskbot_fw::SdTransferHttp;
 {SdTransferHttp h("https://example.test/file");assert(h.Ready());
  assert(fake.cfg.timeout_ms==20000&&fake.cfg.crt_bundle_attach==esp_crt_bundle_attach);
  assert(fake.cfg.disable_auto_redirect&&fake.cfg.buffer_size==1024&&fake.cfg.buffer_size_tx==1024);
  h.SetHeader("Authorization","Bearer test");h.SetTimeout(20000);
  assert(h.Open("GET","https://example.test/file"));assert(fake.method==HTTP_METHOD_GET&&fake.length==0);
  assert(h.GetStatusCode().value()==200);assert(h.GetStatusCode().value()==200&&fake.fetches==1);
  char b[32]{};assert(h.Read(b,sizeof(b)).value()==9);assert(std::string(b,9)=="font-data");
  assert(h.Read(b,sizeof(b)).value()==0);h.Close();assert(fake.closes==1);
 }assert(fake.cleanups==1);
 fake=Fake{};
 {SdTransferHttp h("https://example.test/upload");h.SetTimeout(30000);h.SetHeader("Content-Length","9");
  assert(h.Open("POST","https://example.test/upload"));assert(fake.length==9&&fake.method==HTTP_METHOD_POST&&fake.timeout==30000);
  assert(h.Write("font-data",9).value()==9&&fake.written=="font-data"&&fake.writes==3);
  fake.write_fail=true;assert(!h.Write("x",1));
 }assert(fake.cleanups==1);
 fake=Fake{};
 {SdTransferHttp h("https://example.test/file");fake.open_error=ESP_ERR_TIMEOUT;
  auto r=h.Open("GET","https://example.test/file");assert(!r&&r.error().native==ESP_ERR_TIMEOUT);
 }assert(fake.cleanups==1);
 fake=Fake{};
 {SdTransferHttp h("https://example.test/file");fake.fetch_fail=true;
  assert(h.Open("GET","https://example.test/file"));assert(!h.GetStatusCode());}
 fake=Fake{};
 {SdTransferHttp h("https://example.test/file");h.SetHeader("Content-Length","invalid");assert(!h.Open("POST","https://example.test/file")&&fake.opens==0);}
 fake=Fake{};
 {SdTransferHttp h("https://example.test/file");fake.header_error=ESP_FAIL;h.SetHeader("Authorization","test");assert(!h.Open("GET","https://example.test/file")&&fake.opens==0);}
 fake=Fake{};fake.init_fail=true;
 {SdTransferHttp h("https://example.test/file");assert(!h.Ready()&&!h.Open("GET","https://example.test/file"));}
 puts("PASS SD HTTP: TLS deadlines/certificate verification, GET/POST framing, partial writes, timeout/error propagation, cleanup");
}
''')
    binary = tmp / 'check'
    subprocess.run(['c++', '-std=c++23', '-Wall', '-Wextra', '-Werror', '-I'+str(tmp), '-I'+str(board), '-I'+str(network), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
