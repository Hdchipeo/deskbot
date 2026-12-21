"""Procedural multi-style sprite, AMOLED wallpaper, eye overlay, and animated GIF generator for Deskbot-2."""

from __future__ import annotations

import json
import hashlib
import math
import os
import random
import tempfile
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path
from typing import Any, Callable

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from .gif_pipeline import normalize_gif
from .gif_motifs import draw_named_motif
from .sprite_pipeline import _apply_circle_mask, decode_lvgl9_bin_header, encode_lvgl9_bin

SPRITE_STYLES: tuple[str, ...] = ("neon", "pixel", "kawaii", "flat", "scifi")

SPRITE_MOTIFS: tuple[str, ...] = (
    "coffee_cup",
    "boba_tea",
    "ramen_bowl",
    "pizza_slice",
    "cake_slice",
    "heart",
    "star",
    "lightning",
    "fire",
    "crown",
    "trophy",
    "music_note",
    "headphones",
    "gamepad",
    "laptop",
    "code_bug",
    "rocket",
    "planet",
    "sun",
    "moon",
    "rain_cloud",
    "umbrella",
    "alarm_clock",
    "gift_box",
    "book",
)

WALLPAPER_NAMES: tuple[str, ...] = (
    "aurora_borealis",
    "cyber_grid_sunset",
    "deep_space_nebula",
    "sakura_night_moon",
    "lofi_rain_window",
    "golden_hour_clouds",
    "matrix_digital_rain",
    "pastel_cotton_candy",
    "ocean_bioluminescence",
    "fireplace_ember_glow",
    "retro_synthwave_sun",
    "snowy_pine_twilight",
    "zen_bamboo_mist",
    "neon_tokyo_bokeh",
    "minimal_amoled_rings",
    "tet_lantern_night",
)

EYE_OVERLAY_STATIC: tuple[str, ...] = (
    "sunglasses_cool",
    "pixel_shades_8bit",
    "star_glasses",
    "heart_glasses",
    "reading_glasses",
    "monocle_gold",
    "party_hat",
    "crown_mini",
    "halo_angel",
    "devil_horns",
    "cat_ears_pink",
    "blush_stickers",
)

EYE_OVERLAY_GIFS: tuple[str, ...] = (
    "sparkle_twinkle",
    "heart_pulse_overlay",
    "dizzy_spiral_overlay",
    "teardrop_fall",
    "anger_vein_pulse",
    "zzz_sleep_float",
    "music_bars_mini",
    "loading_orbit_ring",
)

# 108 Curated GIFs with concise bilingual EN + VI tags
GIF_SPECS: dict[str, dict[str, str]] = {
    "meme": {
        "mind_blown": "mind blown,no nao,shock,soc,ngac nhien,bat ngo",
        "deal_with_it": "deal with it,ngau,cool,kinh ram,chat",
        "this_is_fine": "this is fine,on ma,chay,lua,binh tinh",
        "stonks_up": "stonks,tang manh,loi nhuan,thanh cong,chart",
        "stonks_down": "stonks down,rot gia,lo,giam,buon",
        "loading_brain": "loading,nao load,cham,lag,suy nghi",
        "mic_drop": "mic drop,ket thuc,ngau,chuan,dinh cao",
        "slow_clap": "clap,vo tay,hoan ho,khen ngoi,bravo",
        "facepalm": "facepalm,bo tay,that vong,sai lam,troi oi",
        "shocked_pikachu_spark": "shocked,giat minh,bat ngo,tia set,soc",
        "galaxy_brain": "galaxy brain,thong minh,thien tai,vu tru,sieu",
        "confetti_blast": "confetti,phao giay,chuc mung,chien thang,vui",
        "dramatic_zoom": "dramatic,kich tinh,nhin cham cham,nghi ngo",
        "no_nope": "no,khong,tu choi,lac dau,nope",
        "yes_thumbs_up": "yes,dong y,ok,duyet,tuyet voi,like",
        "sip_tea": "sip tea,uong tra,hong drama,binh than,chill",
        "sweating_nervous": "sweating,lo lang,hoi hop,do mo hoi,cang",
        "crying_laugh": "haha,cuoi ra nuoc mat,hai huoc,mac cuoi,lol",
        "angry_table_flip": "table flip,tuc gian,lat ban,phan no,cay",
        "sus_eyes": "sus,nghi ngo,de y,nhin len,bi an",
        "chef_kiss": "chef kiss,tuyet hao,ngon,hoan hao,10 diem",
        "big_win_gg": "gg,big win,chien thang,cup,vo dich",
        "error_404_glitch": "404,error,loi,glitch,mat ket noi,bug",
        "sleep_mode_shutdown": "shutdown,tat nguon,di ngu,het pin,nghi",
        "money_rain": "money rain,mua tien,giau,luong ve,phat tai",
        "ghost_boo": "ghost,ma,boo,doa,halloween,giat minh",
    },
    "bg": {
        "neon_stars": "neon stars,sao neon,bau troi,lap lanh,dem",
        "rain_drops_window": "rain,mua roi,cua so,buon,thu gian",
        "snowfall_gentle": "snow,tuyet roi,mua dong,lanh,giang sinh",
        "sakura_falling": "sakura,hoa anh dao,nhe nhang,mua xuan,lang man",
        "cyber_tunnel": "cyber,duong ham,tuong lai,toc do,neon",
        "matrix_code_rain": "matrix,ma tran,code,hacker,lap trinh",
        "disco_lights": "disco,den san khau,nhay,party,soi dong",
        "fireworks_night": "fireworks,phao hoa,giao thua,le hoi,tet",
        "campfire_sparks": "campfire,lua trai,am ap,dem,chill",
        "ocean_waves_glow": "ocean,song bien,phat quang,thu gian,xanh",
        "aurora_wave": "aurora,cuc quang,bau troi dem,huyen ao",
        "lofi_vinyl_spin": "lofi,dia than,nhac chill,hoc bai,thu gian",
        "heart_bokeh_float": "heart bokeh,trai tim,lang man,yeu thuong,hong",
        "lightning_storm": "lightning,sam set,giong bao,tia chop,manh",
        "sunset_clouds_drift": "sunset,hoang hon,may troi,chieu ta,am ap",
        "galaxy_warp": "galaxy,ngan ha,du hanh,vu tru,sao",
        "radar_scanner": "radar,quet tin hieu,khoa hoc,do tim,scifi",
        "equalizer_pulse": "equalizer,song nhac,bass,am nhac,nhip dieu",
        "autumn_leaves": "autumn,la vang roi,mua thu,hoai niem",
        "lanterns_floating": "lantern,den long,tha den troi,trung thu,tet",
        "bubble_underwater": "bubble,bong bong,duoi nuoc,mat me,bien",
        "confetti_party_bg": "party,phao giay,sinh nhat,vui ve,tiec",
    },
    "explain": {
        "lightbulb_idea": "idea,y tuong,bong den,sang kien,thong minh",
        "gears_thinking": "gears,banh rang,xu ly,dang tinh toan,suy nghi",
        "wifi_connecting": "wifi,ket noi,mang,tin hieu,song",
        "battery_charging": "battery,sac pin,nang luong,dien,day pin",
        "cloud_sync": "cloud,dong bo,dam may,tai len,luu tru",
        "magnifying_glass_search": "search,tim kiem,kinh lup,tra cuu,kham pha",
        "checkmark_success": "success,thanh cong,dau tich,hoan thanh,xong",
        "warning_alert": "warning,canh bao,chu y,nguy hiem,bao dong",
        "clock_countdown": "clock,dong ho,dem nguoc,hen gio,thoi gian",
        "calendar_reminder": "calendar,lich,nhac nho,su kien,ngay",
        "weather_sunny_spin": "sunny,nang dep,thoi tiet,mat troi,am",
        "weather_rain_pour": "rain,troi mua,thoi tiet,o du,mua rao",
        "weather_storm_flash": "storm,bao,sam set,thoi tiet xau",
        "chart_growth_up": "chart,bieu do,tang truong,thong ke,bao cao",
        "code_compile_terminal": "code,terminal,lap trinh,chay chuong trinh,dev",
        "rocket_launch": "rocket,phong ten lua,khoi dong,tang toc,vu tru",
        "globe_spinning": "globe,trai dat,the gioi,toan cau,tin tuc",
        "music_equalizer": "music,am thanh,eq,phat nhac,loa",
        "email_envelope_open": "email,tin nhan,thu moi,thong bao",
        "shield_security_lock": "security,bao mat,khien,an toan,khoa",
        "compass_navigation": "compass,la ban,chi duong,dinh huong",
        "coffee_brewing_steam": "coffee,ca phe,pha che,nghi ngoi,tinh tao",
        "book_pages_flip": "book,doc sach,kien thuc,hoc tap,tai lieu",
        "calculator_math": "calculator,tinh toan,toan hoc,con so,tai chinh",
    },
    "emotion": {
        "happy_bounce": "happy,vui ve,han hoan,tuoi cuoi,nang dong",
        "laughing_tears": "laughing,cuoi lon,vui nhon,tich cuc",
        "love_hearts_burst": "love,yeu thuong,trai tim,thich,lang man",
        "kiss_blow": "kiss,hon gio,de thuong,yeu,cam on",
        "shy_blush_wiggle": "shy,ngai ngung,do mat,e then,dang yeu",
        "proud_sparkles": "proud,tu hao,lap lanh,tu tin,xuat sac",
        "excited_stars": "excited,hao hung,phan khich,tuyet voi",
        "sad_rain_cloud": "sad,buon ba,dam may mua,u ru,co don",
        "crying_waterfall": "crying,khoc,nuoc mat,dau long,buon",
        "angry_steam_puff": "angry,tuc gian,boc khoi,cau co,nong nay",
        "grumpy_thunder": "grumpy,kho chiu,cuc can,cau kinh",
        "surprised_exclamation": "surprised,ngac nhien,o kia,bat ngo",
        "shocked_bolt": "shocked,hoang hot,set danh,soc nang",
        "scared_shiver": "scared,so hai,run ray,giat minh",
        "confused_question_marks": "confused,boi roi,dau hoi,khong hieu,la",
        "thinking_dots": "thinking,suy nghi,cham hoi,dang nghi",
        "sleepy_zzz_drift": "sleepy,buon ngu,ngu gat,zzz,met",
        "yawn_moon": "yawn,ngap,khuya roi,di ngu,mat trang",
        "bored_tick_tock": "bored,chan nan,doi cho,te nhat",
        "sick_thermometer": "sick,om,sot,met moi,cap nhiet do",
        "cool_shades_glint": "cool,ngau,tu tin,kinh ram,phong do",
        "curious_radar": "curious,to mo,tim hieu,quan sat",
        "grateful_flower_bloom": "grateful,biet on,cam on,hoa no,am ap",
        "chill_coffee_vibe": "chill,thu gian,thu thai,ca phe,yen binh",
    },
    "holiday": {
        "tet_apricot_blossom": "tet,hoa mai,hoa dao,tet nguyen dan,chuc mung nam moi",
        "tet_lucky_envelope": "li xi,bao li xi,tet,may man,tai loc",
        "mid_autumn_lantern": "trung thu,den ong sao,den long,trang ram",
        "christmas_tree_lights": "giang sinh,noel,cay thong,christmas,den",
        "santa_sleigh_snow": "santa,ong gia noel,tuyet,giang sinh",
        "new_year_fireworks": "new year,nam moi,phao hoa,happy new year",
        "birthday_cake_candles": "birthday,sinh nhat,banh kem,nen,chuc mung",
        "halloween_pumpkin_glow": "halloween,bi ngo,le hoi ma,kinh di",
        "valentine_heart_arrow": "valentine,14/2,tinh yeu,trai tim,cung ten",
        "womens_day_rose": "8/3,20/10,hoa hong,tang hoa,phu nu,yeu thuong",
        "summer_beach_sun": "summer,mua he,bai bien,du lich,nang",
        "graduation_cap_toss": "graduation,tot nghiep,bang cap,thanh cong",
    },
}


