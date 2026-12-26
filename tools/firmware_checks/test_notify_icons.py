"""Validate actual notification icon lookup and drawing at AMOLED badge scale."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
board = root / "firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot"
with tempfile.TemporaryDirectory() as temp:
    p = Path(temp)
    (p / "lvgl.h").write_text(r'''
#pragma once
#include <cassert>
#include <cstdint>
using lv_value_precise_t=float;
struct lv_layer_t {};
struct lv_point_precise_t {float x,y;};
struct lv_draw_line_dsc_t {uint32_t color; int width,opa,round_start,round_end;lv_point_precise_t p1,p2;};
constexpr int LV_OPA_COVER=255;
inline int calls=0;
inline uint32_t lv_color_hex(uint32_t color){return color;}
inline void lv_draw_line_dsc_init(lv_draw_line_dsc_t* d){*d={};}
inline void lv_draw_line(lv_layer_t*, const lv_draw_line_dsc_t* d) {
    assert(d->width>=1 && d->opa==255);
    assert(d->p1.x>=-16 && d->p1.x<=16 && d->p2.x>=-16 && d->p2.x<=16);
    assert(d->p1.y>=-16 && d->p1.y<=16 && d->p2.y>=-16 && d->p2.y<=16);
    ++calls;
}
''')
    android = (root / "app/nemo_app/android/app/src/main/kotlin/store/chotdiy/nemo/NemoNotificationService.kt").read_text()
    package_map = re.findall(r'"([^"]+)" to "([^"]+)"', android)
    android_checks = "\n".join(
        f'    assert(NotifySvgIdFromAppId("{package}") == NotifySvgIdFromAppId("{app}"));'
        for package, app in package_map
    )
    (p / "test.cc").write_text(r'''
#include "deskbot_notify_svg.h"
#include <cassert>
using namespace deskbot_fw;
#define MAP(name, id) assert(NotifySvgIdFromAppId(name) == NotifySvgId::id)
int main() {
    MAP("Spotify",kSpotify); MAP("com.spotify.client",kSpotify);
    MAP("com.soundcloud.TouchApp",kSoundCloud); MAP("SOUNDCLOUD",kSoundCloud);
    MAP("YT MUSIC",kYouTubeMusic); MAP("com.google.ios.youtubemusic",kYouTubeMusic);
    MAP("com.google.android.apps.youtube.music",kYouTubeMusic);
    MAP("YouTube",kYouTube); MAP("com.google.ios.youtube",kYouTube);
    MAP("com.facebook.Facebook",kFacebook); MAP("com.facebook.Messenger",kMessenger);
    MAP("vn.com.vng.zingalo",kZalo); MAP("message",kSms); MAP("iMessage",kSms);
    MAP("com.apple.MobileSMS",kSms); MAP("com.google.android.apps.messaging",kSms);
    MAP("com.beeasy.shopee.vn",kShopee); MAP("com.LazadaSEA.Lazada",kLazada);
    MAP("com.ss.iphone.ugc.Ame",kTikTok); MAP("com.google.Gmail",kGmail);
    MAP("com.microsoft.Office.Outlook",kOutlook); MAP("bbl.intl.bambulab.com",kBambuHandy);
    MAP("com.github.stormbreaker.prod",kGitHub); MAP("com.google.gemini",kGemini);
    MAP("com.openai.chat",kChatGPT); MAP("com.grabtaxi.iphone",kGrab);
    MAP("com.burbn.instagram",kInstagram); MAP("vn.com.techcombank.bb.app",kTechcombank);
    MAP("com.microsoft.skype.teams",kTeams); MAP("com.mservice.com.vn.MoMoTransfer",kMoMo);
    MAP("com.mservice.momotransfer",kMoMo); MAP("org.telegram.messenger",kTelegram);
    MAP("com.apple.music",kMusic); MAP("com.apple.mobilecal",kCalendar);
    MAP("com.apple.mobilephone",kPhone); MAP("unknown",kGeneric); MAP(nullptr,kGeneric);
    // ANDROID_PACKAGE_MAP
    assert(GetNotifySvgIcon(NotifySvgId::kTikTok).accent_rgb==0x000000);
    assert(GetNotifySvgIcon(NotifySvgId::kMusic).accent_rgb==0xFA233B);
    const auto& gemini=GetNotifySvgIcon(NotifySvgId::kGemini);
    assert(gemini.accent_rgb==0xFFFFFF && gemini.count==4);
    assert(gemini.paths[0].stroke_rgb==0xEA4335 && gemini.paths[1].stroke_rgb==0x4285F4);
    assert(gemini.paths[2].stroke_rgb==0x34A853 && gemini.paths[3].stroke_rgb==0xFBBC05);
    lv_layer_t layer;
    for (size_t i=0;i<static_cast<size_t>(NotifySvgId::kCount);++i) {
        auto id=static_cast<NotifySvgId>(i);
        const auto& icon=GetNotifySvgIcon(id);
        assert(icon.count>0 && icon.label);
        for (uint8_t j=0;j<icon.count;++j) {
            assert(icon.paths[j].count>=2);
            for(uint8_t k=0;k<icon.paths[j].count;++k) {
                auto point=icon.paths[j].pts[k];
                assert(point.x>=-100 && point.x<=100 && point.y>=-100 && point.y<=100);
            }
        }
        for (int radius:{8,12,16}) {
            int before=calls; DrawNotifySvgIcon(&layer,id,0,0,radius); assert(calls>before);
        }
    }
    assert(&GetNotifySvgIcon(static_cast<NotifySvgId>(255))==&GetNotifySvgIcon(NotifySvgId::kGeneric));
}
'''.replace('#include <cassert>', '#include <cassert>\n#include <initializer_list>').replace('// ANDROID_PACKAGE_MAP',android_checks))
    subprocess.run(["c++","-std=c++17","-I",str(p),"-I",str(board),str(p/"test.cc"),"-o",str(p/"test")],check=True)
    subprocess.run([str(p/"test")],check=True)
print("PASS notification app aliases, all vector paths and rendering at 8/12/16 px radius")
