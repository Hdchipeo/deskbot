"""Run after build_deskbot.sh build. Test actual generated images and OTA code with fake IDF."""
from pathlib import Path
import hashlib
import json
import struct
import subprocess
import tempfile
import zlib

root = Path(__file__).resolve().parents[2] / "firmware/xiaozhi-esp32"
board = root / "main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot"
build = root / "build"
image = (build / "xiaozhi.bin").read_bytes()
assert hashlib.sha256(image[:-32]).digest() == image[-32:]
table = (build / "partition_table/partition-table.bin").read_bytes()
parts = {}
for pos in range(0, len(table), 32):
    magic, typ, sub, addr, size, name = struct.unpack_from("<HBBII16s", table, pos)
    if magic != 0x50AA:
        break
    parts[name.rstrip(b"\0").decode()] = (addr, size)
assert parts["ota_0"] == (0x20000, 0x580000)
assert parts["ota_1"] == (0x5a0000, 0x580000)
assert parts["assets"] == (0xb20000, 0x4e0000)
assert len(image) <= parts["ota_1"][1]
assets = (build / "generated_assets.bin").read_bytes()
n, checksum, total = struct.unpack_from("<III", assets)
assert total + 12 == len(assets) <= parts["assets"][1] and sum(assets[12:]) % 65536 == checksum
items = {}
for i in range(n):
    name, size, offset = struct.unpack_from("<32sII", assets, 12 + 44*i)
    start = 12 + n*44 + offset + 2
    items[name.rstrip(b"\0").decode()] = assets[start:start+size]
manifest = json.loads(items["index.json"])
font = "font_noto_sans_common_30_4.bin"
assert "text_font" not in manifest and font not in items
assert len(items[manifest["srmodels"]]) > 3000000 and b"mn6_en" in items[manifest["srmodels"]]
assert all(f"noto_sans_{s}.bin" in items for s in (16, 20, 24, 30))
sd = (build / "sdcard/fonts" / font).read_bytes()
idx = (build / "deskbot_font.idx").read_bytes()
assert image.find(idx) >= 0 and image.find(idx) % 4 == 0
length, start, meta, count = struct.unpack_from("<4I", idx)
assert length == len(sd)
glyphs, cmaps = struct.unpack_from("<II", idx, 16+36+4)
assert cmaps - glyphs == count * 16
for gid in range(count):
    off, _, w, h = struct.unpack_from("<IIHH", idx, 16+36+glyphs+16*gid)
    size = (w*h+1)//2
    assert size <= 512
    assert zlib.crc32(sd[start+off:start+off+size]) == struct.unpack_from("<I", idx, 16+meta+gid*4)[0]
print(f"PASS partitions, flash assets, MultiNet, {count} font descriptors and CRCs")