# ---------------------------------------------------------------------------
# Color & Geometry Helpers
# ---------------------------------------------------------------------------

def _hex_rgba(hex_str: str, alpha: int = 255) -> tuple[int, int, int, int]:
    h = hex_str.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha)


def _star_points(cx: float, cy: float, r_out: float, r_in: float, n: int = 5, rot: float = -math.pi / 2) -> list[tuple[float, float]]:
    pts: list[tuple[float, float]] = []
    for i in range(n * 2):
        ang = rot + i * math.pi / n
        r = r_out if i % 2 == 0 else r_in
        pts.append((cx + r * math.cos(ang), cy + r * math.sin(ang)))
    return pts


def _heart_points(cx: float, cy: float, scale: float, steps: int = 36) -> list[tuple[float, float]]:
    pts: list[tuple[float, float]] = []
    for i in range(steps):
        t = 2.0 * math.pi * i / steps
        x = 16.0 * (math.sin(t) ** 3)
        y = -(13.0 * math.cos(t) - 5.0 * math.cos(2 * t) - 2.0 * math.cos(3 * t) - math.cos(4 * t))
        pts.append((cx + x * scale / 16.0, cy + y * scale / 16.0))
    return pts


def _draw_motif_canvas(motif: str, style: str) -> Image.Image:
    """Renders a 128x128 RGBA icon canvas for the requested motif and style."""
    size = 128
    base = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    dr = ImageDraw.Draw(base)

    # Style color palettes
    motif_palettes: dict[str, tuple[str, str, str]] = {
        "coffee_cup": ("#C68B59", "#FFF3E0", "#6F4E37"),
        "boba_tea": ("#E6B89C", "#4A2C2A", "#FF85B3"),
        "ramen_bowl": ("#FFD166", "#EF476F", "#FFFFFF"),
        "pizza_slice": ("#FFB703", "#E63946", "#F4A261"),
        "cake_slice": ("#FF85A1", "#FFF0F5", "#E63946"),
        "heart": ("#FF4D79", "#FFB3C6", "#FFFFFF"),
        "star": ("#FFD166", "#FFF3B0", "#FF9F1C"),
        "lightning": ("#FFE600", "#FFFFFF", "#FF9900"),
        "fire": ("#FF5400", "#FFD60A", "#FF0054"),
        "crown": ("#FFD700", "#FF9E00", "#35DCFF"),
        "trophy": ("#FFC300", "#FFD60A", "#35DCFF"),
        "music_note": ("#35DCFF", "#FF5EDB", "#FFFFFF"),
        "headphones": ("#35DCFF", "#7B2CBF", "#FF4D8D"),
        "gamepad": ("#6C63FF", "#35DCFF", "#FF5C8A"),
        "laptop": ("#4CC9F0", "#2B2D42", "#00FFA3"),
        "code_bug": ("#00F5D4", "#FF006E", "#FFFFFF"),
        "rocket": ("#EDF2F4", "#EF233C", "#4CC9F0"),
        "planet": ("#7209B7", "#4CC9F0", "#FFD166"),
        "sun": ("#FFB703", "#FFE66D", "#FB8500"),
        "moon": ("#FFE66D", "#A8DADC", "#FFFFFF"),
        "rain_cloud": ("#90E0EF", "#48CAE4", "#FFFFFF"),
        "umbrella": ("#FF4D8D", "#4CC9F0", "#FFD166"),
        "alarm_clock": ("#FF595E", "#FFFFFF", "#FFCA3A"),
        "gift_box": ("#FF4D6D", "#FFD166", "#FFFFFF"),
        "book": ("#4895EF", "#F8F9FA", "#FFD166"),
    }
    p_hex, s_hex, a_hex = motif_palettes.get(motif, ("#35DCFF", "#FF77B7", "#FFD166"))

    if style == "neon":
        c1 = _hex_rgba(p_hex, 70)
        c2 = _hex_rgba(s_hex, 255)
        edge = _hex_rgba(p_hex, 255)
        outline_w = 5
    elif style == "pixel":
        c1 = _hex_rgba(p_hex, 255)
        c2 = _hex_rgba(s_hex, 255)
        edge = (24, 20, 37, 255)
        outline_w = 6
    elif style == "kawaii":
        # Pastel shift
        r1, g1, b1, _ = _hex_rgba(p_hex)
        c1 = (min(255, int(r1 * 0.65 + 95)), min(255, int(g1 * 0.65 + 95)), min(255, int(b1 * 0.65 + 95)), 255)
        c2 = _hex_rgba(s_hex, 255)
        edge = (59, 36, 64, 255)
        outline_w = 5
    elif style == "scifi":
        c1 = (16, 190, 220, 95)
        c2 = _hex_rgba(a_hex, 230)
        edge = (53, 220, 255, 255)
        outline_w = 4
    else:  # flat
        c1 = _hex_rgba(p_hex, 255)
        c2 = _hex_rgba(s_hex, 255)
        edge = _hex_rgba(p_hex, 255)
        outline_w = 2

    acc = _hex_rgba(a_hex, 255)

    # Motif geometry on 128x128
    if motif == "coffee_cup":
        dr.rounded_rectangle((28, 48, 92, 104), radius=14, fill=c1, outline=edge, width=outline_w)
        dr.arc((82, 56, 110, 88), -90, 90, fill=edge, width=outline_w + 2)
        dr.rounded_rectangle((22, 102, 98, 112), radius=5, fill=c2, outline=edge, width=max(2, outline_w - 1))
        for sx in (46, 60, 74):
            dr.arc((sx - 6, 20, sx + 6, 42), 90, 270, fill=c2, width=4)
    elif motif == "boba_tea":
        dr.polygon([(36, 42), (92, 42), (82, 112), (46, 112)], fill=c1, outline=edge, width=outline_w)
        dr.rectangle((32, 34, 96, 44), fill=c2, outline=edge, width=max(2, outline_w - 1))
        dr.line((68, 14, 62, 56), fill=acc, width=7)
        for bx, by in ((52, 98), (64, 100), (74, 96), (58, 86), (70, 84)):
            dr.ellipse((bx - 6, by - 6, bx + 6, by + 6), fill=c2)
    elif motif == "ramen_bowl":
        dr.chord((20, 32, 108, 114), 0, 180, fill=c1, outline=edge, width=outline_w)
        dr.rectangle((42, 72, 86, 82), fill=acc)
        dr.line((26, 46, 104, 24), fill=c2, width=5)
        dr.line((28, 54, 106, 36), fill=acc, width=5)
        for nx in (44, 58, 72):
            dr.arc((nx - 8, 42, nx + 8, 70), 180, 360, fill=c2, width=4)
    elif motif == "pizza_slice":
        dr.polygon([(64, 18), (108, 102), (20, 102)], fill=c1, outline=edge, width=outline_w)
        dr.rounded_rectangle((18, 92, 110, 108), radius=8, fill=acc, outline=edge, width=max(2, outline_w - 1))
        for px, py in ((64, 52), (50, 78), (78, 76)):
            dr.ellipse((px - 8, py - 8, px + 8, py + 8), fill=c2)
    elif motif == "cake_slice":
        dr.polygon([(22, 66), (104, 42), (104, 102), (22, 102)], fill=c1, outline=edge, width=outline_w)
        dr.rectangle((24, 72, 102, 82), fill=c2)
        dr.ellipse((54, 24, 76, 46), fill=acc, outline=edge, width=3)
    elif motif == "heart":
        dr.polygon(_heart_points(64, 62, 46), fill=c1, outline=edge, width=outline_w)
    elif motif == "star":
        dr.polygon(_star_points(64, 66, 48, 22), fill=c1, outline=edge, width=outline_w)
    elif motif == "lightning":
        pts = [(70, 14), (32, 68), (58, 68), (48, 114), (96, 56), (68, 56)]
        dr.polygon(pts, fill=c1, outline=edge, width=outline_w)
    elif motif == "fire":
        dr.polygon([(64, 14), (98, 58), (94, 96), (64, 114), (34, 96), (30, 58)], fill=c1, outline=edge, width=outline_w)
        dr.polygon([(64, 46), (82, 76), (64, 104), (46, 76)], fill=c2)
    elif motif == "crown":
        pts = [(20, 94), (20, 40), (44, 62), (64, 28), (84, 62), (108, 40), (108, 94)]
        dr.polygon(pts, fill=c1, outline=edge, width=outline_w)
        for gx, gy in ((20, 38), (64, 26), (108, 38)):
            dr.ellipse((gx - 7, gy - 7, gx + 7, gy + 7), fill=acc)
    elif motif == "trophy":
        dr.polygon([(34, 24), (94, 24), (84, 72), (44, 72)], fill=c1, outline=edge, width=outline_w)
        dr.arc((18, 30, 42, 60), 90, 270, fill=edge, width=5)
        dr.arc((86, 30, 110, 60), -90, 90, fill=edge, width=5)
        dr.rectangle((56, 72, 72, 94), fill=c2, outline=edge, width=3)
        dr.rounded_rectangle((36, 94, 92, 110), radius=4, fill=c1, outline=edge, width=outline_w)
    elif motif == "music_note":
        dr.rectangle((48, 24, 94, 38), fill=c1, outline=edge, width=3)
        dr.line((50, 34, 50, 90), fill=edge, width=7)
        dr.line((90, 30, 90, 82), fill=edge, width=7)
        dr.ellipse((28, 76, 58, 102), fill=c2, outline=edge, width=outline_w)
        dr.ellipse((68, 68, 98, 94), fill=c1, outline=edge, width=outline_w)
    elif motif == "headphones":
        dr.arc((22, 22, 106, 104), 180, 360, fill=edge, width=10)
        dr.rounded_rectangle((18, 64, 42, 104), radius=10, fill=c1, outline=edge, width=outline_w)
        dr.rounded_rectangle((86, 64, 110, 104), radius=10, fill=c1, outline=edge, width=outline_w)
        dr.rounded_rectangle((36, 70, 46, 98), radius=4, fill=acc)
        dr.rounded_rectangle((82, 70, 92, 98), radius=4, fill=acc)
    elif motif == "gamepad":
        dr.rounded_rectangle((16, 40, 112, 94), radius=24, fill=c1, outline=edge, width=outline_w)
        dr.rectangle((36, 54, 44, 80), fill=c2)
        dr.rectangle((27, 63, 53, 71), fill=c2)
        dr.ellipse((78, 52, 90, 64), fill=acc)
        dr.ellipse((88, 66, 100, 78), fill=c2)
    elif motif == "laptop":
        dr.rounded_rectangle((22, 26, 106, 84), radius=8, fill=c2, outline=edge, width=outline_w)
        dr.rounded_rectangle((30, 34, 98, 76), radius=4, fill=c1)
        dr.polygon([(14, 86), (114, 86), (120, 102), (8, 102)], fill=c2, outline=edge, width=outline_w)
    elif motif == "code_bug":
        dr.ellipse((38, 40, 90, 106), fill=c1, outline=edge, width=outline_w)
        dr.ellipse((46, 22, 82, 52), fill=c2, outline=edge, width=outline_w)
        for ly in (54, 72, 90):
            dr.line((18, ly - 6, 40, ly), fill=edge, width=5)
            dr.line((88, ly, 110, ly - 6), fill=edge, width=5)
        dr.line((64, 46, 64, 104), fill=edge, width=4)
    elif motif == "rocket":
        dr.polygon([(64, 14), (88, 52), (82, 92), (46, 92), (40, 52)], fill=c1, outline=edge, width=outline_w)
        dr.polygon([(42, 72), (24, 98), (46, 92)], fill=c2, outline=edge, width=3)
        dr.polygon([(86, 72), (104, 98), (82, 92)], fill=c2, outline=edge, width=3)
        dr.ellipse((52, 42, 76, 66), fill=acc, outline=edge, width=3)
        dr.polygon([(52, 94), (64, 118), (76, 94)], fill=(255, 180, 0, 255))
    elif motif == "planet":
        dr.ellipse((32, 32, 96, 96), fill=c1, outline=edge, width=outline_w)
        dr.arc((12, 46, 116, 82), -15, 195, fill=c2, width=8)
        dr.ellipse((48, 46, 62, 60), fill=acc)
    elif motif == "sun":
        dr.ellipse((38, 38, 90, 90), fill=c1, outline=edge, width=outline_w)
        for i in range(8):
            a = i * math.pi / 4.0
            dr.line((64 + 34 * math.cos(a), 64 + 34 * math.sin(a), 64 + 50 * math.cos(a), 64 + 50 * math.sin(a)), fill=acc, width=6)
    elif motif == "moon":
        dr.ellipse((26, 22, 102, 98), fill=c1, outline=edge, width=outline_w)
        dr.ellipse((48, 16, 114, 82), fill=(0, 0, 0, 0))
        # Mask crescent cleanly
        cut = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        cd = ImageDraw.Draw(cut)
        cd.ellipse((26, 22, 102, 98), fill=c1, outline=edge, width=outline_w)
        mask_d = Image.new("L", (size, size), 255)
        ImageDraw.Draw(mask_d).ellipse((52, 16, 116, 80), fill=0)
        base.paste(cut, (0, 0), mask_d)
        dr = ImageDraw.Draw(base)
        dr.polygon(_star_points(94, 34, 10, 4), fill=c2)
    elif motif == "rain_cloud":
        dr.ellipse((24, 42, 62, 80), fill=c1, outline=edge, width=outline_w)
        dr.ellipse((44, 26, 88, 70), fill=c1, outline=edge, width=outline_w)
        dr.ellipse((68, 42, 106, 80), fill=c1, outline=edge, width=outline_w)
        dr.rectangle((38, 56, 92, 80), fill=c1)
        for dx in (40, 64, 88):
            dr.line((dx, 88, dx - 6, 108), fill=c2, width=6)
    elif motif == "umbrella":
        dr.chord((18, 22, 110, 94), 180, 360, fill=c1, outline=edge, width=outline_w)
        dr.line((64, 22, 64, 98), fill=edge, width=6)
        dr.arc((44, 86, 68, 110), 0, 180, fill=edge, width=6)
    elif motif == "alarm_clock":
        dr.ellipse((24, 32, 104, 112), fill=c1, outline=edge, width=outline_w)
        dr.ellipse((34, 42, 94, 102), fill=c2)
        dr.ellipse((20, 20, 44, 44), fill=acc, outline=edge, width=4)
        dr.ellipse((84, 20, 108, 44), fill=acc, outline=edge, width=4)
        dr.line((64, 72, 64, 50), fill=edge, width=5)
        dr.line((64, 72, 82, 78), fill=edge, width=5)
    elif motif == "gift_box":
        dr.rounded_rectangle((24, 50, 104, 110), radius=8, fill=c1, outline=edge, width=outline_w)
        dr.rounded_rectangle((20, 36, 108, 54), radius=6, fill=c1, outline=edge, width=outline_w)
        dr.rectangle((56, 36, 72, 110), fill=c2)
        dr.ellipse((40, 18, 64, 38), fill=c2, outline=edge, width=4)
        dr.ellipse((64, 18, 88, 38), fill=c2, outline=edge, width=4)
    elif motif == "book":
        dr.rounded_rectangle((24, 22, 104, 108), radius=10, fill=c1, outline=edge, width=outline_w)
        dr.rectangle((24, 22, 42, 108), fill=acc, outline=edge, width=outline_w)
        dr.rounded_rectangle((50, 38, 92, 62), radius=4, fill=c2)

    # Apply style finishing pass
    if style == "neon":
        glow = base.filter(ImageFilter.GaussianBlur(radius=4.5))
        out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        out.alpha_composite(glow)
        out.alpha_composite(base)
        return out.resize((64, 64), Image.Resampling.LANCZOS)

    if style == "pixel":
        small = base.resize((16, 16), Image.Resampling.BILINEAR)
        arr = np.asarray(small, dtype=np.uint8).copy()
        alpha = arr[..., 3] > 80
        out16 = np.zeros_like(arr)
        out16[alpha] = arr[alpha]
        out16[alpha, 3] = 255
        # Quantize RGB slightly to retro 32-step levels
        out16[..., :3] = (out16[..., :3] // 32) * 32 + 16
        # Add 1px dark retro outline on transparent border pixels
        padded = np.pad(alpha, 1, mode="constant", constant_values=False)
        dilated = (
            padded[:-2, 1:-1] | padded[2:, 1:-1] | padded[1:-1, :-2] | padded[1:-1, 2:]
        )
        border = dilated & (~alpha)
        out16[border] = [24, 20, 37, 255]
        return Image.fromarray(out16, mode="RGBA").resize((64, 64), Image.Resampling.NEAREST)

    if style == "kawaii":
        # Cute glossy highlight + tiny cheek blush where there's body alpha
        arr = np.asarray(base, dtype=np.uint8)
        if np.any(arr[64:84, 44:84, 3] > 200):
            dr = ImageDraw.Draw(base)
            dr.ellipse((42, 68, 52, 75), fill=(255, 130, 175, 220))
            dr.ellipse((76, 68, 86, 75), fill=(255, 130, 175, 220))
            dr.ellipse((46, 56, 52, 62), fill=(59, 36, 64, 255))
            dr.ellipse((76, 56, 82, 62), fill=(59, 36, 64, 255))
        return base.resize((64, 64), Image.Resampling.LANCZOS)

    if style == "flat":
        arr = np.asarray(base, dtype=np.float32).copy()
        yy, xx = np.ogrid[:size, :size]
        diag = (xx + yy) > size
        arr[diag, :3] *= 0.84
        return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), mode="RGBA").resize((64, 64), Image.Resampling.LANCZOS)

    if style == "scifi":
        arr = np.asarray(base, dtype=np.float32).copy()
        # Subtle scanlines inside sprite alpha
        arr[::4, :, :3] *= 0.72
        sc = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), mode="RGBA")
        hd = ImageDraw.Draw(sc)
        c_hud = (53, 220, 255, 230)
        # Corner HUD brackets
        hd.line((8, 22, 8, 8, 22, 8), fill=c_hud, width=3)
        hd.line((106, 8, 120, 8, 120, 22), fill=c_hud, width=3)
        hd.line((8, 106, 8, 120, 22, 120), fill=c_hud, width=3)
        hd.line((106, 120, 120, 120, 120, 106), fill=c_hud, width=3)
        return sc.resize((64, 64), Image.Resampling.LANCZOS)

    return base.resize((64, 64), Image.Resampling.LANCZOS)


