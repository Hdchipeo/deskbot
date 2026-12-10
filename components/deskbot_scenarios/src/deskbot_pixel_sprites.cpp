#include "deskbot_pixel_sprites.h"

namespace deskbot {

namespace {

inline lv_color32_t MakeColor32(uint32_t hex, uint8_t alpha = 255) {
    lv_color32_t c{};
    c.red = static_cast<uint8_t>((hex >> 16) & 0xFFU);
    c.green = static_cast<uint8_t>((hex >> 8) & 0xFFU);
    c.blue = static_cast<uint8_t>(hex & 0xFFU);
    c.alpha = alpha;
    return c;
}

inline lv_color32_t LookupToken(char ch, uint32_t primary_hex, uint32_t accent_hex) {
    switch (ch) {
        case '.': return MakeColor32(0x000000U, 0);
        case 'P': return MakeColor32(primary_hex);
        case 'A': return MakeColor32(accent_hex);
        case 'W': return MakeColor32(0xFFFFFFU);
        case 'K': return MakeColor32(0x141A26U);
        case 'R': return MakeColor32(0xFF4757U);
        case 'G': return MakeColor32(0x2EE89AU);
        case 'Y': return MakeColor32(0xFFE66DU);
        case 'B': return MakeColor32(0x4CF2FFU);
        case 'D': return MakeColor32(0x3B7DFFU);
        case 'O': return MakeColor32(0xFF9F1CU);
        case 'M': return MakeColor32(0xFF6BB5U);
        case 'N': return MakeColor32(0x9C6644U);
        case 'S': return MakeColor32(0xFFE0BDU); // Warm peach skin
        default:  return MakeColor32(0x000000U, 0);
    }
}

struct SpriteFrames {
    const char* f0[16];
    const char* f1[16];
};

static constexpr SpriteFrames kSantaFrames = {
    {
        "......RRRR......",
        ".....RRRRRR.....",
        "....RRRRRRRR....",
        "....RRRRRRRRWW..",
        "...WWWWWWWWWWW..",
        "...WKKKKKKKKKW..",
        "...WKSSSSSSSKW..",
        "...WKSKSSKSKW...",
        "...WWSSSSSSWW...",
        "..WWWWWWWWWWWW..",
        "..WWWWWWWWWWWW..",
        "...WWWWWWWWWW...",
        "...RRRRRRRRRR...",
        "..RRRRYYYYRRRR..",
        "...RR..RR..RR...",
        "...KK..KK..KK..."
    },
    {
        "......RRRR......",
        ".....RRRRRR.....",
        "....RRRRRRRR....",
        "...WWRRRRRRRR...",
        "...WWWWWWWWWWW..",
        "...WKKKKKKKKKW..",
        "...WKSSSSSSSKW..",
        "...WKSKSSKSKW...",
        "...WWSSSSSSWW...",
        "..WWWWWWWWWWWW..",
        "..WWWWWWWWWWWW..",
        "...WWWWWWWWWW...",
        "..WRRRRRRRRRRW..",
        "..RRRRYYYYRRRR..",
        "..RR...RR...RR..",
        "..KK...KK...KK.."
    }
};

static constexpr SpriteFrames kCatFrames = {
    {
        "................",
        "..PP........PP..",
        "..PAP......PAP..",
        "..PPPPPPPPPPPP..",
        "..PPKPPPPPPKPP..",
        "..PPPPMPPPPPPP..",
        "...PPPPPPPPPP...",
        "....PPPPPPPP....",
        "..PPPPPPPPPPPP..",
        ".APPPPPPPPPPPPA.",
        ".APPPPPPPPPPPP..",
        "..PPPPPPPPPPPP..",
        "..PPP.PPPP.PPP..",
        "..PP..PP.P..PP..",
        "..AA..AA.A..AA..",
        "................"
    },
    {
        "................",
        "..PP........PP..",
        "..PAP......PAP..",
        "..PPPPPPPPPPPP..",
        "..PPKPPPPPPKPP..",
        "..PPPPMPPPPPPP..",
        "...PPPPPPPPPP...",
        "....PPPPPPPP....",
        "..PPPPPPPPPPPP..",
        "...PPPPPPPPPPPA.",
        "...PPPPPPPPPPPA.",
        "..PPPPPPPPPPPP..",
        "...PPP.PP.PPP...",
        "...PP..PP..PP...",
        "...AA..AA..AA...",
        "................"
    }
};

static constexpr SpriteFrames kDogFrames = {
    {
        "................",
        ".NN..........NN.",
        "NNNN........NNNN",
        "NNPPPPPPPPPPPPNN",
        "NNPPKPPPPPPKPPNN",
        ".NPPPPPKKPPPPPN.",
        "..PPPPPMMPPPPP..",
        "...PPPPPPPPPP...",
        "...RRRRRRRRRR...",
        "..PPPPPPPPPPPP..",
        ".APPPPPPPPPPPP..",
        ".APPPPPPPPPPPP..",
        "..PPP.PPPP.PPP..",
        "..PP..PPPP..PP..",
        "..WW..WW.W..WW..",
        "................"
    },
    {
        "................",
        ".NN..........NN.",
        "NNNN..YYYY..NNNN",
        "NNPPPPPPPPPPPPNN",
        "NNPPKPPPPPPKPPNN",
        ".NPPPPPKKPPPPPN.",
        "..PPPPPMMPPPPP..",
        "...PPPPPPPPPP...",
        "...RRRRRRRRRR...",
        "..PPPPPPPPPPPP..",
        "..PPPPPPPPPPPPA.",
        "..PPPPPPPPPPPPA.",
        "...PPP.PP.PPP...",
        "...PP..PP..PP...",
        "...WW..WW..WW...",
        "................"
    }
};

static constexpr SpriteFrames kButterflyFrames = {
    {
        "....K......K....",
        ".....K....K.....",
        ".PPPP.K..K.PPPP.",
        "PPPPPP.KK.PPPPPP",
        "PPWWPPKKKKPPWWPP",
        "PPPPPPKKKKPPPPPP",
        ".PPPP.KKKK.PPPP.",
        "..AA..KKKK..AA..",
        ".AAAA.KKKK.AAAA.",
        "AAYYAAKKKKAAYYAA",
        ".AAAA..KK..AAAA.",
        "..AA...KK...AA..",
        ".......KK.......",
        "................",
        "................",
        "................"
    },
    {
        ".....K....K.....",
        "......K..K......",
        "...PPP.KK.PPP...",
        "..PPPPKKKKPPPP..",
        "..PWWPKKKKPWWP..",
        "..PPPPKKKKPPPP..",
        "...PPP.KK.PPP...",
        "...AAA.KK.AAA...",
        "..AAAYKKKKYAAA..",
        "...AAA.KK.AAA...",
        ".......KK.......",
        ".......KK.......",
        "................",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kGhostFrames = {
    {
        ".....PPPPPP.....",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        ".PPPPPPPPPPPPPP.",
        ".PPPWWPPPPWWPPP.",
        ".PPPKWPPPPKWPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPMMPPPPPPMMPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPP.PPPPPP.PPP.",
        ".PP...PPPP...PP.",
        "......PPPP......",
        "................"
    },
    {
        "................",
        ".....PPPPPP.....",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        ".PPPPPPPPPPPPPP.",
        ".PPPWWPPPPWWPPP.",
        ".PPPKWPPPPKWPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPMMPPPPPPMMPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPP.PPPP.PPPP.",
        "..PP..PPPP..PP..",
        "......PPPP......",
        "................"
    }
};

static constexpr SpriteFrames kCoffeeFrames = {
    {
        ".....W....W.....",
        "....W....W......",
        ".....W....W.....",
        "................",
        "..PPPPPPPPPP....",
        "..PWWWWWWWWPAA..",
        "..PNNNNNNNNP..A.",
        "..PNNNNNNNNP..A.",
        "..PPPPPPPPPPAA..",
        "..PPPPPPPPPP....",
        "...PPPPPPPP.....",
        "....PPPPPP......",
        ".AAAAAAAAAAAA...",
        "..AAAAAAAAAA....",
        "................",
        "................"
    },
    {
        "....W....W......",
        ".....W....W.....",
        "....W....W......",
        "................",
        "..PPPPPPPPPP....",
        "..PWWWWWWWWPAA..",
        "..PNNNNNNNNP..A.",
        "..PNNNNNNNNP..A.",
        "..PPPPPPPPPPAA..",
        "..PPPPPPPPPP....",
        "...PPPPPPPP.....",
        "....PPPPPP......",
        ".AAAAAAAAAAAA...",
        "..AAAAAAAAAA....",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kRamenFrames = {
    {
        "......NNNNNNNN..",
        "....NNNNNNNN....",
        "...WW......W....",
        "....WW....W.....",
        "..YYYYYYYYYYYY..",
        ".YYYYRRWWGGYYYY.",
        ".PPPPPPPPPPPPPP.",
        ".PAAAAAAAAAAAAAP",
        ".PPPPPPPPPPPPPP.",
        "..PPPPPPPPPPPP..",
        "...PPPPPPPPPP...",
        "....PPPPPPPP....",
        ".....AAAAAA.....",
        "................",
        "................",
        "................"
    },
    {
        ".....NNNNNNNN...",
        "...NNNNNNNN.....",
        "....WW....W.....",
        "...WW......W....",
        "..YYYYYYYYYYYY..",
        ".YYYYRRWWGGYYYY.",
        ".PPPPPPPPPPPPPP.",
        ".PAAAAAAAAAAAAAP",
        ".PPPPPPPPPPPPPP.",
        "..PPPPPPPPPPPP..",
        "...PPPPPPPPPP...",
        "....PPPPPPPP....",
        ".....AAAAAA.....",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kMusicNoteFrames = {
    {
        ".......AAAAAAAA.",
        "......AAAAAAAAA.",
        "......AAA...AAA.",
        "......PPP...PPP.",
        "......PPP...PPP.",
        "......PPP...PPP.",
        "......PPP...PPP.",
        "......PPP...PPP.",
        "....PPPPP.PPPPP.",
        "...PPPPPP.PPPPP.",
        "...PPWPPP.PWPPP.",
        "...PPPPPP.PPPPP.",
        "....PPPP...PPPP.",
        "................",
        "................",
        "................"
    },
    {
        "................",
        "......AAAAAAAAA.",
        ".....AAAAAAAAAA.",
        ".....AAA....AAA.",
        ".....PPP....PPP.",
        ".....PPP....PPP.",
        ".....PPP....PPP.",
        ".....PPP....PPP.",
        "...PPPPP..PPPPP.",
        "..PPPPPP..PPPPP.",
        "..PPWPPP..PWPPP.",
        "..PPPPPP..PPPPP.",
        "...PPPP....PPPP.",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kMagnifierFrames = {
    {
        "....PPPPPP......",
        "..PPPPPPPPPP....",
        ".PPPWWBBBBPPP...",
        ".PPWBBBBBBBBPP..",
        "PPPBBBBBBBBBBPP.",
        "PPBBBBBBBBBBBPP.",
        "PPBBBBBBBBBBBPP.",
        "PPPBBBBBBBBBBPP.",
        ".PPBBBBBBBBBPP..",
        ".PPPBBBBBBBPPP..",
        "..PPPPPPPPPPP...",
        "....PPPPPP.AAA..",
        "............AAA.",
        ".............AAA",
        "..............AA",
        "................"
    },
    {
        "....PPPPPP......",
        "..PPPPPPPPPP....",
        ".PPPBBBBWWPPP...",
        ".PPBBBBBBBBWPP..",
        "PPPBBBBBBBBBBPP.",
        "PPBBBBBBBBBBBPP.",
        "PPBBBBBBBBBBBPP.",
        "PPPBBBBBBBBBBPP.",
        ".PPBBBBBBBBBPP..",
        ".PPPBBBBBBBPPP..",
        "..PPPPPPPPPPP...",
        "....PPPPPP.AAA..",
        "............AAA.",
        ".............AAA",
        "..............AA",
        "................"
    }
};

static constexpr SpriteFrames kLaptopFrames = {
    {
        "................",
        "..PPPPPPPPPPPP..",
        ".PPKKKKKKKKKKPP.",
        ".PPKAAWWWWWWKPP.",
        ".PPKBBBBBBBBKPP.",
        ".PPKGGWWWWWWKPP.",
        ".PPKYYYYYYYYKPP.",
        ".PPKKKKKKKKKKPP.",
        "..PPPPPPPPPPPP..",
        ".PPPPPPPPPPPPPP.",
        "PPPPWWWWWWWWPPPP",
        "PPPPPPPPPPPPPPPP",
        "................",
        "................",
        "................",
        "................"
    },
    {
        "................",
        "..PPPPPPPPPPPP..",
        ".PPKKKKKKKKKKPP.",
        ".PPKBBBBBBBBKPP.",
        ".PPKAAWWWWWWKPP.",
        ".PPKYYYYYYYYKPP.",
        ".PPKGGWWWWWWKPP.",
        ".PPKKKKKKKKKKPP.",
        "..PPPPPPPPPPPP..",
        ".PPPPPPPPPPPPPP.",
        "PPPPWWWWWWWWPPPP",
        "PPPPPPPPPPPPPPPP",
        "................",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kSunFrames = {
    {
        ".......AA.......",
        "..A....AA....A..",
        "...A.PPPPPP.A...",
        "....PPPPPPPP....",
        "..AAPPPYYPPPAA..",
        "..AAPYYYYYYPAA..",
        "AA.PPYYYYYYPP.AA",
        "AA.PPYYYYYYPP.AA",
        "..AAPYYYYYYPAA..",
        "..AAPPPYYPPPAA..",
        "....PPPPPPPP....",
        "...A.PPPPPP.A...",
        "..A....AA....A..",
        ".......AA.......",
        "................",
        "................"
    },
    {
        "....A......A....",
        ".......AA.......",
        ".A...PPPPPP...A.",
        "...APPPPPPPPA...",
        "...PPPPYYPPPP...",
        "..PPPYYYYYYPPP..",
        "..PPPYYYYYYPPP..",
        "..PPPYYYYYYPPP..",
        "..PPPYYYYYYPPP..",
        "...PPPPYYPPPP...",
        "...APPPPPPPPA...",
        ".A...PPPPPP...A.",
        ".......AA.......",
        "....A......A....",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kRainCloudFrames = {
    {
        ".....PPPPPP.....",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        ".PPPPPPPPPPPPPP.",
        "PPPPPPPPPPPPPPPP",
        "PPPPPPPPPPPPPPPP",
        ".PPPPPPPPPPPPPP.",
        "................",
        "..AA...AA...AA..",
        ".AA...AA...AA...",
        "................",
        "....AA...AA.....",
        "...AA...AA......",
        "................",
        "................",
        "................"
    },
    {
        ".....PPPPPP.....",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        ".PPPPPPPPPPPPPP.",
        "PPPPPPPPPPPPPPPP",
        "PPPPPPPPPPPPPPPP",
        ".PPPPPPPPPPPPPP.",
        "................",
        "...AA...AA...AA.",
        "..AA...AA...AA..",
        "................",
        "..AA...AA...AA..",
        ".AA...AA...AA...",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kCakeFrames = {
    {
        ".......OO.......",
        "......OYYO......",
        ".......YY.......",
        ".......WW.......",
        ".......WW.......",
        "....AAAAAAAA....",
        "...AAWWAAWWAA...",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        "..PPPMMMMMMPPP..",
        "..PPPPPPPPPPPP..",
        "..YYYYYYYYYYYY..",
        "..PPPPPPPPPPPP..",
        "..WWWWWWWWWWWW..",
        "................",
        "................"
    },
    {
        "......OO........",
        "......OYYO......",
        ".......YO.......",
        ".......WW.......",
        ".......WW.......",
        "....AAAAAAAA....",
        "...AAWWAAWWAA...",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        "..PPPMMMMMMPPP..",
        "..PPPPPPPPPPPP..",
        "..YYYYYYYYYYYY..",
        "..PPPPPPPPPPPP..",
        "..WWWWWWWWWWWW..",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kGamePadFrames = {
    {
        "................",
        "................",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        ".PPPWWPPPPYYPPP.",
        ".PPWWWWPPBBPPGG.",
        ".PPPWWPPPPYYPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPP......PPPP.",
        ".PPP........PPP.",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................"
    },
    {
        "................",
        "....AA....AA....",
        "...PPPPPPPPPP...",
        "..PPPPPPPPPPPP..",
        ".PPPWWPPPPYYPPP.",
        ".PPWWWWPPBBPPRR.",
        ".PPPWWPPPPYYPPP.",
        ".PPPPPPPPPPPPPP.",
        ".PPPP......PPPP.",
        ".PPP........PPP.",
        "................",
        "................",
        "................",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kFishFrames = {
    {
        "................",
        "..........BB....",
        "......PPPP......",
        "....PPPPPPPP....",
        "..PPPPPPPPPPPA..",
        ".PPPKWPPPPPPAAA.",
        "PPPPPPPPPPPPAAAA",
        ".PPPPPPPPPPPAAA.",
        "..PPPPPPPPPPPA..",
        "....PPPPPPPP....",
        "......PPPP......",
        "................",
        "................",
        "................",
        "................",
        "................"
    },
    {
        ".........BB.....",
        "................",
        "......PPPP......",
        "....PPPPPPPP....",
        "..PPPPPPPPPPPA..",
        ".PPPKWPPPPPPAA..",
        "PPPPPPPPPPPPAAA.",
        ".PPPPPPPPPPPAA..",
        "..PPPPPPPPPPPA..",
        "....PPPPPPPP....",
        "......PPPP......",
        "................",
        "................",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kHeartFrames = {
    {
        "................",
        "..PPPP....PPPP..",
        ".PPPPPP..PPPPPP.",
        "PPWWPPPPPPPPPPPP",
        "PPWPPPPPPPPPPPPP",
        "PPPPPPPPPPPPPPPP",
        "PPPPPPPPPPPPPPPP",
        ".PPPPPPPPPPPPPP.",
        "..PPPPPPPPPPPP..",
        "...PPPPPPPPPP...",
        "....PPPPPPPP....",
        ".....PPPPPP.....",
        "......PPPP......",
        ".......PP.......",
        "................",
        "................"
    },
    {
        "................",
        "................",
        "...PPP....PPP...",
        "..PPWPP..PPPPP..",
        "..PPPPPPPPPPPP..",
        "..PPPPPPPPPPPP..",
        "...PPPPPPPPPP...",
        "....PPPPPPPP....",
        ".....PPPPPP.....",
        "......PPPP......",
        ".......PP.......",
        "................",
        "................",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kVinylFrames = {
    {
        "................",
        "....KKKKKKKK....",
        "..KKPPPPPPPPKK..",
        ".KPPWWPPPPPPPPK.",
        ".KPWPPPKKKKPPPK.",
        "KPPWPPKAAAAKPPPK",
        "KPPPPKAAWWAAKPPK",
        "KPPPPKAAKKAAKPPK",
        "KPPPPKAAWWAAKPPK",
        "KPPPKAAKAAKPPWPK",
        ".KPPPKKKKKPPWPK.",
        ".KPPPPPPPPWWPPK.",
        "..KKPPPPPPPPKK..",
        "....KKKKKKKK....",
        "................",
        "................"
    },
    {
        "................",
        "....KKKKKKKK....",
        "..KKPPPPPPPPKK..",
        ".KPPPPPPPPWWPPK.",
        ".KPPPKKKKKPPWPK.",
        "KPPPKAAKAAKPPWPK",
        "KPPPPKAAWWAAKPPK",
        "KPPPPKAAKKAAKPPK",
        "KPPPPKAAWWAAKPPK",
        "KPPWPPKAAAAKPPPK",
        ".KPWPPPKKKKPPPK.",
        ".KPPWWPPPPPPPPK.",
        "..KKPPPPPPPPKK..",
        "....KKKKKKKK....",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kBoomboxFrames = {
    {
        "................",
        "....KKKKKKKK....",
        "...KPPPPPPPPK...",
        "...K........K...",
        ".KKKKKKKKKKKKKK.",
        ".KPPPPWWWWPPPPK.",
        ".KPKKPPPPPPKKPK.",
        ".KPAAKPPPPKAAPK.",
        ".KPAAKPWWPKAAPK.",
        ".KPKKPPPPPPKKPK.",
        ".KPPPPPPPPPPPPK.",
        ".KPKPKPKPKPKPKK.",
        ".KKKKKKKKKKKKKK.",
        "................",
        "................",
        "................"
    },
    {
        "................",
        "...KKKKKKKKKK...",
        "..KPPPPPPPPPPK..",
        "..K..........K..",
        ".KKKKKKKKKKKKKK.",
        ".KPPPPYYYYPPPPK.",
        ".KPKAKPPPPKAKPK.",
        ".KPAWAKPPKAWAPK.",
        ".KPAWAKWWKAWAPK.",
        ".KPKAKPPPPKAKPK.",
        ".KPPPPPPPPPPPPK.",
        ".KPKPKPKPKPKPKK.",
        ".KKKKKKKKKKKKKK.",
        "................",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kGuitarFrames = {
    {
        "............PP..",
        "...........PWP..",
        "..........PWP...",
        ".........PWP....",
        "........PWP.....",
        ".......PWP......",
        "....PPPAP.......",
        "...PPPPPP.......",
        "..PPWWPPPP......",
        "..PPWWPPPAP.....",
        "..PPPPPPPPPP....",
        "...PPPPAAAPP....",
        "...PPPPAAAPP....",
        "....PPPPPPP.....",
        ".....PPPPP......",
        "................"
    },
    {
        "............AA..",
        "...........AWP..",
        "..........AWP...",
        ".........AWP....",
        "........AWP.....",
        ".......AWP......",
        "....PPPAP.......",
        "...PAAAPP.......",
        "..PAWWAAAP......",
        "..PAAWAAAPP.....",
        "..PPPPPPPPPP....",
        "...PPPPWWPPP....",
        "...PPPPWWPPP....",
        "....PPPPPPP.....",
        ".....PPPPP......",
        "................"
    }
};

static constexpr SpriteFrames kDiscoBallFrames = {
    {
        ".......WW.......",
        ".......WW.......",
        "....KKPPPPKK....",
        "..KKPWPPPPWPKK..",
        ".KPWPAPPPPAPWPK.",
        ".KPPPPWWWWPPPPK.",
        "KPAPPPWWWWPPPAPK",
        "KPPWWPPPPPPWWPPK",
        "KPAPPPWWWWPPPAPK",
        ".KPPPPWWWWPPPPK.",
        ".KPWPAPPPPAPWPK.",
        "..KKPWPPPPWPKK..",
        "....KKPPPPKK....",
        "..W..........W..",
        "................",
        "................"
    },
    {
        ".......YY.......",
        ".......YY.......",
        "....KKAAAAKK....",
        "..KKAWAAAAWAKK..",
        ".KAWAPAAAAAPAWAK",
        ".KAAAAYYYYAAAAK.",
        "KAPAAAYYYYAAAPAK",
        "KAAYYAAAAAAYYAAK",
        "KAPAAAYYYYAAAPAK",
        ".KAAAAYYYYAAAAK.",
        ".KAWAPAAAAAPAWAK",
        "..KKAWAAAAWAKK..",
        "....KKAAAAKK....",
        ".Y............Y.",
        "................",
        "................"
    }
};

static constexpr SpriteFrames kDjDeckFrames = {
    {
        "................",
        "................",
        ".KKKKKKKKKKKKKK.",
        ".KPPPPPKKPPPPPK.",
        ".KPWWPKKKKPWWPK.",
        ".KPWPKKAAKKPWPK.",
        ".KPPPPKKKKPPPPK.",
        ".KPPPPPPPPPPPPK.",
        ".KPPAAKWWKAAKPK.",
        ".KPPAAKPPKAAKPK.",
        ".KPPPPKPPKPPPPK.",
        ".KKKKKKKKKKKKKK.",
        "................",
        "................",
        "................",
        "................"
    },
    {
        "................",
        "................",
        ".KKKKKKKKKKKKKK.",
        ".KPPPPPKKPPPPPK.",
        ".KPAAKPWWPKAAPK.",
        ".KPAPKKYYKKPAPK.",
        ".KPPPPKKKKPPPPK.",
        ".KPPPPPPPPPPPPK.",
        ".KPPWWKAAKWWKPK.",
        ".KPPWWKPPKWWKPK.",
        ".KPPPPKPPKPPPPK.",
        ".KKKKKKKKKKKKKK.",
        "................",
        "................",
        "................",
        "................"
    }
};

const SpriteFrames* LookupFrames(PixelSpriteId id) {
    switch (id) {
        case PixelSpriteId::kSanta:      return &kSantaFrames;
        case PixelSpriteId::kCat:        return &kCatFrames;
        case PixelSpriteId::kDog:        return &kDogFrames;
        case PixelSpriteId::kButterfly:  return &kButterflyFrames;
        case PixelSpriteId::kGhost:      return &kGhostFrames;
        case PixelSpriteId::kCoffee:     return &kCoffeeFrames;
        case PixelSpriteId::kRamen:      return &kRamenFrames;
        case PixelSpriteId::kMusicNote:  return &kMusicNoteFrames;
        case PixelSpriteId::kMagnifier:  return &kMagnifierFrames;
        case PixelSpriteId::kLaptop:     return &kLaptopFrames;
        case PixelSpriteId::kSun:        return &kSunFrames;
        case PixelSpriteId::kRainCloud:  return &kRainCloudFrames;
        case PixelSpriteId::kCake:       return &kCakeFrames;
        case PixelSpriteId::kGamePad:    return &kGamePadFrames;
        case PixelSpriteId::kFish:       return &kFishFrames;
        case PixelSpriteId::kHeart:      return &kHeartFrames;
        case PixelSpriteId::kVinyl:      return &kVinylFrames;
        case PixelSpriteId::kBoombox:    return &kBoomboxFrames;
        case PixelSpriteId::kGuitar:     return &kGuitarFrames;
        case PixelSpriteId::kDiscoBall:  return &kDiscoBallFrames;
        case PixelSpriteId::kDjDeck:     return &kDjDeckFrames;
        case PixelSpriteId::kNone:
        case PixelSpriteId::kCount:
        default:
            return nullptr;
    }
}

} // namespace

void DecodePixelSprite(PixelSpriteId id,
                       uint8_t frame_idx,
                       uint32_t primary_hex,
                       uint32_t accent_hex,
                       lv_color32_t out_pixels[256]) {
    if (out_pixels == nullptr) {
        return;
    }
    const SpriteFrames* sf = LookupFrames(id);
    if (sf == nullptr) {
        for (size_t i = 0; i < 256; ++i) {
            out_pixels[i] = MakeColor32(0x000000U, 0);
        }
        return;
    }

    const char* const* rows = ((frame_idx & 1U) == 0U) ? sf->f0 : sf->f1;
    for (size_t y = 0; y < 16; ++y) {
        const char* row = rows[y];
        for (size_t x = 0; x < 16; ++x) {
            const char ch = (row != nullptr && row[x] != '\0') ? row[x] : '.';
            out_pixels[y * 16 + x] = LookupToken(ch, primary_hex, accent_hex);
        }
    }
}

void DecodePixelSpriteRgb565A8(PixelSpriteId id,
                               uint8_t frame_idx,
                               uint32_t primary_hex,
                               uint32_t accent_hex,
                               uint8_t out_rgb565a8[kPixelSpriteRgb565A8Bytes]) {
    if (out_rgb565a8 == nullptr) {
        return;
    }

    constexpr uint32_t kW = kPixelSpriteScaledSize;
    constexpr uint32_t kAlphaOfs = kW * kW * 2U;
    uint8_t* color_plane = out_rgb565a8;
    uint8_t* alpha_plane = out_rgb565a8 + kAlphaOfs;

    const SpriteFrames* sf = LookupFrames(id);
    if (sf == nullptr) {
        for (uint32_t i = 0; i < kPixelSpriteRgb565A8Bytes; ++i) {
            out_rgb565a8[i] = 0U;
        }
        return;
    }

    const char* const* rows = ((frame_idx & 1U) == 0U) ? sf->f0 : sf->f1;
    for (uint32_t sy = 0; sy < kPixelSpriteSrcSize; ++sy) {
        const char* row = rows[sy];
        for (uint32_t sx = 0; sx < kPixelSpriteSrcSize; ++sx) {
            const char ch = (row != nullptr && row[sx] != '\0') ? row[sx] : '.';
            const lv_color32_t c = LookupToken(ch, primary_hex, accent_hex);
            const uint16_t rgb565 = static_cast<uint16_t>(
                ((static_cast<uint16_t>(c.red) & 0xF8U) << 8) |
                ((static_cast<uint16_t>(c.green) & 0xFCU) << 3) |
                (static_cast<uint16_t>(c.blue) >> 3));
            const uint8_t lo = static_cast<uint8_t>(rgb565 & 0xFFU);
            const uint8_t hi = static_cast<uint8_t>((rgb565 >> 8) & 0xFFU);

            for (uint32_t dy = 0; dy < kPixelSpriteScaleFactor; ++dy) {
                const uint32_t dst_y = sy * kPixelSpriteScaleFactor + dy;
                const uint32_t row_base = dst_y * kW + sx * kPixelSpriteScaleFactor;
                for (uint32_t dx = 0; dx < kPixelSpriteScaleFactor; ++dx) {
                    const uint32_t dst_idx = row_base + dx;
                    color_plane[dst_idx * 2U] = lo;
                    color_plane[dst_idx * 2U + 1U] = hi;
                    alpha_plane[dst_idx] = c.alpha;
                }
            }
        }
    }
}

} // namespace deskbot