with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    src = (board / "deskbot_sd_ota.cc").read_text()
    for line in src.splitlines():
        if line.startswith("#include") and ('.h>' in line or '"' in line):
            header = tmp / line.split()[1][1:-1]
            header.parent.mkdir(exist_ok=True)
            if header.name == 'deskbot_ota_manifest.h':
                header.write_bytes((board / header.name).read_bytes())
                (tmp / 'deskbot_ota_key.h').write_bytes((board / 'deskbot_ota_key.h').read_bytes())
            elif header.name != 'stat.h':
                header.touch()
    (tmp / "test.cc").write_text(r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <openssl/evp.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/sha.h>
#include <openssl/obj_mac.h>
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
#define DESKBOT_SD_MOUNT_POINT "."
#define BOOT_BUTTON_GPIO 0
#define pdMS_TO_TICKS(t) (t)
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 0x103
using esp_err_t = int;
#define ESP_IMAGE_HEADER_MAGIC 0xe9
#define ESP_APP_DESC_MAGIC_WORD 0xabcd5432
#define ESP_CHIP_ID_ESP32S3 9
#define ESP_OTA_IMG_PENDING_VERIFY 1
#define NVS_READONLY 0
#define OTA_WITH_SEQUENTIAL_WRITES 0
#define PSA_SUCCESS 0
#define PSA_ALG_SHA_256 1
#define PSA_HASH_OPERATION_INIT nullptr
using psa_hash_operation_t=EVP_MD_CTX*;
using esp_ota_handle_t=int; using esp_ota_img_states_t=int; using nvs_handle_t=int;
int psa_crypto_init(){return 0;}
int psa_hash_setup(EVP_MD_CTX** p,int){*p=EVP_MD_CTX_new();return !EVP_DigestInit_ex(*p,EVP_sha256(),nullptr);}
int psa_hash_update(EVP_MD_CTX** p,void* b,size_t n){return !EVP_DigestUpdate(*p,b,n);}
void psa_hash_abort(EVP_MD_CTX** p){EVP_MD_CTX_free(*p);}
int psa_hash_finish(EVP_MD_CTX** p,void* b,size_t,size_t* n){
 unsigned l; assert(EVP_DigestFinal_ex(*p,(unsigned char*)b,&l));*n=l;psa_hash_abort(p);return 0;
}
using psa_key_attributes_t=int;
using mbedtls_svc_key_id_t=EC_KEY*;
#define PSA_KEY_ATTRIBUTES_INIT 0
#define PSA_KEY_TYPE_ECC_PUBLIC_KEY(x) 0
#define PSA_KEY_USAGE_VERIFY_MESSAGE 0
#define PSA_ALG_ECDSA(x) 0
void psa_set_key_type(int*,int){}
void psa_set_key_bits(int*,int){}
void psa_set_key_usage_flags(int*,int){}
void psa_set_key_algorithm(int*,int){}
void psa_reset_key_attributes(int*){}
int psa_import_key(int*,const uint8_t* p,size_t n,EC_KEY** key){
 *key=EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
 return o2i_ECPublicKey(key,&p,n)?0:1;
}
int psa_verify_message(EC_KEY* key,int,const uint8_t* message,size_t n,const uint8_t* sig,size_t len){
 assert(len==64); uint8_t hash[32]; SHA256(message,n,hash);
 ECDSA_SIG* s=ECDSA_SIG_new();
 ECDSA_SIG_set0(s,BN_bin2bn(sig,32,nullptr),BN_bin2bn(sig+32,32,nullptr));
 int result=ECDSA_do_verify(hash,sizeof(hash),s,key); ECDSA_SIG_free(s);
 return result==1?0:1;
}
void psa_destroy_key(EC_KEY* key){EC_KEY_free(key);}
struct esp_image_header_t { uint8_t magic,pad[11]; uint16_t chip_id; uint8_t rest[9],hash_appended; };
struct esp_image_segment_header_t {uint32_t a,b;};
struct esp_app_desc_t {uint32_t magic_word; char a[12],version[32],project_name[32],b[64];uint8_t app_elf_sha256[32];char c[80];} current{};
struct esp_partition_t {size_t size=0x580000; const char* label="ota";} active,spare;
int ticks=0,state=0,began=0,aborted=0,boots=0,restarts=0,valid=0,rollbacks=0;
bool press=true,fail=false,bad_flash=false,assets_ok=true;
uint8_t pending[32]{};
std::vector<uint8_t> written;
void vTaskDelay(int){++ticks;}
int gpio_get_level(int){return !press || ticks>22;}
auto esp_app_get_description(){return &current;}
auto esp_ota_get_running_partition(){return &active;}
auto esp_ota_get_boot_partition(){return &active;}
auto esp_ota_get_next_update_partition(void*){return &spare;}
int esp_ota_get_state_partition(const esp_partition_t*,int* s){*s=state;return 0;}
int esp_ota_begin(const esp_partition_t* p,int,int* h){assert(p==&spare);*h=1;written.clear();++began;return 0;}
int esp_ota_write(int,uint8_t* b,size_t n){if(fail && written.size()>4096)return 1;written.insert(written.end(),b,b+n);return 0;}
void esp_ota_abort(int){++aborted;}
int esp_ota_end(int){return 0;}
int esp_partition_get_sha256(const esp_partition_t*,uint8_t* d){memcpy(d,written.data()+written.size()-32,32);return bad_flash;}
bool SaveVerifiedNvsBlob(const char*,const char*,const uint8_t* h){memcpy(pending,h,32);return true;}
int esp_ota_set_boot_partition(const esp_partition_t* p){assert(p==&spare);++boots;return 0;}
void esp_restart(){++restarts;}
int nvs_open(const char*,int,int*){return 0;}
int nvs_get_blob(int,const char*,void* v,size_t*){memcpy(v,pending,32);return 0;}
void nvs_close(int){}
int esp_ota_mark_app_valid_cancel_rollback(){++valid;return 0;}
int esp_ota_mark_app_invalid_rollback_and_reboot(){++rollbacks;return 0;}
struct Assets {
 static Assets& GetInstance(){static Assets a;return a;}
 bool partition_valid(){return assets_ok;}
 bool GetAssetData(const char*,void*& d,size_t& n){d=this;n=1;return true;}
};
''' + src + r'''
int main(){
 using namespace deskbot_fw;
 strcpy(current.project_name,"xiaozhi");
 auto check=[](){ticks=0;CheckSdUpdate();};
 check();assert(!began);
 auto stage=[](const char* path){assert(!rename(path,"firmware/update.bin"));};
 stage("bad");check();assert(!began);
 stage("other");check();assert(!began);
 stage("good");check();assert(!began); // missing signature
 assert(!rename("signed_manifest","firmware/update.manifest"));
 assert(!rename("bad_signature","firmware/update.sig")); check();assert(!began);
 assert(!rename("signature","firmware/update.sig"));
 strcpy(current.version,"2.6.0-nemo.999999999");check();assert(!began);
 current.version[0]=0;
 press=false;check();assert(!began);
 press=true;state=1;check();assert(!began);
 state=0;fail=true;check();assert(began==1 && aborted==1 && !boots);
 fail=false;bad_flash=true;check();assert(began==2 && !boots);
 bad_flash=false;check();assert(boots==1 && restarts==1);
 memcpy(&current,written.data()+32,sizeof(current));check();assert(began==3);
 remove("firmware/update.bin");state=1;ConfirmSdUpdate();assert(valid==1);
 assets_ok=false;ConfirmSdUpdate();assert(rollbacks==1 && valid==1);
 puts("PASS missing/invalid signature, absent SD, corruption, foreign layout, BOOT, pending, write/readback failures, update, duplicate/downgrade, offline confirmation, failed health rollback");
}
''')
    (tmp / "firmware").mkdir()
    (tmp / "good").write_bytes(image)
    (tmp / "signed_manifest").write_bytes((build / "sdcard/firmware/update.manifest").read_bytes())
    signature = (build / "sdcard/firmware/update.sig").read_bytes()
    (tmp / "signature").write_bytes(signature)
    (tmp / "bad_signature").write_bytes(bytes([signature[0] ^ 1]) + signature[1:])
    (tmp / "bad").write_bytes(image[:-1] + bytes([image[-1] ^ 1]))
    other = image[:-32].replace(b"Deskbot-S3-AMOLED-175", b"Xeskbot-S3-AMOLED-175")
    (tmp / "other").write_bytes(other + hashlib.sha256(other).digest())
    flags = subprocess.check_output(["pkg-config", "--cflags", "--libs", "libcrypto"], text=True).split()
    subprocess.run(["c++", "-std=c++17", "-I.", "test.cc", "-o", "check", *flags], cwd=tmp, check=True)
    subprocess.run(["./check"], cwd=tmp, check=True)