# ---------------------------------------------------------------------------
# Circular Wallpapers (466x466 RGB565)
# ---------------------------------------------------------------------------

def _render_wallpaper(name: str) -> Image.Image:
    dim = 466
    yy, xx = np.mgrid[0:dim, 0:dim].astype(np.float32)
    nx = (xx - dim * 0.5) / (dim * 0.5)
    ny = (yy - dim * 0.5) / (dim * 0.5)
    rr = np.sqrt(nx * nx + ny * ny)
    rgb = np.zeros((dim, dim, 3), dtype=np.float32)

    rng = random.Random(hash(name) & 0xFFFFFFFF)

    if name == "aurora_borealis":
        rgb[..., 2] = 28 + 30 * np.clip(-ny, 0, 1)
        band = np.exp(-((ny + 0.15 - 0.25 * np.sin(nx * 3.2)) ** 2) * 14.0)
        band2 = np.exp(-((ny - 0.12 - 0.20 * np.cos(nx * 2.5)) ** 2) * 10.0)
        rgb[..., 0] = 25 * band2
        rgb[..., 1] = 220 * band + 90 * band2
        rgb[..., 2] += 180 * band + 190 * band2
    elif name == "cyber_grid_sunset":
        sky = np.clip(0.5 - ny, 0, 1)
        rgb[..., 0] = 180 * sky + 25
        rgb[..., 1] = 40 * (1.0 - sky) + 20
        rgb[..., 2] = 130 * (1.0 - sky) + 60
        sun = rr < 0.38
        rgb[sun & (ny < 0.05), 0] = 255
        rgb[sun & (ny < 0.05), 1] = 160 * (0.4 - ny[sun & (ny < 0.05)])
        rgb[sun & (ny < 0.05), 2] = 90
        grid = (ny > 0.05) & ((np.abs((xx % 28) - 14) < 1.5) | (np.abs((yy % 24) - 12) < 1.5))
        rgb[grid, 0] = 255
        rgb[grid, 1] = 60
        rgb[grid, 2] = 210
    elif name == "deep_space_nebula":
        swirl = 0.5 + 0.5 * np.sin(nx * 4.0 + np.cos(ny * 3.5))
        glow = np.exp(-rr * 1.4)
        rgb[..., 0] = 160 * swirl * glow + 15
        rgb[..., 1] = 45 * glow + 12
        rgb[..., 2] = 220 * glow + 40 * swirl
    elif name == "sakura_night_moon":
        rgb[..., 0] = 18 + 20 * np.clip(ny + 0.5, 0, 1)
        rgb[..., 1] = 14
        rgb[..., 2] = 48 + 30 * np.clip(-ny, 0, 1)
        moon = ((nx - 0.25) ** 2 + (ny + 0.28) ** 2) < 0.045
        rgb[moon] = [255, 240, 200]
    elif name == "lofi_rain_window":
        rgb[..., 0] = 24 + 28 * (1.0 - ny * 0.5)
        rgb[..., 1] = 38 + 40 * (1.0 - ny * 0.5)
        rgb[..., 2] = 72 + 50 * np.clip(-ny, 0, 1)
    elif name == "golden_hour_clouds":
        t = np.clip((ny + 1.0) * 0.5, 0, 1)
        rgb[..., 0] = 250 - 70 * t
        rgb[..., 1] = 175 - 85 * t
        rgb[..., 2] = 85 + 90 * (1.0 - t)
    elif name == "matrix_digital_rain":
        rgb[..., 1] = 28 + 35 * np.exp(-rr * 1.1)
    elif name == "pastel_cotton_candy":
        t = np.clip((nx + ny + 1.5) / 3.0, 0, 1)
        rgb[..., 0] = 255 * (1.0 - 0.25 * t)
        rgb[..., 1] = 165 + 45 * np.sin(t * math.pi)
        rgb[..., 2] = 210 + 40 * t
    elif name == "ocean_bioluminescence":
        wave = 0.5 + 0.5 * np.sin(nx * 5.0 + ny * 3.0)
        rgb[..., 0] = 10 + 20 * wave
        rgb[..., 1] = 90 + 135 * wave * np.exp(-rr * 0.8)
        rgb[..., 2] = 140 + 110 * np.exp(-rr * 0.6)
    elif name == "fireplace_ember_glow":
        glow = np.exp(-((nx ** 2) + ((ny - 0.55) ** 2)) * 2.2)
        rgb[..., 0] = 255 * glow + 20
        rgb[..., 1] = 115 * glow + 8
        rgb[..., 2] = 25 * glow
    elif name == "retro_synthwave_sun":
        rgb[..., 0] = 45
        rgb[..., 1] = 10
        rgb[..., 2] = 75
        sun = (nx ** 2 + ny ** 2) < 0.25
        stripes = ((yy // 14) % 2 == 0) | (ny < 0.0)
        rgb[sun & stripes, 0] = 255
        rgb[sun & stripes, 1] = 180 * np.clip(0.5 - ny[sun & stripes], 0.1, 1.0)
        rgb[sun & stripes, 2] = 70
    elif name == "snowy_pine_twilight":
        t = np.clip((ny + 1.0) * 0.5, 0, 1)
        rgb[..., 0] = 20 + 25 * (1.0 - t)
        rgb[..., 1] = 42 + 48 * (1.0 - t)
        rgb[..., 2] = 88 + 75 * (1.0 - t)
    elif name == "zen_bamboo_mist":
        mist = np.exp(-((ny - 0.1) ** 2) * 3.0)
        rgb[..., 0] = 40 + 50 * mist
        rgb[..., 1] = 95 + 85 * mist
        rgb[..., 2] = 75 + 65 * mist
    elif name == "neon_tokyo_bokeh":
        rgb[..., 0] = 22
        rgb[..., 1] = 14
        rgb[..., 2] = 42
    elif name == "minimal_amoled_rings":
        rings = np.exp(-((np.sin(rr * 22.0)) ** 2) * 18.0) * np.exp(-rr * 0.9)
        rgb[..., 0] = 25 * rings
        rgb[..., 1] = 195 * rings
        rgb[..., 2] = 245 * rings
    elif name == "tet_lantern_night":
        rgb[..., 0] = 65 * np.exp(-rr * 0.9) + 18
        rgb[..., 1] = 14
        rgb[..., 2] = 24

    img = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8), mode="RGB").convert("RGBA")
    dr = ImageDraw.Draw(img)

    # Vector detail accents per wallpaper
    if name in ("deep_space_nebula", "aurora_borealis", "sakura_night_moon", "retro_synthwave_sun"):
        for _ in range(70):
            sx, sy = rng.randint(40, dim - 40), rng.randint(40, dim - 40)
            sr = rng.randint(1, 3)
            dr.ellipse((sx - sr, sy - sr, sx + sr, sy + sr), fill=(255, 255, 255, rng.randint(130, 240)))
    if name == "sakura_night_moon":
        for _ in range(28):
            px, py = rng.randint(50, dim - 50), rng.randint(50, dim - 50)
            dr.ellipse((px, py, px + 10, py + 6), fill=(255, 175, 205, 210))
    elif name == "matrix_digital_rain":
        for col in range(28, dim - 28, 18):
            y0 = rng.randint(30, dim - 140)
            for k in range(8):
                dr.rectangle((col, y0 + k * 14, col + 8, y0 + k * 14 + 9), fill=(57, 255, 90, 60 + k * 24))
    elif name in ("neon_tokyo_bokeh", "pastel_cotton_candy"):
        pal = [(255, 80, 180, 110), (53, 220, 255, 110), (255, 215, 90, 110)]
        for _ in range(26):
            bx, by = rng.randint(50, dim - 50), rng.randint(50, dim - 50)
            br = rng.randint(14, 38)
            dr.ellipse((bx - br, by - br, bx + br, by + br), fill=rng.choice(pal))
    elif name == "tet_lantern_night":
        for lx, ly in ((140, 150), (233, 120), (326, 165), (175, 275), (295, 270)):
            dr.ellipse((lx - 26, ly - 32, lx + 26, ly + 32), fill=(245, 50, 60, 235), outline=(255, 215, 0, 255), width=3)
            dr.line((lx, ly - 48, lx, ly - 32), fill=(255, 215, 0, 255), width=3)
            dr.line((lx, ly + 32, lx, ly + 52), fill=(255, 215, 0, 255), width=3)
    elif name == "zen_bamboo_mist":
        for bx in (110, 145, 320, 355):
            dr.rectangle((bx, 40, bx + 14, dim - 40), fill=(35, 95, 55, 220))
    elif name == "lofi_rain_window":
        for _ in range(42):
            rx, ry = rng.randint(40, dim - 40), rng.randint(40, dim - 40)
            dr.line((rx, ry, rx - 4, ry + 18), fill=(180, 225, 255, 175), width=2)
    elif name == "snowy_pine_twilight":
        for _ in range(55):
            sx, sy = rng.randint(35, dim - 35), rng.randint(35, dim - 35)
            dr.ellipse((sx, sy, sx + 5, sy + 5), fill=(245, 250, 255, 210))

    masked = _apply_circle_mask(img)
    bg = Image.new("RGBA", (dim, dim), (0, 0, 0, 255))
    bg.alpha_composite(masked)
    return bg


