"""Explicit semantic motifs for GIFs that previously shared a generic face.

Names are matched exactly: e.g. `brain` must never select a rain animation.
All geometry is procedural, so assets remain reproducible and editable.
"""
from __future__ import annotations

import math
from PIL import ImageDraw, ImageFont


def draw_named_motif(dr: ImageDraw.ImageDraw, name: str, phase: float, frame: int) -> bool:
    cyan, white, dark = (53, 220, 255, 255), (240, 250, 255, 255), (14, 22, 38, 255)
    pink, gold, green = (255, 100, 160, 255), (255, 215, 65, 255), (45, 235, 155, 255)
    dy = int(5 * math.sin(phase))
    font = ImageFont.load_default(size=28)

    def text(x, y, value, color=white, size=28):
        dr.text((x, y), value, font=font if size == 28 else ImageFont.load_default(size=size), fill=color)

    def face(color=cyan, mouth="smile", shake=0):
        dr.rounded_rectangle((30 + shake, 36 + dy, 130 + shake, 126 + dy), radius=30, fill=color, outline=white, width=3)
        for x in (58, 102):
            dr.ellipse((x - 6 + shake, 65 + dy, x + 6 + shake, 81 + dy), fill=dark)
        if mouth == "open": dr.ellipse((68 + shake, 92 + dy, 92 + shake, 116 + dy), fill=dark)
        elif mouth == "flat": dr.line((64 + shake, 104 + dy, 96 + shake, 104 + dy), fill=dark, width=4)
        elif mouth == "frown": dr.arc((57 + shake, 97 + dy, 103 + shake, 123 + dy), 190, 350, fill=dark, width=4)
        else: dr.arc((57 + shake, 82 + dy, 103 + shake, 113 + dy), 10, 170, fill=dark, width=4)

    if name in {"sus_eyes", "dramatic_zoom", "deal_with_it", "cool_shades_glint"}:
        zoom = 1 + (0.18 * math.sin(phase) if name == "dramatic_zoom" else 0)
        for x in (52, 108):
            w = 22 * zoom
            dr.rounded_rectangle((x - w, 61, x + w, 100), radius=9, fill=white)
            px = x + int(9 * math.sin(phase))
            dr.ellipse((px - 7, 69, px + 7, 94), fill=dark)
        if name in {"deal_with_it", "cool_shades_glint"}:
            y = 60 + (int(12 * (1 + math.sin(phase))) if name == "deal_with_it" else 0)
            dr.rounded_rectangle((24, y, 72, y + 35), radius=7, fill=dark, outline=cyan, width=3)
            dr.rounded_rectangle((88, y, 136, y + 35), radius=7, fill=dark, outline=cyan, width=3)
            dr.line((72, y + 10, 88, y + 10), fill=cyan, width=5)
            if name == "cool_shades_glint": dr.line((100 + dy, y + 5, 110 + dy, y + 28), fill=white, width=3)
        else:
            dr.line((26, 61, 73, 70), fill=pink, width=7)
            dr.line((87, 70, 134, 61), fill=pink, width=7)
    elif name in {"mind_blown", "galaxy_brain"}:
        dr.rounded_rectangle((35, 65, 125, 135), radius=22, fill=cyan, outline=white, width=3)
        for x in (57, 103): dr.ellipse((x - 6, 86, x + 6, 102), fill=dark)
        lift = 15 + int(12 * (1 + math.sin(phase))) if name == "mind_blown" else 14
        for x, y in ((54, 50), (77, 40), (101, 50)):
            dr.ellipse((x - 18, y - lift, x + 18, y + 30 - lift), fill=pink, outline=white, width=2)
        for k in range(8):
            a = phase + k * math.pi / 4
            x, y = 80 + 64 * math.cos(a), 60 + 48 * math.sin(a)
            dr.ellipse((x - 3, y - 3, x + 3, y + 3), fill=gold if name == "galaxy_brain" else white)
    elif name in {"happy_bounce", "laughing_tears", "crying_laugh", "sweating_nervous", "facepalm", "scared_shiver", "shy_blush_wiggle", "crying_waterfall", "angry_steam_puff"}:
        shade = pink if name == "shy_blush_wiggle" else ((255, 100, 70, 255) if name == "angry_steam_puff" else cyan)
        mouth = "frown" if name == "angry_steam_puff" else "flat" if name in {"facepalm", "sweating_nervous"} else "open" if name in {"laughing_tears", "crying_laugh", "scared_shiver", "crying_waterfall"} else "smile"
        face(shade, mouth, int(4 * math.sin(phase * 2)) if name == "scared_shiver" else 0)
        if name in {"laughing_tears", "crying_laugh", "crying_waterfall"}:
            for x in (40, 118):
                length = 40 if name == "crying_waterfall" else 12 + dy
                dr.rounded_rectangle((x, 80 + dy, x + 7, 92 + length), radius=3, fill=(100, 165, 255, 255))
            if name == "crying_laugh": dr.arc((62, 85 + dy, 98, 108 + dy), 0, 180, fill=pink, width=5)
        if name == "facepalm": dr.rounded_rectangle((66 + dy, 45, 94 + dy, 109), radius=12, fill=gold, outline=white, width=2)
        if name == "sweating_nervous": dr.polygon([(124, 26 + dy), (112, 50 + dy), (136, 50 + dy)], fill=(100, 165, 255, 255))
        if name == "shy_blush_wiggle":
            for x in (43, 108): dr.ellipse((x, 88 + dy, x + 16, 97 + dy), fill=(255, 30, 100, 255))
        if name == "angry_steam_puff":
            dr.line((48, 57 + dy, 69, 64 + dy), fill=dark, width=5)
            dr.line((91, 64 + dy, 112, 57 + dy), fill=dark, width=5)
            for x in (24, 130): dr.arc((x - 10, 12 + dy, x + 10, 51 + dy), 80, 280, fill=white, width=5)
    elif name in {"wifi_connecting", "curious_radar"}:
        if name == "wifi_connecting":
            for i in range(3):
                r = 28 + i * 22
                dr.arc((80 - r, 105 - r, 80 + r, 105 + r), 220, 320, fill=cyan if i <= frame % 3 else dark, width=7)
            dr.ellipse((73, 109, 87, 123), fill=white)
        else:
            for r in (22, 42, 62): dr.ellipse((80-r, 80-r, 80+r, 80+r), outline=green, width=2)
            dr.line((80,80,80+60*math.cos(phase),80+60*math.sin(phase)),fill=white,width=4)
    elif name == "battery_charging":
        dr.rounded_rectangle((20, 46, 134, 116), radius=10, outline=white, width=5)
        dr.rectangle((135, 65, 143, 95), fill=white)
        dr.rectangle((30, 56, 31 + int(91 * frame / 11), 106), fill=green)
    elif name in {"clock_countdown", "bored_tick_tock"}:
        dr.ellipse((23, 23, 137, 137), outline=gold if name == "bored_tick_tock" else cyan, width=6)
        dr.line((80, 80, 80 + 42 * math.sin(phase), 80 - 42 * math.cos(phase)), fill=white, width=5)
        dr.line((80, 80, 105, 88), fill=pink, width=5)
        if name == "bored_tick_tock": text(58, 118, "...", gold)
    elif name in {"sleepy_zzz_drift", "yawn_moon", "sleep_mode_shutdown"}:
        if name == "sleep_mode_shutdown":
            dr.arc((30, 30, 130, 130), 305, 595, fill=cyan, width=10)
            dr.line((80, 20 + dy, 80, 82 + dy), fill=white, width=10)
        else:
            dr.ellipse((30, 28, 122, 126), fill=gold)
            dr.ellipse((62, 12, 140, 100), fill=dark)
            text(100, 95 + dy, "Z" if name == "sleepy_zzz_drift" else "O", white, 32)
    elif name == "cloud_sync":
        for x, y, r in ((53, 65, 25), (82, 54, 31), (109, 68, 24)):
            dr.ellipse((x-r, y-r, x+r, y+r), fill=cyan)
        dr.rectangle((45, 65, 119, 92), fill=cyan)
        dr.arc((53, 78+dy, 107, 132+dy), 10, 160, fill=white, width=5)
        dr.polygon([(54,100+dy),(48,119+dy),(68,116+dy)], fill=white)
    elif name == "grumpy_thunder":
        for x, y, r in ((52, 63, 28), (82, 49, 32), (111, 65, 27)):
            dr.ellipse((x-r,y-r,x+r,y+r), fill=(95,110,145,255))
        dr.line((48,57,67,64), fill=white, width=5)
        dr.line((93,64,112,57), fill=white, width=5)
        dr.polygon([(81,82+dy),(62,112+dy),(81,112+dy),(73,144+dy),(105,103+dy),(87,103+dy)], fill=gold)
    elif name == "shocked_pikachu_spark":
        dr.polygon([(36,60),(25,13),(56,48)], fill=gold, outline=dark, width=3)
        dr.polygon([(104,48),(135,13),(124,60)], fill=gold, outline=dark, width=3)
        face(gold, "open")
        for x in (36,110): dr.ellipse((x,88+dy,x+14,102+dy), fill=pink)
    elif name == "chill_coffee_vibe":
        dr.rounded_rectangle((34,64,115,126),radius=12,fill=(166,112,78,255),outline=white,width=4)
        dr.arc((103,72,137,109),270,450,fill=white,width=5)
        dr.arc((56,20+dy,82,55+dy),70,280,fill=cyan,width=4)
        dr.line((19,139,141,139),fill=pink,width=4)
    elif name == "new_year_fireworks":
        for k, (x, y) in enumerate(((44, 52), (114, 65), (78, 110))):
            radius = 6 + (frame * 5 + k * 11) % 32
            color = (gold, pink, cyan)[k]
            for ray in range(12):
                a = ray * math.pi / 6
                dr.line((x + radius * 0.4 * math.cos(a), y + radius * 0.4 * math.sin(a),
                         x + radius * math.cos(a), y + radius * math.sin(a)), fill=color, width=3)
            dr.line((x, y + radius + 3, x, y + radius + 11), fill=white, width=2)
    elif name == "calendar_reminder":
        dr.rounded_rectangle((30, 28, 130, 132), radius=10, fill=white)
        dr.rectangle((30, 28, 130, 58), fill=pink)
        text(60, 73 + dy, "12", dark, 32)
    elif name == "code_compile_terminal":
        dr.rounded_rectangle((16, 31, 144, 128), radius=8, fill=dark, outline=cyan, width=4)
        for i in range(3): dr.ellipse((25+i*14,40,31+i*14,46),fill=pink)
        text(31, 66, ">_" if frame % 4 < 2 else ">", green, 36)
    elif name == "calculator_math":
        dr.rounded_rectangle((39, 18, 121, 143),radius=8,fill=dark,outline=cyan,width=3)
        dr.rectangle((48,29,112,59), fill=white); text(60,32,str(frame),dark,20)
        for y in (72, 94, 116):
            for x in (50, 74, 98): dr.rectangle((x,y,x+12,y+12),fill=gold)
    elif name in {"book_pages_flip", "email_envelope_open"}:
        if name == "book_pages_flip":
            dr.polygon([(20,42),(80,54),(140,42),(140,124),(80,136),(20,124)],fill=white,outline=cyan,width=4)
            dr.line((80,54,80+dy*3,80,80,136),fill=pink,width=4)
            for y in (69,86,103): dr.line((30,y,65,y+5),fill=dark,width=2)
        else:
            dr.rounded_rectangle((20,52,140,126),radius=8,fill=cyan,outline=white,width=3)
            dr.polygon([(20,55),(80,22+dy),(140,55)],fill=white)
            dr.line((20,55,80,99,140,55),fill=dark,width=4)
    elif name == "shield_security_lock":
        dr.polygon([(80,20),(132,38),(122,104),(80,142),(38,104),(28,38)],fill=cyan,outline=white,width=4)
        dr.arc((62,50,98,95),180,360,fill=dark,width=6)
        dr.rounded_rectangle((56,75,104,112),radius=6,fill=gold)
        dr.ellipse((76,86+dy,84,94+dy),fill=dark)
    elif name in {"globe_spinning", "compass_navigation"}:
        dr.ellipse((22,22,138,138),outline=cyan,width=5)
        if name == "globe_spinning":
            width=12+abs(30*math.cos(phase)); dr.ellipse((80-width,24,80+width,136),outline=green,width=4)
            for y in (54,80,106): dr.line((26,y,134,y),fill=green,width=2)
        else:
            a=phase*0.25-1.6
            dr.polygon([(80+52*math.cos(a),80+52*math.sin(a)),(70,85),(90,75)],fill=pink)
            text(70,25,"N",white,18)
    elif name in {"weather_sunny_spin", "summer_beach_sun"}:
        cy=58 if name == "summer_beach_sun" else 80
        for i in range(10):
            a=phase+i*math.pi/5;dr.line((80+39*math.cos(a),cy+39*math.sin(a),80+53*math.cos(a),cy+53*math.sin(a)),fill=gold,width=4)
        dr.ellipse((51,cy-29,109,cy+29),fill=gold)
        if name == "summer_beach_sun":
            dr.rectangle((15,112,145,143),fill=(80,180,255,255));dr.arc((40+dy,100,110+dy,131),0,180,fill=white,width=4)
    elif name == "music_equalizer":
        for i in range(6):
            h=20+int(60*(1+math.sin(phase+i))/2); x=23+i*20
            dr.rounded_rectangle((x,130-h,x+12,130),radius=4,fill=cyan if i%2 else pink)
    elif name in {"confused_question_marks", "thinking_dots"}:
        if name == "confused_question_marks": text(50+dy,35,"?",pink,80)
        else:
            for i in range(3):
                y=80+int(10*math.sin(phase+i*1.5));dr.ellipse((28+i*42,y-9,46+i*42,y+9),fill=cyan)
    elif name == "magnifying_glass_search":
        x=67+dy*2;dr.ellipse((x-36,32,x+36,104),outline=cyan,width=8)
        dr.line((x+25,94,x+57,135),fill=gold,width=10)
    elif name == "sick_thermometer":
        dr.rounded_rectangle((67,21,93,116),radius=13,fill=white)
        dr.ellipse((55,98,105,148),fill=pink,outline=white,width=4)
        dr.rectangle((76,52+dy*3,84,120),fill=pink)
    elif name == "grateful_flower_bloom":
        dr.line((80,75,80,145),fill=green,width=7)
        for k in range(6):
            a=k*math.pi/3+phase*0.1;r=24+dy
            x,y=80+r*math.cos(a),65+r*math.sin(a)
            dr.ellipse((x-19,y-19,x+19,y+19),fill=pink,outline=white,width=2)
        dr.ellipse((66,51,94,79),fill=gold)
    elif name in {"mic_drop", "slow_clap", "angry_table_flip", "yes_thumbs_up", "big_win_gg", "money_rain", "ghost_boo", "error_404_glitch", "chef_kiss"}:
        if name == "mic_drop":
            y=22+int(frame*5);dr.ellipse((63,y,97,y+32),fill=cyan,outline=white,width=3);dr.rectangle((72,y+29,88,y+65),fill=dark,outline=white,width=2)
        elif name == "slow_clap":
            gap=10+abs(dy*3)
            for sign in (-1,1): dr.rounded_rectangle((80+sign*gap-14,47,80+sign*gap+14,120),radius=14,fill=gold,outline=white,width=3)
        elif name == "angry_table_flip":
            y=60+dy;dr.polygon([(23,y+15),(126,y),(137,y+12),(34,y+27)],fill=gold,outline=white,width=3)
            dr.line((40,y+24,48,y+65),fill=white,width=7);dr.line((120,y+11,130,y+45),fill=white,width=7)
            text(43,105,"!!",pink)
        elif name == "yes_thumbs_up":
            dr.polygon([(38,79+dy),(65,79+dy),(82,29+dy),(98,29+dy),(96,75+dy),(127,75+dy),(120,129+dy),(38,129+dy)],fill=green,outline=white,width=4)
        elif name == "big_win_gg":
            dr.polygon([(45,28+dy),(115,28+dy),(106,91),(80,108),(54,91)],fill=gold,outline=white,width=3)
            dr.arc((21,32,65,85),70,280,fill=gold,width=7);dr.arc((95,32,139,85),260,470,fill=gold,width=7)
            dr.rectangle((75,100,85,130),fill=gold);dr.rectangle((52,130,108,140),fill=gold)
        elif name == "money_rain":
            for k in range(5):
                x=17+k*27;y=(frame*9+k*31)%120
                dr.rectangle((x,y,x+28,y+20),fill=green,outline=white,width=2);dr.ellipse((x+10,y+5,x+18,y+15),outline=dark,width=2)
        elif name == "ghost_boo":
            dr.pieslice((35,28+dy,125,117+dy),180,360,fill=white);dr.polygon([(35,70+dy),(125,70+dy),(125,139+dy),(107,124+dy),(89,139+dy),(71,124+dy),(53,139+dy),(35,124+dy)],fill=white)
            for x in (62,98): dr.ellipse((x-5,65+dy,x+5,84+dy),fill=dark)
        elif name == "error_404_glitch":
            dr.rounded_rectangle((16,42,144,120),radius=8,fill=dark,outline=pink,width=3);text(43+dy,62,"404",pink,36)
        elif name == "chef_kiss":
            face(gold);dr.ellipse((88+dy,89,110+dy,111),fill=pink,outline=white,width=3)
        else: return False
    elif name in {"mid_autumn_lantern", "santa_sleigh_snow", "birthday_cake_candles", "graduation_cap_toss", "womens_day_rose", "valentine_heart_arrow"}:
        if name == "mid_autumn_lantern":
            dr.ellipse((38,35+dy,122,119+dy),fill=pink,outline=gold,width=4);dr.line((80,14,80,36+dy),fill=gold,width=3)
            for x in (61,80,99): dr.arc((x-20,36+dy,x+20,118+dy),260,460,fill=gold,width=2)
            dr.line((80,119+dy,80,148+dy),fill=gold,width=5)
        elif name == "santa_sleigh_snow":
            dr.rounded_rectangle((28,76+dy,125,111+dy),radius=10,fill=pink,outline=white,width=3);dr.arc((25,86+dy,142,134+dy),0,170,fill=gold,width=5)
            dr.ellipse((51,42+dy,83,74+dy),fill=white);dr.polygon([(50,49+dy),(80,49+dy),(72,23+dy)],fill=pink)
            for k in range(7): dr.ellipse((k*23,(frame*9+k*17)%150,k*23+3,(frame*9+k*17)%150+3),fill=white)
        elif name == "birthday_cake_candles":
            dr.rounded_rectangle((28,78,132,133),radius=8,fill=pink,outline=white,width=3)
            for x in (51,80,109):
                dr.rectangle((x-3,45,x+3,79),fill=cyan);dr.ellipse((x-5,28+dy,x+5,42+dy),fill=gold)
        elif name == "graduation_cap_toss":
            y=60+dy*3;dr.polygon([(18,y),(80,y-26),(142,y),(80,y+26)],fill=cyan,outline=white,width=3)
            dr.arc((42,y-3,118,y+59),0,180,fill=cyan,width=10);dr.line((129,y+2,129,y+64),fill=gold,width=4)
        elif name == "womens_day_rose":
            dr.line((80,70,80,145),fill=green,width=6);dr.ellipse((45,34+dy,115,100+dy),fill=pink,outline=white,width=3)
            dr.arc((61,48+dy,101,87+dy),20,290,fill=white,width=3)
        else:
            dr.polygon([(80,57),(57,33),(31,45),(29,75),(80,124),(131,75),(129,45),(103,33)],fill=pink)
            dr.line((20,132-dy,137,22-dy),fill=gold,width=5);dr.polygon([(137,22-dy),(121,27-dy),(134,42-dy)],fill=gold)
    else:
        return False
    return True