# ---------------------------------------------------------------------------
# EMO Eye Overlays (120x120 .bin and .gif)
# ---------------------------------------------------------------------------

def _render_eye_overlay_static(name: str) -> Image.Image:
    s = 120
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    dr = ImageDraw.Draw(im)

    if name == "sunglasses_cool":
        dr.rounded_rectangle((8, 40, 54, 72), radius=8, fill=(18, 22, 32, 245), outline=(220, 240, 255, 255), width=3)
        dr.rounded_rectangle((66, 40, 112, 72), radius=8, fill=(18, 22, 32, 245), outline=(220, 240, 255, 255), width=3)
        dr.line((54, 48, 66, 48), fill=(220, 240, 255, 255), width=4)
        dr.line((18, 46, 32, 66), fill=(255, 255, 255, 190), width=4)
        dr.line((76, 46, 90, 66), fill=(255, 255, 255, 190), width=4)
    elif name == "pixel_shades_8bit":
        for lx in (8, 66):
            dr.rectangle((lx, 42, lx + 44, 62), fill=(15, 15, 20, 255))
            dr.rectangle((lx + 6, 62, lx + 38, 70), fill=(15, 15, 20, 255))
            dr.rectangle((lx + 6, 46, lx + 14, 52), fill=(255, 255, 255, 230))
        dr.rectangle((52, 46, 66, 54), fill=(15, 15, 20, 255))
    elif name == "star_glasses":
        dr.polygon(_star_points(34, 58, 24, 11), fill=(255, 210, 40, 220), outline=(255, 255, 255, 255), width=3)
        dr.polygon(_star_points(86, 58, 24, 11), fill=(255, 210, 40, 220), outline=(255, 255, 255, 255), width=3)
        dr.line((52, 56, 68, 56), fill=(255, 255, 255, 255), width=4)
    elif name == "heart_glasses":
        dr.polygon(_heart_points(34, 58, 22), fill=(255, 65, 125, 225), outline=(255, 220, 235, 255), width=3)
        dr.polygon(_heart_points(86, 58, 22), fill=(255, 65, 125, 225), outline=(255, 220, 235, 255), width=3)
        dr.line((52, 54, 68, 54), fill=(255, 220, 235, 255), width=4)
    elif name == "reading_glasses":
        dr.ellipse((12, 38, 54, 78), fill=(160, 230, 255, 55), outline=(255, 195, 90, 255), width=4)
        dr.ellipse((66, 38, 108, 78), fill=(160, 230, 255, 55), outline=(255, 195, 90, 255), width=4)
        dr.arc((50, 46, 70, 62), 180, 360, fill=(255, 195, 90, 255), width=4)
    elif name == "monocle_gold":
        dr.ellipse((62, 34, 106, 78), fill=(255, 240, 180, 50), outline=(255, 200, 40, 255), width=5)
        dr.line((104, 66, 112, 110), fill=(255, 200, 40, 255), width=3)
    elif name == "party_hat":
        dr.polygon([(60, 12), (96, 86), (24, 86)], fill=(120, 90, 255, 255), outline=(255, 255, 255, 255), width=3)
        dr.ellipse((52, 4, 68, 20), fill=(255, 220, 50, 255))
        dr.line((36, 62, 84, 62), fill=(255, 105, 180, 255), width=6)
    elif name == "crown_mini":
        dr.polygon([(22, 78), (22, 34), (42, 52), (60, 22), (78, 52), (98, 34), (98, 78)], fill=(255, 210, 40, 255), outline=(255, 248, 200, 255), width=3)
        dr.ellipse((55, 52, 65, 62), fill=(53, 220, 255, 255))
    elif name == "halo_angel":
        dr.ellipse((24, 24, 96, 52), fill=None, outline=(255, 235, 90, 255), width=8)
        dr.ellipse((26, 26, 94, 50), fill=None, outline=(255, 255, 220, 255), width=3)
    elif name == "devil_horns":
        dr.polygon([(20, 74), (16, 22), (46, 56)], fill=(235, 35, 65, 255), outline=(255, 150, 165, 255), width=3)
        dr.polygon([(100, 74), (104, 22), (74, 56)], fill=(235, 35, 65, 255), outline=(255, 150, 165, 255), width=3)
    elif name == "cat_ears_pink":
        dr.polygon([(18, 78), (26, 22), (54, 58)], fill=(255, 130, 185, 255), outline=(255, 230, 242, 255), width=3)
        dr.polygon([(102, 78), (94, 22), (66, 58)], fill=(255, 130, 185, 255), outline=(255, 230, 242, 255), width=3)
    elif name == "blush_stickers":
        dr.ellipse((14, 52, 46, 74), fill=(255, 105, 155, 220))
        dr.ellipse((74, 52, 106, 74), fill=(255, 105, 155, 220))
        for bx in (24, 84):
            dr.line((bx, 58, bx - 4, 68), fill=(255, 220, 235, 230), width=2)
            dr.line((bx + 12, 58, bx + 8, 68), fill=(255, 220, 235, 230), width=2)
    return im


def _render_eye_overlay_gif_frames(name: str, n_frames: int = 12) -> list[Image.Image]:
    frames: list[Image.Image] = []
    s = 120
    for f in range(n_frames):
        ph = 2.0 * math.pi * f / n_frames
        im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        dr = ImageDraw.Draw(im)
        if name == "sparkle_twinkle":
            r1 = 14 + 8 * math.sin(ph)
            r2 = 12 + 8 * math.cos(ph)
            dr.polygon(_star_points(34, 42, r1, r1 * 0.35, n=4), fill=(255, 235, 110, 255))
            dr.polygon(_star_points(84, 72, r2, r2 * 0.35, n=4), fill=(110, 240, 255, 255))
        elif name == "heart_pulse_overlay":
            sc = 28 + 8 * math.sin(ph)
            dr.polygon(_heart_points(60, 56, sc), fill=(255, 75, 135, 255), outline=(255, 220, 235, 255), width=2)
        elif name == "dizzy_spiral_overlay":
            pts: list[tuple[float, float]] = []
            for k in range(36):
                a = ph + k * 0.45
                rr = 4.0 + k * 1.15
                pts.append((60 + rr * math.cos(a), 60 + rr * math.sin(a)))
            dr.line(pts, fill=(185, 130, 255, 255), width=4)
        elif name == "teardrop_fall":
            y = 24 + ((f * 7) % 72)
            dr.polygon([(60, y), (74, y + 24), (60, y + 36), (46, y + 24)], fill=(70, 210, 255, 255), outline=(230, 250, 255, 255), width=2)
        elif name == "anger_vein_pulse":
            sc = 1.0 + 0.16 * math.sin(ph)
            o = int(14 * sc)
            dr.arc((60 - o - 12, 60 - o - 12, 60 - 4, 60 - 4), 0, 90, fill=(255, 60, 80, 255), width=5)
            dr.arc((60 + 4, 60 - o - 12, 60 + o + 12, 60 - 4), 90, 180, fill=(255, 60, 80, 255), width=5)
            dr.arc((60 - o - 12, 60 + 4, 60 - 4, 60 + o + 12), 270, 360, fill=(255, 60, 80, 255), width=5)
            dr.arc((60 + 4, 60 + 4, 60 + o + 12, 60 + o + 12), 180, 270, fill=(255, 60, 80, 255), width=5)
        elif name == "zzz_sleep_float":
            for idx, (bx, by) in enumerate(((42, 76), (62, 54), (82, 32))):
                dy = -((f * 3 + idx * 6) % 24)
                sz = 12 + idx * 4
                dr.line((bx, by + dy, bx + sz, by + dy, bx, by + sz + dy, bx + sz, by + sz + dy), fill=(150, 220, 255, 255), width=3)
        elif name == "music_bars_mini":
            for bi in range(4):
                bh = int(20 + 36 * (0.5 + 0.5 * math.sin(ph + bi * 1.1)))
                x0 = 20 + bi * 22
                dr.rounded_rectangle((x0, 96 - bh, x0 + 14, 96), radius=3, fill=(53, 220, 255, 255))
        elif name == "loading_orbit_ring":
            for dot in range(8):
                ang = ph + dot * math.pi / 4.0
                dx, dy = 60 + 34 * math.cos(ang), 60 + 34 * math.sin(ang)
                r = 3 + (dot % 4) * 1.5
                dr.ellipse((dx - r, dy - r, dx + r, dy + r), fill=(53, 220, 255, 255))
        frames.append(im)
    return frames


# ---------------------------------------------------------------------------
# 108 Curated Animated GIFs (12 frames, cyclic loop)
# ---------------------------------------------------------------------------

def _render_gif_frames(cat: str, name: str, n_frames: int = 12) -> list[Image.Image]:
    s = 180 if cat == "bg" else 160
    cx, cy = s * 0.5, s * 0.5
    rng_seed = int.from_bytes(hashlib.sha256(f"{cat}/{name}".encode()).digest()[:4], "big")
    frames: list[Image.Image] = []

    def has(token: str) -> bool:
        return f"_{token}_" in f"_{name}_"

    for f in range(n_frames):
        ph = 2.0 * math.pi * f / n_frames
        rng = random.Random(rng_seed)
        if cat == "bg":
            im = Image.new("RGBA", (s, s), (6, 8, 16, 255))
        else:
            im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
        dr = ImageDraw.Draw(im)

        if cat != "bg" and draw_named_motif(dr, name, ph, f):
            frames.append(im)
            continue

        # ---- Category: bg (22) ----
        if cat == "bg":
            if name in ("rain_drops_window", "weather_rain_pour"):
                for i in range(18):
                    rx = rng.randint(15, s - 15)
                    ry = (rng.randint(0, s) + f * 15) % s
                    dr.line((rx, ry, rx - 3, ry + 16), fill=(110, 215, 255, 220), width=3)
            elif name in ("snowfall_gentle", "sakura_falling", "autumn_leaves"):
                col = (240, 248, 255, 235) if has("snow") else ((255, 165, 200, 235) if has("sakura") else (255, 160, 50, 235))
                for i in range(20):
                    sx = (rng.randint(10, s - 10) + int(8 * math.sin(ph + i))) % s
                    sy = (rng.randint(0, s) + f * 14) % s
                    dr.ellipse((sx, sy, sx + 7, sy + 7), fill=col)
            elif name in ("cyber_tunnel", "galaxy_warp", "radar_scanner"):
                for r_i in range(4):
                    rr = ((f * 8 + r_i * 22) % 86) + 4
                    col = (53, 220, 255, 220) if has("cyber") or has("radar") else (190, 120, 255, 220)
                    dr.ellipse((cx - rr, cy - rr, cx + rr, cy + rr), outline=col, width=3)
                if name == "radar_scanner":
                    dr.line((cx, cy, cx + 76 * math.cos(ph), cy + 76 * math.sin(ph)), fill=(0, 255, 163, 255), width=4)
            elif name in ("matrix_code_rain",):
                for col_x in range(16, s - 16, 16):
                    y_head = (rng.randint(0, s) + f * 15) % s
                    for k in range(5):
                        dr.rectangle((col_x, (y_head - k * 14) % s, col_x + 8, ((y_head - k * 14) % s) + 9), fill=(40, 255, 95, 240 - k * 40))
            elif name == "lanterns_floating":
                for k in range(5):
                    x = 26 + k * 31
                    y = (k * 33 - f * 7) % 140 + 12
                    dr.ellipse((x - 9, y - 13, x + 9, y + 13), fill=(255, 150, 60, 255), outline=(255, 230, 150, 255), width=2)
                    dr.line((x, y + 13, x, y + 25), fill=(255, 80, 90, 255), width=2)
            elif name == "disco_lights":
                for k, col in enumerate(((255, 70, 180, 150), (50, 200, 255, 150), (100, 255, 170, 150))):
                    x = 90 + 65 * math.sin(ph + k * 2)
                    dr.polygon([(90, 16), (x - 30, 168), (x + 30, 168)], fill=col)
                dr.ellipse((67, 18, 113, 64), fill=(190, 210, 240, 255))
                for x in (77, 90, 103): dr.line((x, 22, x, 60), fill=(60, 80, 120, 255), width=2)
            elif name == "fireworks_night":
                for k in range(3):
                    x, y = 46 + k * 44, 53 + (k % 2) * 45
                    r = 5 + (f * 5 + k * 14) % 38
                    for ray in range(10):
                        a = ray * math.pi / 5
                        dr.line((x+r*0.35*math.cos(a),y+r*0.35*math.sin(a),x+r*math.cos(a),y+r*math.sin(a)),fill=(255,100+k*60,150,255),width=2)
            elif name == "confetti_party_bg":
                pal = [(255, 80, 140, 240), (53, 220, 255, 240), (255, 215, 70, 240), (90, 255, 150, 240)]
                for i in range(12):
                    ang = i * math.pi / 6.0 + ph * 0.5
                    dist = 20 + ((f * 7 + (i % 3) * 18) % 58)
                    px, py = cx + dist * math.cos(ang), cy + dist * math.sin(ang)
                    dr.ellipse((px - 5, py - 5, px + 5, py + 5), fill=pal[i % len(pal)])
            elif name in ("aurora_wave", "ocean_waves_glow", "sunset_clouds_drift"):
                col = (50, 255, 180, 210) if has("aurora") else ((50, 200, 255, 210) if has("ocean") else (255, 145, 75, 210))
                for band in range(3):
                    pts = [(x, cy - 24 + band * 26 + 14 * math.sin(ph + x * 0.05 + band)) for x in range(0, s + 10, 12)]
                    dr.line(pts, fill=col, width=7)
            elif name == "lofi_vinyl_spin":
                dr.ellipse((24, 24, s - 24, s - 24), fill=(26, 26, 36, 255), outline=(140, 120, 255, 240), width=4)
                dr.ellipse((68, 68, s - 68, s - 68), fill=(255, 130, 175, 255))
                dr.line((cx + 28 * math.cos(ph), cy + 28 * math.sin(ph), cx + 56 * math.cos(ph), cy + 56 * math.sin(ph)), fill=(255, 255, 255, 180), width=3)
            elif name == "equalizer_pulse":
                for b in range(7):
                    bh = int(20 + 68 * (0.5 + 0.5 * math.sin(ph + b * 0.9)))
                    dr.rounded_rectangle((18 + b * 22, s - 24 - bh, 34 + b * 22, s - 24), radius=4, fill=(53, 220, 255, 240))
            else:  # neon_stars, campfire_sparks, heart_bokeh_float, lightning_storm, bubble_underwater
                for i in range(14):
                    px = rng.randint(20, s - 20)
                    py = (rng.randint(20, s - 20) - f * 10) % s
                    r = 4 + int(3 * math.sin(ph + i))
                    col = (255, 110, 180, 220) if has("heart") else ((255, 165, 50, 230) if has("campfire") else (120, 235, 255, 230))
                    dr.ellipse((px - r, py - r, px + r, py + r), fill=col)

        # ---- Category: meme / explain / emotion / holiday ----
        else:
            dy = int(6 * math.sin(ph))
            pulse = 1.0 + 0.12 * math.sin(ph)

            # Visual themes matched semantically by name
            if has("heart") or has("love") or has("kiss") or has("valentine") or has("rose") or has("shy"):
                sc = 40 * pulse
                dr.polygon(_heart_points(cx, cy + dy, sc), fill=(255, 70, 130, 255), outline=(255, 225, 235, 255), width=4)
                for k in range(3):
                    a = ph + k * 2.1
                    dr.polygon(_heart_points(cx + 50 * math.cos(a), cy + 50 * math.sin(a), 12), fill=(255, 175, 205, 240))
            elif has("star") or has("excited") or has("proud") or has("sparkle") or has("galaxy"):
                dr.polygon(_star_points(cx, cy + dy, 46 * pulse, 20 * pulse, rot=-math.pi / 2 + 0.15 * math.sin(ph)), fill=(255, 215, 60, 255), outline=(255, 250, 220, 255), width=4)
            elif has("fire") or has("angry") or has("grumpy") or has("fine") or has("table_flip"):
                dr.polygon([(cx, 22 + dy), (cx + 42, 74), (cx + 36, 128), (cx, 142), (cx - 36, 128), (cx - 42, 74)], fill=(255, 85, 25, 255), outline=(255, 220, 140, 255), width=4)
                dr.polygon([(cx, 58 + dy), (cx + 22, 92), (cx, 128), (cx - 22, 92)], fill=(255, 225, 60, 255))
            elif has("rain") or has("sad") or has("crying") or has("sick"):
                dr.ellipse((34, 34 + dy, 80, 80 + dy), fill=(130, 200, 240, 255), outline=(220, 245, 255, 255), width=4)
                dr.ellipse((66, 24 + dy, 118, 76 + dy), fill=(130, 200, 240, 255), outline=(220, 245, 255, 255), width=4)
                dr.rectangle((52, 46 + dy, 102, 80 + dy), fill=(130, 200, 240, 255))
                for dx in (54, 80, 106):
                    ry = 86 + ((f * 6 + dx) % 44)
                    dr.line((dx, ry, dx - 4, ry + 16), fill=(70, 205, 255, 255), width=5)
            elif has("bolt") or has("shocked") or has("lightning") or has("storm"):
                sc = pulse
                pts = [(88, 18), (44, 82), (76, 82), (62, 142), (118, 68), (84, 68)]
                dr.polygon([(cx + (x - cx) * sc, cy + (y - cy) * sc) for x, y in pts], fill=(255, 235, 30, 255), outline=(255, 255, 255, 255), width=4)
            elif has("stonks") or has("chart"):
                is_down = has("down")
                pts = [(24, 42), (58, 72), (88, 62), (132, 118)] if is_down else [(24, 118), (58, 86), (88, 96), (132, 38)]
                col = (255, 75, 95, 255) if is_down else (0, 245, 160, 255)
                dr.line(pts, fill=col, width=9)
                kx, ky = pts[-1]
                dr.ellipse((kx - 8 + dy // 2, ky - 8, kx + 8 + dy // 2, ky + 8), fill=(255, 255, 255, 255))
            elif has("loading") or has("gears") or has("sync") or has("thinking") or has("orbit"):
                for dot in range(8):
                    a = ph + dot * math.pi / 4.0
                    dx, dy2 = cx + 44 * math.cos(a), cy + 44 * math.sin(a)
                    r = 6 + (dot % 3) * 3
                    dr.ellipse((dx - r, dy2 - r, dx + r, dy2 + r), fill=(53, 220, 255, 255))
            elif has("checkmark") or has("yes"):
                dr.ellipse((24, 24, 136, 136), fill=(20, 200, 130, 245), outline=(220, 255, 240, 255), width=4)
                dr.line((50, 82, 72, 104, 112, 54), fill=(255, 255, 255, 255), width=10)
            elif has("warning") or has("no_nope") or has("error") or has("surprised"):
                col = (255, 200, 40, 255) if has("warning") or has("surprised") else (255, 65, 90, 255)
                dr.polygon([(cx, 22 + dy), (136, 132), (24, 132)], fill=col, outline=(255, 255, 255, 255), width=4)
                dr.line((cx, 54 + dy, cx, 98 + dy), fill=(30, 20, 30, 255), width=8)
                dr.ellipse((cx - 5, 108 + dy, cx + 5, 118 + dy), fill=(30, 20, 30, 255))
            elif has("confetti") or has("fireworks") or has("new_year") or has("big_win"):
                pal = [(255, 80, 150, 255), (53, 220, 255, 255), (255, 215, 50, 255), (80, 255, 160, 255)]
                for i in range(12):
                    a = i * math.pi / 6.0 + ph * 0.4
                    r = 16 + ((f * 9 + i * 7) % 52)
                    px, py = cx + r * math.cos(a), cy + r * math.sin(a)
                    dr.ellipse((px - 6, py - 6, px + 6, py + 6), fill=pal[i % len(pal)])
            elif has("lightbulb") or has("idea"):
                dr.ellipse((46, 26 + dy, 114, 94 + dy), fill=(255, 230, 75, 255), outline=(255, 255, 220, 255), width=4)
                dr.rounded_rectangle((62, 92 + dy, 98, 118 + dy), radius=6, fill=(180, 200, 220, 255))
                for i in range(5):
                    a = -math.pi + i * math.pi / 4.0
                    r0, r1 = 44 + 4 * math.sin(ph), 58 + 4 * math.sin(ph)
                    dr.line((cx + r0 * math.cos(a), 60 + dy + r0 * math.sin(a), cx + r1 * math.cos(a), 60 + dy + r1 * math.sin(a)), fill=(255, 240, 140, 255), width=4)
            elif has("tet") or has("lantern") or has("christmas") or has("santa") or has("birthday") or has("halloween") or has("graduation"):
                if has("tet_apricot"):
                    for k in range(5):
                        a = ph * 0.25 + k * 2 * math.pi / 5
                        dr.ellipse((cx + 30 * math.cos(a) - 18, cy + dy + 30 * math.sin(a) - 18, cx + 30 * math.cos(a) + 18, cy + dy + 30 * math.sin(a) + 18), fill=(255, 215, 45, 255))
                    dr.ellipse((cx - 14, cy + dy - 14, cx + 14, cy + dy + 14), fill=(235, 60, 45, 255))
                elif has("tet_lucky"):
                    dr.rounded_rectangle((42, 24 + dy, 118, 134 + dy), radius=12, fill=(230, 35, 50, 255), outline=(255, 215, 0, 255), width=5)
                    dr.ellipse((62, 58 + dy, 98, 94 + dy), fill=(255, 215, 0, 255))
                elif has("christmas") or has("santa"):
                    dr.polygon([(cx, 22 + dy), (126, 118), (34, 118)], fill=(35, 185, 85, 255), outline=(220, 255, 225, 255), width=4)
                    dr.polygon(_star_points(cx, 22 + dy, 14, 6), fill=(255, 220, 50, 255))
                    dr.ellipse((60, 68, 72, 80), fill=(255, 70, 90, 255))
                    dr.ellipse((90, 88, 102, 100), fill=(53, 220, 255, 255))
                elif has("halloween"):
                    dr.ellipse((28, 36 + dy, 132, 130 + dy), fill=(255, 120, 20, 255), outline=(90, 35, 10, 255), width=4)
                    dr.polygon([(52, 66 + dy), (68, 66 + dy), (60, 52 + dy)], fill=(255, 235, 80, 255))
                    dr.polygon([(92, 66 + dy), (108, 66 + dy), (100, 52 + dy)], fill=(255, 235, 80, 255))
                else:
                    dr.rounded_rectangle((36, 54 + dy, 124, 128 + dy), radius=12, fill=(255, 130, 175, 255), outline=(255, 240, 245, 255), width=4)
                    dr.ellipse((74, 24 + dy, 86, 48 + dy), fill=(255, 220, 60, 255))
            elif has("coffee") or has("chill") or has("sip_tea"):
                dr.rounded_rectangle((36, 58, 114, 124), radius=14, fill=(198, 139, 89, 255), outline=(255, 240, 220, 255), width=4)
                dr.arc((104, 68, 134, 104), -90, 90, fill=(255, 240, 220, 255), width=6)
                for sx in (58, 76, 94):
                    sy_off = int(6 * math.sin(ph + sx))
                    dr.arc((sx - 6, 26 + sy_off, sx + 6, 50 + sy_off), 90, 270, fill=(255, 245, 230, 220), width=4)
            elif has("rocket"):
                dr.polygon([(cx, 20 + dy), (106, 68 + dy), (98, 112 + dy), (62, 112 + dy), (54, 68 + dy)], fill=(235, 240, 250, 255), outline=(53, 220, 255, 255), width=4)
                dr.ellipse((68, 54 + dy, 92, 78 + dy), fill=(53, 220, 255, 255))
                dr.polygon([(68, 114 + dy), (80, 142 + dy + int(6 * math.sin(ph * 2))), (92, 114 + dy)], fill=(255, 165, 40, 255))
            else:
                # Expressive animated face / emblem fallback tailored to mood/utility
                face_col = (53, 220, 255, 255)
                if has("angry") or has("sus"):
                    face_col = (255, 80, 95, 255)
                elif has("money") or has("cool"):
                    face_col = (0, 245, 160, 255)
                elif has("ghost") or has("mind") or has("confused"):
                    face_col = (195, 125, 255, 255)
                dr.rounded_rectangle((28, 34 + dy, 132, 126 + dy), radius=30, fill=face_col, outline=(255, 255, 255, 255), width=4)
                dr.ellipse((48, 62 + dy, 68, 84 + dy), fill=(15, 20, 35, 255))
                dr.ellipse((92, 62 + dy, 112, 84 + dy), fill=(15, 20, 35, 255))
                dr.arc((60, 82 + dy, 100, 108 + dy), 15, 165, fill=(15, 20, 35, 255), width=5)

        # Each named motif has a deterministic accent palette, including related
        # star/heart/fire variants. This avoids byte-identical library aliases.
        tint = [(0, 0, 0), (8, -10, 4), (-10, 8, 10), (12, 2, -12)][rng_seed % 4]
        pixels = np.asarray(im).copy()
        rgb = pixels[..., :3].astype(np.int16)
        lit = rgb.max(axis=2) > 25
        rgb[lit] = np.clip(rgb[lit] + tint, 0, 255)
        pixels[..., :3] = rgb.astype(np.uint8)
        frames.append(Image.fromarray(pixels))
    return frames


def _atomic_write_bytes(dst: Path, payload: bytes) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_name(f".{dst.stem}.tmp{dst.suffix}")
    try:
        tmp.write_bytes(payload)
        os.replace(tmp, dst)
    finally:
        if tmp.exists():
            tmp.unlink(missing_ok=True)


def generate_media_library(
    out_dir: Path,
    categories: list[str] | None = None,
    force: bool = False,
    max_workers: int = 6,
) -> dict[str, Any]:
    """Generates curated multi-style sprites, circular wallpapers, eye overlays, and 108 bilingual GIFs."""
    selected = set(categories or ["sprites", "wallpapers", "eyes", "gifs"])
    if "all" in selected:
        selected = {"sprites", "wallpapers", "eyes", "gifs"}

    counts: dict[str, int] = {"sprites": 0, "wallpapers": 0, "eyes_static": 0, "eyes_gif": 0, "gifs": 0}
    futures = []

    with tempfile.TemporaryDirectory(prefix="deskbot_media_gen_") as tmp_root_str:
        tmp_root = Path(tmp_root_str)

        def _make_sprite(style: str, motif: str) -> str:
            dst = out_dir / "media" / "sprites" / style / f"{motif}.bin"
            if not force and dst.is_file() and dst.stat().st_size > 12:
                return "sprites"
            img = _draw_motif_canvas(motif, style)
            payload = encode_lvgl9_bin(img, with_alpha=True)
            decode_lvgl9_bin_header(payload)
            _atomic_write_bytes(dst, payload)
            return "sprites"

        def _make_wallpaper(name: str) -> str:
            dst = out_dir / "media" / "wallpapers" / f"{name}.bin"
            if not force and dst.is_file() and dst.stat().st_size > 12:
                return "wallpapers"
            img = _render_wallpaper(name)
            payload = encode_lvgl9_bin(img, with_alpha=False)
            decode_lvgl9_bin_header(payload)
            _atomic_write_bytes(dst, payload)
            return "wallpapers"

        def _make_eye_static(name: str) -> str:
            dst = out_dir / "media" / "eyes" / "overlays" / f"{name}.bin"
            if not force and dst.is_file() and dst.stat().st_size > 12:
                return "eyes_static"
            img = _render_eye_overlay_static(name)
            payload = encode_lvgl9_bin(img, with_alpha=True)
            decode_lvgl9_bin_header(payload)
            _atomic_write_bytes(dst, payload)
            return "eyes_static"

        def _make_eye_gif(name: str) -> str:
            dst = out_dir / "media" / "eyes" / "overlays" / f"{name}.gif"
            if not force and dst.is_file() and dst.stat().st_size > 64:
                return "eyes_gif"
            frames = _render_eye_overlay_gif_frames(name)
            raw_gif = tmp_root / f"eye_{name}.gif"
            frames[0].save(raw_gif, save_all=True, append_images=frames[1:], duration=85, loop=0, disposal=2)
            normalize_gif(raw_gif, dst, preset="eye_overlay", max_frames=16)
            return "eyes_gif"

        def _make_gif(cat: str, name: str) -> str:
            dst = out_dir / "media" / "gifs" / cat / f"{name}.gif"
            if not force and dst.is_file() and dst.stat().st_size > 64:
                return "gifs"
            frames = _render_gif_frames(cat, name)
            raw_gif = tmp_root / f"{cat}_{name}.gif"
            frames[0].save(raw_gif, save_all=True, append_images=frames[1:], duration=90, loop=0, disposal=2)
            normalize_gif(raw_gif, dst, preset=cat, max_frames=16)
            return "gifs"

        with ThreadPoolExecutor(max_workers=max_workers) as pool:
            if "sprites" in selected:
                for st in SPRITE_STYLES:
                    for mt in SPRITE_MOTIFS:
                        futures.append(pool.submit(_make_sprite, st, mt))
            if "wallpapers" in selected:
                for wp in WALLPAPER_NAMES:
                    futures.append(pool.submit(_make_wallpaper, wp))
            if "eyes" in selected:
                for ov in EYE_OVERLAY_STATIC:
                    futures.append(pool.submit(_make_eye_static, ov))
                for og in EYE_OVERLAY_GIFS:
                    futures.append(pool.submit(_make_eye_gif, og))
            if "gifs" in selected:
                for cat, items in GIF_SPECS.items():
                    for gname in items:
                        futures.append(pool.submit(_make_gif, cat, gname))

            for fut in as_completed(futures):
                kind = fut.result()
                counts[kind] += 1

    if "gifs" in selected:
        overrides: dict[str, str] = {}
        for cat, items in GIF_SPECS.items():
            for gname, tags in items.items():
                overrides[f"gifs/{cat}/{gname}.gif"] = tags
        ov_path = out_dir / "media" / "gifs" / "gif_tags_override.json"
        ov_path.parent.mkdir(parents=True, exist_ok=True)
        ov_path.write_text(json.dumps(overrides, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    return {
        "total_visual_assets": sum(counts.values()),
        "breakdown": counts,
    }
