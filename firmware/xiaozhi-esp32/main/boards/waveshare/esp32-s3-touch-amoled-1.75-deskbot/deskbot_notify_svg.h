#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <lvgl.h>

namespace deskbot_fw {

enum class NotifySvgId : uint8_t {
    kGeneric = 0,
    kFacebook,
    kMessenger,
    kZalo,
    kTelegram,
    kInstagram,
    kTikTok,
    kGmail,
    kSms,
    kPhone,
    kCalendar,
    kMusic,
    kSpotify,
    kSoundCloud,
    kYouTubeMusic,
    kYouTube,
    kShopee,
    kLazada,
    kOutlook,
    kBambuHandy,
    kGitHub,
    kGemini,
    kChatGPT,
    kGrab,
    kTechcombank,
    kTeams,
    kMoMo,
    kCount
};

struct NotifyVecPt {
    int8_t x; // Normalized -100..100
    int8_t y; // Normalized -100..100
};

struct NotifyVecPath {
    const NotifyVecPt* pts;
    uint8_t count;
    uint8_t width_scale; // Base stroke width in px at r=24 (scaled dynamically)
    uint32_t stroke_rgb = 0U; // Optional per-path brand color; zero uses the caller color.
};

struct NotifyVecIcon {
    const NotifyVecPath* paths;
    uint8_t count;
    uint32_t accent_rgb;
    const char* label;
};

// 0. Generic Bell
inline constexpr NotifyVecPt kBellBody[] = {
    {-45, 30}, {-45, -10}, {-35, -42}, {-18, -58}, {0, -64},
    {18, -58}, {35, -42}, {45, -10}, {45, 30}, {60, 45}, {-60, 45}, {-45, 30}
};
inline constexpr NotifyVecPt kBellClapper[] = {{-16, 56}, {0, 68}, {16, 56}};
inline constexpr NotifyVecPt kBellTop[] = {{0, -76}, {0, -64}};
inline constexpr NotifyVecPath kPathsGeneric[] = {
    {kBellBody, sizeof(kBellBody) / sizeof(kBellBody[0]), 3},
    {kBellClapper, sizeof(kBellClapper) / sizeof(kBellClapper[0]), 3},
    {kBellTop, sizeof(kBellTop) / sizeof(kBellTop[0]), 3},
};

// 1. Facebook ('f' monogram)
inline constexpr NotifyVecPt kFbStem[] = {{32, -68}, {4, -68}, {-10, -54}, {-12, -32}, {-12, 72}};
inline constexpr NotifyVecPt kFbBar[] = {{-38, -6}, {26, -6}};
inline constexpr NotifyVecPath kPathsFacebook[] = {
    {kFbStem, sizeof(kFbStem) / sizeof(kFbStem[0]), 5},
    {kFbBar, sizeof(kFbBar) / sizeof(kFbBar[0]), 5},
};

// 2. Messenger (chat bubble + lightning bolt)
inline constexpr NotifyVecPt kMsgBubble[] = {
    {0, -64}, {44, -56}, {68, -24}, {64, 18}, {36, 48}, {0, 56},
    {-26, 52}, {-54, 68}, {-48, 34}, {-68, 4}, {-60, -34}, {-32, -58}, {0, -64}
};
inline constexpr NotifyVecPt kMsgBolt[] = {{-34, 10}, {-4, -20}, {8, 4}, {36, -18}};
inline constexpr NotifyVecPath kPathsMessenger[] = {
    {kMsgBubble, sizeof(kMsgBubble) / sizeof(kMsgBubble[0]), 3},
    {kMsgBolt, sizeof(kMsgBolt) / sizeof(kMsgBolt[0]), 4},
};

// 3. Zalo (speech bubble + bold 'Z')
inline constexpr NotifyVecPt kZaloBubble[] = {
    {-56, -54}, {56, -54}, {68, -40}, {68, 32}, {52, 48},
    {-26, 48}, {-56, 68}, {-52, 44}, {-68, 30}, {-68, -40}, {-56, -54}
};
inline constexpr NotifyVecPt kZaloZ[] = {{-34, -26}, {32, -26}, {-34, 24}, {34, 24}};
inline constexpr NotifyVecPath kPathsZalo[] = {
    {kZaloBubble, sizeof(kZaloBubble) / sizeof(kZaloBubble[0]), 3},
    {kZaloZ, sizeof(kZaloZ) / sizeof(kZaloZ[0]), 4},
};

// 4. Telegram (paper plane)
inline constexpr NotifyVecPt kTgPlane[] = {
    {-68, 2}, {66, -54}, {38, 56}, {-6, 22}, {-32, 42}, {-26, 12}, {-68, 2}
};
inline constexpr NotifyVecPt kTgWing[] = {{66, -54}, {-26, 12}};
inline constexpr NotifyVecPath kPathsTelegram[] = {
    {kTgPlane, sizeof(kTgPlane) / sizeof(kTgPlane[0]), 3},
    {kTgWing, sizeof(kTgWing) / sizeof(kTgWing[0]), 3},
};

// 5. Instagram (rounded camera frame + lens)
inline constexpr NotifyVecPt kIgFrame[] = {
    {-48, -60}, {48, -60}, {60, -48}, {60, 48}, {48, 60}, {-48, 60}, {-60, 48}, {-60, -48}, {-48, -60}
};
inline constexpr NotifyVecPt kIgLens[] = {
    {0, -28}, {20, -20}, {28, 0}, {20, 20}, {0, 28}, {-20, 20}, {-28, 0}, {-20, -20}, {0, -28}
};
inline constexpr NotifyVecPt kIgDot[] = {{36, -38}, {40, -34}};
inline constexpr NotifyVecPath kPathsInstagram[] = {
    {kIgFrame, sizeof(kIgFrame) / sizeof(kIgFrame[0]), 3},
    {kIgLens, sizeof(kIgLens) / sizeof(kIgLens[0]), 3},
    {kIgDot, sizeof(kIgDot) / sizeof(kIgDot[0]), 4},
};

// 6. TikTok (music note hook)
inline constexpr NotifyVecPt kTtStem[] = {{10, -68}, {10, 32}, {0, 56}, {-24, 62}, {-44, 48}, {-40, 24}, {-18, 16}, {10, 26}};
inline constexpr NotifyVecPt kTtFlag[] = {{10, -68}, {28, -42}, {56, -34}};
inline constexpr NotifyVecPath kPathsTikTok[] = {
    {kTtStem, sizeof(kTtStem) / sizeof(kTtStem[0]), 4},
    {kTtFlag, sizeof(kTtFlag) / sizeof(kTtFlag[0]), 4},
};

// 7. Gmail (envelope + M fold)
inline constexpr NotifyVecPt kGmBox[] = {{-64, -46}, {64, -46}, {64, 46}, {-64, 46}, {-64, -46}};
inline constexpr NotifyVecPt kGmM[] = {{-64, -42}, {0, 12}, {64, -42}};
inline constexpr NotifyVecPath kPathsGmail[] = {
    {kGmBox, sizeof(kGmBox) / sizeof(kGmBox[0]), 3},
    {kGmM, sizeof(kGmM) / sizeof(kGmM[0]), 4},
};

// 8. SMS (speech bubble + 3 dots)
inline constexpr NotifyVecPt kSmsBox[] = {
    {-56, -50}, {56, -50}, {66, -38}, {66, 28}, {54, 40}, {-22, 40}, {-54, 64}, {-50, 40}, {-66, 28}, {-66, -38}, {-56, -50}
};
inline constexpr NotifyVecPt kSmsLine1[] = {{-32, -12}, {32, -12}};
inline constexpr NotifyVecPt kSmsLine2[] = {{-32, 12}, {16, 12}};
inline constexpr NotifyVecPath kPathsSms[] = {
    {kSmsBox, sizeof(kSmsBox) / sizeof(kSmsBox[0]), 3},
    {kSmsLine1, sizeof(kSmsLine1) / sizeof(kSmsLine1[0]), 3},
    {kSmsLine2, sizeof(kSmsLine2) / sizeof(kSmsLine2[0]), 3},
};

// 9. Phone (handset curve)
inline constexpr NotifyVecPt kPhoneCurve[] = {
    {-52, -56}, {-28, -56}, {-18, -28}, {-30, -14}, {-14, 14}, {14, 30}, {28, 18}, {56, 28}, {56, 52}, {34, 62}, {-6, 46}, {-46, 6}, {-62, -34}, {-52, -56}
};
inline constexpr NotifyVecPath kPathsPhone[] = {
    {kPhoneCurve, sizeof(kPhoneCurve) / sizeof(kPhoneCurve[0]), 3},
};

// 10. Calendar
inline constexpr NotifyVecPt kCalBox[] = {{-56, -48}, {56, -48}, {56, 58}, {-56, 58}, {-56, -48}};
inline constexpr NotifyVecPt kCalBar[] = {{-56, -16}, {56, -16}};
inline constexpr NotifyVecPt kCalPinL[] = {{-28, -68}, {-28, -36}};
inline constexpr NotifyVecPt kCalPinR[] = {{28, -68}, {28, -36}};
inline constexpr NotifyVecPath kPathsCalendar[] = {
    {kCalBox, sizeof(kCalBox) / sizeof(kCalBox[0]), 3},
    {kCalBar, sizeof(kCalBar) / sizeof(kCalBar[0]), 3},
    {kCalPinL, sizeof(kCalPinL) / sizeof(kCalPinL[0]), 3},
    {kCalPinR, sizeof(kCalPinR) / sizeof(kCalPinR[0]), 3},
};

// 11. Music (beamed eighth notes)
inline constexpr NotifyVecPt kMusBeam[] = {{-22, -62}, {48, -74}, {48, 32}};
inline constexpr NotifyVecPt kMusStemL[] = {{-22, -62}, {-22, 42}};
inline constexpr NotifyVecPt kMusHeadL[] = {{-22, 42}, {-44, 52}, {-46, 66}, {-28, 70}, {-18, 56}};
inline constexpr NotifyVecPt kMusHeadR[] = {{48, 32}, {26, 42}, {24, 56}, {42, 60}, {52, 46}};
inline constexpr NotifyVecPath kPathsMusic[] = {
    {kMusBeam, sizeof(kMusBeam) / sizeof(kMusBeam[0]), 4},
    {kMusStemL, sizeof(kMusStemL) / sizeof(kMusStemL[0]), 4},
    {kMusHeadL, sizeof(kMusHeadL) / sizeof(kMusHeadL[0]), 4},
    {kMusHeadR, sizeof(kMusHeadR) / sizeof(kMusHeadR[0]), 4},
};

// Spotify, simplified for small notification badges.
inline constexpr NotifyVecPt kSpotifyLine0[] = {{-62, -31}, {-28, -42}, {4, -42}, {36, -34}, {62, -19}};
inline constexpr NotifyVecPt kSpotifyLine1[] = {{-53, 0}, {-24, -11}, {5, -11}, {34, -3}, {53, 9}};
inline constexpr NotifyVecPt kSpotifyLine2[] = {{-42, 29}, {-20, 21}, {3, 21}, {26, 28}, {42, 37}};
inline constexpr NotifyVecPath kPathsSpotify[] = {
    {kSpotifyLine0, sizeof(kSpotifyLine0) / sizeof(kSpotifyLine0[0]), 4},
    {kSpotifyLine1, sizeof(kSpotifyLine1) / sizeof(kSpotifyLine1[0]), 4},
    {kSpotifyLine2, sizeof(kSpotifyLine2) / sizeof(kSpotifyLine2[0]), 4},
};

// SoundCloud, simplified for small notification badges.
inline constexpr NotifyVecPt kSoundCloudLine0[] = {{-70, 16}, {-70, 40}};
inline constexpr NotifyVecPt kSoundCloudLine1[] = {{-51, 5}, {-51, 40}};
inline constexpr NotifyVecPt kSoundCloudLine2[] = {{-32, -8}, {-32, 40}};
inline constexpr NotifyVecPt kSoundCloudLine3[] = {{-13, -20}, {-13, 40}};
inline constexpr NotifyVecPt kSoundCloudLine4[] = {{5, -19}, {5, 40}, {48, 40}, {65, 30}, {66, 14}, {52, 2}, {40, 3}, {30, -20}, {10, -31}, {5, -19}};
inline constexpr NotifyVecPath kPathsSoundCloud[] = {
    {kSoundCloudLine0, sizeof(kSoundCloudLine0) / sizeof(kSoundCloudLine0[0]), 2},
    {kSoundCloudLine1, sizeof(kSoundCloudLine1) / sizeof(kSoundCloudLine1[0]), 2},
    {kSoundCloudLine2, sizeof(kSoundCloudLine2) / sizeof(kSoundCloudLine2[0]), 2},
    {kSoundCloudLine3, sizeof(kSoundCloudLine3) / sizeof(kSoundCloudLine3[0]), 2},
    {kSoundCloudLine4, sizeof(kSoundCloudLine4) / sizeof(kSoundCloudLine4[0]), 2},
};

// YouTube Music, simplified for small notification badges.
inline constexpr NotifyVecPt kYouTubeMusicLine0[] = {{68, 0}, {63, 26}, {48, 48}, {26, 63}, {0, 68}, {-26, 63}, {-48, 48}, {-63, 26}, {-68, 0}, {-63, -26}, {-48, -48}, {-26, -63}, {0, -68}, {26, -63}, {48, -48}, {63, -26}, {68, 0}};
inline constexpr NotifyVecPt kYouTubeMusicLine1[] = {{-20, -29}, {29, 0}, {-20, 29}, {-20, -29}};
inline constexpr NotifyVecPath kPathsYouTubeMusic[] = {
    {kYouTubeMusicLine0, sizeof(kYouTubeMusicLine0) / sizeof(kYouTubeMusicLine0[0]), 3},
    {kYouTubeMusicLine1, sizeof(kYouTubeMusicLine1) / sizeof(kYouTubeMusicLine1[0]), 4},
};

// YouTube, simplified for small notification badges.
inline constexpr NotifyVecPt kYouTubeLine0[] = {{-53, -47}, {53, -47}, {68, -32}, {68, 32}, {53, 47}, {-53, 47}, {-68, 32}, {-68, -32}, {-53, -47}};
inline constexpr NotifyVecPt kYouTubeLine1[] = {{-20, -27}, {29, 0}, {-20, 27}, {-20, -27}};
inline constexpr NotifyVecPath kPathsYouTube[] = {
    {kYouTubeLine0, sizeof(kYouTubeLine0) / sizeof(kYouTubeLine0[0]), 3},
    {kYouTubeLine1, sizeof(kYouTubeLine1) / sizeof(kYouTubeLine1[0]), 4},
};

// Shopee, simplified for small notification badges.
inline constexpr NotifyVecPt kShopeeLine0[] = {{-52, -35}, {52, -35}, {63, 60}, {-63, 60}, {-52, -35}};
inline constexpr NotifyVecPt kShopeeLine1[] = {{-23, -35}, {-23, -52}, {-12, -66}, {12, -66}, {23, -52}, {23, -35}};
inline constexpr NotifyVecPt kShopeeLine2[] = {{22, -12}, {9, -20}, {-13, -20}, {-25, -9}, {-18, 2}, {16, 9}, {25, 20}, {11, 33}, {-12, 33}, {-25, 23}};
inline constexpr NotifyVecPath kPathsShopee[] = {
    {kShopeeLine0, sizeof(kShopeeLine0) / sizeof(kShopeeLine0[0]), 3},
    {kShopeeLine1, sizeof(kShopeeLine1) / sizeof(kShopeeLine1[0]), 3},
    {kShopeeLine2, sizeof(kShopeeLine2) / sizeof(kShopeeLine2[0]), 4},
};

// Lazada, simplified for small notification badges.
inline constexpr NotifyVecPt kLazadaLine0[] = {{-66, -28}, {-38, -55}, {0, -34}, {38, -55}, {66, -28}, {66, 19}, {0, 65}, {-66, 19}, {-66, -28}};
inline constexpr NotifyVecPt kLazadaLine1[] = {{-66, -28}, {0, 16}, {66, -28}};
inline constexpr NotifyVecPt kLazadaLine2[] = {{0, 16}, {0, 65}};
inline constexpr NotifyVecPath kPathsLazada[] = {
    {kLazadaLine0, sizeof(kLazadaLine0) / sizeof(kLazadaLine0[0]), 4},
    {kLazadaLine1, sizeof(kLazadaLine1) / sizeof(kLazadaLine1[0]), 3},
    {kLazadaLine2, sizeof(kLazadaLine2) / sizeof(kLazadaLine2[0]), 3},
};

// Outlook, simplified for small notification badges.
inline constexpr NotifyVecPt kOutlookLine0[] = {{-6, -50}, {62, -50}, {62, 45}, {-6, 45}};
inline constexpr NotifyVecPt kOutlookLine1[] = {{5, -28}, {36, -2}, {62, -28}};
inline constexpr NotifyVecPt kOutlookLine2[] = {{-67, -39}, {-4, -39}, {-4, 39}, {-67, 39}, {-67, -39}};
inline constexpr NotifyVecPt kOutlookLine3[] = {{-15, 0}, {-19, 12}, {-29, 19}, {-41, 19}, {-51, 12}, {-55, 0}, {-51, -12}, {-41, -19}, {-29, -19}, {-19, -12}, {-15, 0}};
inline constexpr NotifyVecPath kPathsOutlook[] = {
    {kOutlookLine0, sizeof(kOutlookLine0) / sizeof(kOutlookLine0[0]), 3},
    {kOutlookLine1, sizeof(kOutlookLine1) / sizeof(kOutlookLine1[0]), 3},
    {kOutlookLine2, sizeof(kOutlookLine2) / sizeof(kOutlookLine2[0]), 3},
    {kOutlookLine3, sizeof(kOutlookLine3) / sizeof(kOutlookLine3[0]), 3},
};

// Bambu Handy, simplified for small notification badges.
inline constexpr NotifyVecPt kBambuHandyLine0[] = {{-59, -59}, {10, -59}, {10, -20}, {-59, -20}, {-59, -59}};
inline constexpr NotifyVecPt kBambuHandyLine1[] = {{27, -59}, {59, -59}, {59, -20}, {27, -20}, {27, -59}};
inline constexpr NotifyVecPt kBambuHandyLine2[] = {{-59, -3}, {10, -3}, {10, 36}, {-59, 36}, {-59, -3}};
inline constexpr NotifyVecPt kBambuHandyLine3[] = {{27, -3}, {59, -3}, {59, 36}, {27, 36}, {27, -3}};
inline constexpr NotifyVecPt kBambuHandyLine4[] = {{-59, 54}, {59, 54}};
inline constexpr NotifyVecPath kPathsBambuHandy[] = {
    {kBambuHandyLine0, sizeof(kBambuHandyLine0) / sizeof(kBambuHandyLine0[0]), 4},
    {kBambuHandyLine1, sizeof(kBambuHandyLine1) / sizeof(kBambuHandyLine1[0]), 4},
    {kBambuHandyLine2, sizeof(kBambuHandyLine2) / sizeof(kBambuHandyLine2[0]), 4},
    {kBambuHandyLine3, sizeof(kBambuHandyLine3) / sizeof(kBambuHandyLine3[0]), 4},
    {kBambuHandyLine4, sizeof(kBambuHandyLine4) / sizeof(kBambuHandyLine4[0]), 4},
};

// GitHub, simplified for small notification badges.
inline constexpr NotifyVecPt kGitHubLine0[] = {{-48, -35}, {-53, -63}, {-21, -48}, {21, -48}, {53, -63}, {48, -35}, {60, -9}, {53, 19}, {33, 34}, {20, 38}, {20, 65}};
inline constexpr NotifyVecPt kGitHubLine1[] = {{-20, 65}, {-20, 38}, {-39, 30}, {-55, 15}, {-60, -9}, {-48, -35}};
inline constexpr NotifyVecPt kGitHubLine2[] = {{-20, 49}, {-43, 48}, {-58, 29}, {-69, 27}};
inline constexpr NotifyVecPath kPathsGitHub[] = {
    {kGitHubLine0, sizeof(kGitHubLine0) / sizeof(kGitHubLine0[0]), 4},
    {kGitHubLine1, sizeof(kGitHubLine1) / sizeof(kGitHubLine1[0]), 4},
    {kGitHubLine2, sizeof(kGitHubLine2) / sizeof(kGitHubLine2[0]), 4},
};

// Gemini, simplified for small notification badges.
inline constexpr NotifyVecPt kGeminiRed[] = {{-72, 0}, {-20, -20}, {0, -72}};
inline constexpr NotifyVecPt kGeminiBlue[] = {{0, -72}, {20, -20}, {72, 0}};
inline constexpr NotifyVecPt kGeminiGreen[] = {{72, 0}, {20, 20}, {0, 72}};
inline constexpr NotifyVecPt kGeminiYellow[] = {{0, 72}, {-20, 20}, {-72, 0}};
inline constexpr NotifyVecPath kPathsGemini[] = {
    {kGeminiRed, sizeof(kGeminiRed) / sizeof(kGeminiRed[0]), 5, 0xEA4335U},
    {kGeminiBlue, sizeof(kGeminiBlue) / sizeof(kGeminiBlue[0]), 5, 0x4285F4U},
    {kGeminiGreen, sizeof(kGeminiGreen) / sizeof(kGeminiGreen[0]), 5, 0x34A853U},
    {kGeminiYellow, sizeof(kGeminiYellow) / sizeof(kGeminiYellow[0]), 5, 0xFBBC05U},
};

// ChatGPT, simplified for small notification badges.
inline constexpr NotifyVecPt kChatGPTLine0[] = {{-19, -35}, {-19, -56}, {0, -68}, {25, -60}, {36, -41}, {31, -22}, {0, -4}};
inline constexpr NotifyVecPt kChatGPTLine1[] = {{21, -34}, {39, -44}, {59, -34}, {64, -8}, {54, 11}, {35, 16}, {3, -2}};
inline constexpr NotifyVecPt kChatGPTLine2[] = {{40, 1}, {58, 12}, {59, 34}, {39, 52}, {18, 52}, {4, 38}, {3, 2}};
inline constexpr NotifyVecPt kChatGPTLine3[] = {{19, 35}, {19, 56}, {0, 68}, {-25, 60}, {-36, 41}, {-31, 22}, {0, 4}};
inline constexpr NotifyVecPt kChatGPTLine4[] = {{-21, 34}, {-39, 44}, {-59, 34}, {-64, 8}, {-54, -11}, {-35, -16}, {-3, 2}};
inline constexpr NotifyVecPt kChatGPTLine5[] = {{-40, -1}, {-58, -12}, {-59, -34}, {-39, -52}, {-18, -52}, {-4, -38}, {-3, -2}};
inline constexpr NotifyVecPath kPathsChatGPT[] = {
    {kChatGPTLine0, sizeof(kChatGPTLine0) / sizeof(kChatGPTLine0[0]), 2},
    {kChatGPTLine1, sizeof(kChatGPTLine1) / sizeof(kChatGPTLine1[0]), 2},
    {kChatGPTLine2, sizeof(kChatGPTLine2) / sizeof(kChatGPTLine2[0]), 2},
    {kChatGPTLine3, sizeof(kChatGPTLine3) / sizeof(kChatGPTLine3[0]), 2},
    {kChatGPTLine4, sizeof(kChatGPTLine4) / sizeof(kChatGPTLine4[0]), 2},
    {kChatGPTLine5, sizeof(kChatGPTLine5) / sizeof(kChatGPTLine5[0]), 2},
};

// Grab, simplified for small notification badges.
inline constexpr NotifyVecPt kGrabLine0[] = {{37, -38}, {19, -56}, {-19, -56}, {-48, -34}, {-60, 0}, {-48, 34}, {-19, 56}, {22, 56}, {48, 34}, {48, 0}, {5, 0}};
inline constexpr NotifyVecPt kGrabLine1[] = {{25, -23}, {12, -35}, {-13, -35}, {-30, -20}, {-35, 0}, {-28, 20}, {-12, 35}, {16, 35}, {25, 22}, {25, 17}, {5, 17}};
inline constexpr NotifyVecPath kPathsGrab[] = {
    {kGrabLine0, sizeof(kGrabLine0) / sizeof(kGrabLine0[0]), 4},
    {kGrabLine1, sizeof(kGrabLine1) / sizeof(kGrabLine1[0]), 3},
};

// Techcombank, simplified for small notification badges.
inline constexpr NotifyVecPt kTechcombankLine0[] = {{-70, 0}, {-35, -35}, {0, 0}, {-35, 35}, {-70, 0}};
inline constexpr NotifyVecPt kTechcombankLine1[] = {{0, 0}, {35, -35}, {70, 0}, {35, 35}, {0, 0}};
inline constexpr NotifyVecPath kPathsTechcombank[] = {
    {kTechcombankLine0, sizeof(kTechcombankLine0) / sizeof(kTechcombankLine0[0]), 4},
    {kTechcombankLine1, sizeof(kTechcombankLine1) / sizeof(kTechcombankLine1[0]), 4},
};

// Teams, simplified for small notification badges.
inline constexpr NotifyVecPt kTeamsLine0[] = {{-65, -46}, {0, -46}, {0, 45}, {-65, 45}, {-65, -46}};
inline constexpr NotifyVecPt kTeamsLine1[] = {{-51, -22}, {-14, -22}};
inline constexpr NotifyVecPt kTeamsLine2[] = {{-32, -22}, {-32, 23}};
inline constexpr NotifyVecPt kTeamsLine3[] = {{47, -27}, {44, -17}, {35, -11}, {25, -11}, {16, -17}, {13, -27}, {16, -37}, {25, -43}, {35, -43}, {44, -37}, {47, -27}};
inline constexpr NotifyVecPt kTeamsLine4[] = {{9, 5}, {65, 5}, {65, 37}, {51, 54}, {24, 54}, {9, 37}, {9, 5}};
inline constexpr NotifyVecPath kPathsTeams[] = {
    {kTeamsLine0, sizeof(kTeamsLine0) / sizeof(kTeamsLine0[0]), 3},
    {kTeamsLine1, sizeof(kTeamsLine1) / sizeof(kTeamsLine1[0]), 4},
    {kTeamsLine2, sizeof(kTeamsLine2) / sizeof(kTeamsLine2[0]), 4},
    {kTeamsLine3, sizeof(kTeamsLine3) / sizeof(kTeamsLine3[0]), 3},
    {kTeamsLine4, sizeof(kTeamsLine4) / sizeof(kTeamsLine4[0]), 3},
};

// MoMo, simplified for small notification badges.
inline constexpr NotifyVecPt kMoMoLine0[] = {{-63, -7}, {-63, -47}, {-42, -25}, {-21, -47}, {-21, -7}};
inline constexpr NotifyVecPt kMoMoLine1[] = {{-4, -41}, {8, -48}, {32, -48}, {44, -41}, {44, -14}, {32, -7}, {8, -7}, {-4, -14}, {-4, -41}};
inline constexpr NotifyVecPt kMoMoLine2[] = {{-63, 49}, {-63, 9}, {-42, 31}, {-21, 9}, {-21, 49}};
inline constexpr NotifyVecPt kMoMoLine3[] = {{-4, 15}, {8, 8}, {32, 8}, {44, 15}, {44, 42}, {32, 49}, {8, 49}, {-4, 42}, {-4, 15}};
inline constexpr NotifyVecPath kPathsMoMo[] = {
    {kMoMoLine0, sizeof(kMoMoLine0) / sizeof(kMoMoLine0[0]), 4},
    {kMoMoLine1, sizeof(kMoMoLine1) / sizeof(kMoMoLine1[0]), 3},
    {kMoMoLine2, sizeof(kMoMoLine2) / sizeof(kMoMoLine2[0]), 4},
    {kMoMoLine3, sizeof(kMoMoLine3) / sizeof(kMoMoLine3[0]), 3},
};

inline constexpr NotifyVecIcon kNotifyIcons[] = {
    {kPathsGeneric, sizeof(kPathsGeneric) / sizeof(kPathsGeneric[0]), 0x26D9FFU, "Nemo"},
    {kPathsFacebook, sizeof(kPathsFacebook) / sizeof(kPathsFacebook[0]), 0x1877F2U, "Facebook"},
    {kPathsMessenger, sizeof(kPathsMessenger) / sizeof(kPathsMessenger[0]), 0x00B2FFU, "Messenger"},
    {kPathsZalo, sizeof(kPathsZalo) / sizeof(kPathsZalo[0]), 0x0068FFU, "Zalo"},
    {kPathsTelegram, sizeof(kPathsTelegram) / sizeof(kPathsTelegram[0]), 0x26A5E4U, "Telegram"},
    {kPathsInstagram, sizeof(kPathsInstagram) / sizeof(kPathsInstagram[0]), 0xE4405FU, "Instagram"},
    {kPathsTikTok, sizeof(kPathsTikTok) / sizeof(kPathsTikTok[0]), 0x000000U, "TikTok"},
    {kPathsGmail, sizeof(kPathsGmail) / sizeof(kPathsGmail[0]), 0xEA4335U, "Gmail"},
    {kPathsSms, sizeof(kPathsSms) / sizeof(kPathsSms[0]), 0x34C759U, "SMS"},
    {kPathsPhone, sizeof(kPathsPhone) / sizeof(kPathsPhone[0]), 0x30D158U, "Cuoc goi"},
    {kPathsCalendar, sizeof(kPathsCalendar) / sizeof(kPathsCalendar[0]), 0xFF9F0AU, "Lich"},
    {kPathsMusic, sizeof(kPathsMusic) / sizeof(kPathsMusic[0]), 0xFA233BU, "Nhac"},
    {kPathsSpotify, sizeof(kPathsSpotify) / sizeof(kPathsSpotify[0]), 0x1DB954U, "Spotify"},
    {kPathsSoundCloud, sizeof(kPathsSoundCloud) / sizeof(kPathsSoundCloud[0]), 0xFF5500U, "SoundCloud"},
    {kPathsYouTubeMusic, sizeof(kPathsYouTubeMusic) / sizeof(kPathsYouTubeMusic[0]), 0xFF0033U, "YouTube Music"},
    {kPathsYouTube, sizeof(kPathsYouTube) / sizeof(kPathsYouTube[0]), 0xFF0033U, "YouTube"},
    {kPathsShopee, sizeof(kPathsShopee) / sizeof(kPathsShopee[0]), 0xEE4D2DU, "Shopee"},
    {kPathsLazada, sizeof(kPathsLazada) / sizeof(kPathsLazada[0]), 0xEE4D9BU, "Lazada"},
    {kPathsOutlook, sizeof(kPathsOutlook) / sizeof(kPathsOutlook[0]), 0x0078D4U, "Outlook"},
    {kPathsBambuHandy, sizeof(kPathsBambuHandy) / sizeof(kPathsBambuHandy[0]), 0x00AE42U, "Bambu Handy"},
    {kPathsGitHub, sizeof(kPathsGitHub) / sizeof(kPathsGitHub[0]), 0x24292FU, "GitHub"},
    {kPathsGemini, sizeof(kPathsGemini) / sizeof(kPathsGemini[0]), 0xFFFFFFU, "Gemini"},
    {kPathsChatGPT, sizeof(kPathsChatGPT) / sizeof(kPathsChatGPT[0]), 0x168C78U, "ChatGPT"},
    {kPathsGrab, sizeof(kPathsGrab) / sizeof(kPathsGrab[0]), 0x00B14FU, "Grab"},
    {kPathsTechcombank, sizeof(kPathsTechcombank) / sizeof(kPathsTechcombank[0]), 0xE31D2CU, "Techcombank"},
    {kPathsTeams, sizeof(kPathsTeams) / sizeof(kPathsTeams[0]), 0x5B5FC7U, "Teams"},
    {kPathsMoMo, sizeof(kPathsMoMo) / sizeof(kPathsMoMo[0]), 0xAE2070U, "MoMo"},
};

static_assert(sizeof(kNotifyIcons) / sizeof(kNotifyIcons[0]) == static_cast<size_t>(NotifySvgId::kCount));

inline bool EqualsIgnoreCaseAscii(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) return false;
    while (*a != '\0' && *b != '\0') {
        if (std::tolower(static_cast<unsigned char>(*a)) !=
            std::tolower(static_cast<unsigned char>(*b))) {
            return false;
        }
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

inline NotifySvgId NotifySvgIdFromAppId(const char* app_id) {
    struct Alias {
        const char* name;
        NotifySvgId id;
    };
    static constexpr Alias aliases[] = {
        {"facebook", NotifySvgId::kFacebook},
        {"com.facebook.facebook", NotifySvgId::kFacebook},
        {"com.facebook.katana", NotifySvgId::kFacebook},
        {"com.facebook.lite", NotifySvgId::kFacebook},
        {"messenger", NotifySvgId::kMessenger},
        {"com.facebook.messenger", NotifySvgId::kMessenger},
        {"com.facebook.orca", NotifySvgId::kMessenger},
        {"com.facebook.mlite", NotifySvgId::kMessenger},
        {"zalo", NotifySvgId::kZalo},
        {"com.zing.zalo", NotifySvgId::kZalo},
        {"com.vng.zalo", NotifySvgId::kZalo},
        {"vn.zalo", NotifySvgId::kZalo},
        {"vn.com.vng.zingalo", NotifySvgId::kZalo},
        {"telegram", NotifySvgId::kTelegram},
        {"ph.telegra.telegraph", NotifySvgId::kTelegram},
        {"org.telegram.messenger", NotifySvgId::kTelegram},
        {"instagram", NotifySvgId::kInstagram},
        {"com.burbn.instagram", NotifySvgId::kInstagram},
        {"com.instagram.android", NotifySvgId::kInstagram},
        {"tiktok", NotifySvgId::kTikTok},
        {"com.zhiliaoapp.musically", NotifySvgId::kTikTok},
        {"com.ss.android.ugc.trill", NotifySvgId::kTikTok},
        {"com.ss.iphone.ugc.ame", NotifySvgId::kTikTok},
        {"com.ss.iphone.ugc.aweme", NotifySvgId::kTikTok},
        {"gmail", NotifySvgId::kGmail},
        {"com.google.gmail", NotifySvgId::kGmail},
        {"com.google.android.gm", NotifySvgId::kGmail},
        {"com.apple.mobilemail", NotifySvgId::kGmail},
        {"sms", NotifySvgId::kSms},
        {"message", NotifySvgId::kSms},
        {"messages", NotifySvgId::kSms},
        {"imessage", NotifySvgId::kSms},
        {"com.apple.mobilesms", NotifySvgId::kSms},
        {"com.apple.messages", NotifySvgId::kSms},
        {"com.google.android.apps.messaging", NotifySvgId::kSms},
        {"com.android.mms", NotifySvgId::kSms},
        {"com.samsung.android.messaging", NotifySvgId::kSms},
        {"phone", NotifySvgId::kPhone},
        {"com.apple.mobilephone", NotifySvgId::kPhone},
        {"com.google.android.dialer", NotifySvgId::kPhone},
        {"com.android.incallui", NotifySvgId::kPhone},
        {"calendar", NotifySvgId::kCalendar},
        {"com.apple.mobilecal", NotifySvgId::kCalendar},
        {"com.google.android.calendar", NotifySvgId::kCalendar},
        {"music", NotifySvgId::kMusic},
        {"apple music", NotifySvgId::kMusic},
        {"apple_music", NotifySvgId::kMusic},
        {"com.apple.music", NotifySvgId::kMusic},
        {"com.apple.android.music", NotifySvgId::kMusic},
        {"zingmp3", NotifySvgId::kMusic},
        {"com.zing.mp3", NotifySvgId::kMusic},
        {"spotify", NotifySvgId::kSpotify},
        {"com.spotify.client", NotifySvgId::kSpotify},
        {"com.spotify.music", NotifySvgId::kSpotify},
        {"soundcloud", NotifySvgId::kSoundCloud},
        {"sound cloud", NotifySvgId::kSoundCloud},
        {"com.soundcloud.touchapp", NotifySvgId::kSoundCloud},
        {"com.soundcloud.android", NotifySvgId::kSoundCloud},
        {"youtube music", NotifySvgId::kYouTubeMusic},
        {"yt music", NotifySvgId::kYouTubeMusic},
        {"ytmusic", NotifySvgId::kYouTubeMusic},
        {"youtube_music", NotifySvgId::kYouTubeMusic},
        {"youtube-music", NotifySvgId::kYouTubeMusic},
        {"youtubemusic", NotifySvgId::kYouTubeMusic},
        {"com.google.ios.youtubemusic", NotifySvgId::kYouTubeMusic},
        {"com.google.android.apps.youtube.music", NotifySvgId::kYouTubeMusic},
        {"youtube", NotifySvgId::kYouTube},
        {"com.google.ios.youtube", NotifySvgId::kYouTube},
        {"com.google.android.youtube", NotifySvgId::kYouTube},
        {"shopee", NotifySvgId::kShopee},
        {"com.shopee.vn", NotifySvgId::kShopee},
        {"com.beeasy.shopee.vn", NotifySvgId::kShopee},
        {"lazada", NotifySvgId::kLazada},
        {"com.lazada.android", NotifySvgId::kLazada},
        {"com.lazada.ios", NotifySvgId::kLazada},
        {"com.lazada.iphone", NotifySvgId::kLazada},
        {"com.lazadasea.lazada", NotifySvgId::kLazada},
        {"outlook", NotifySvgId::kOutlook},
        {"microsoft outlook", NotifySvgId::kOutlook},
        {"com.microsoft.office.outlook", NotifySvgId::kOutlook},
        {"com.microsoft.outlook", NotifySvgId::kOutlook},
        {"bambu handy", NotifySvgId::kBambuHandy},
        {"bambu_handy", NotifySvgId::kBambuHandy},
        {"bambu-handy", NotifySvgId::kBambuHandy},
        {"bambuhandy", NotifySvgId::kBambuHandy},
        {"bambulab", NotifySvgId::kBambuHandy},
        {"bbl.intl.bambulab.com", NotifySvgId::kBambuHandy},
        {"com.bambulab.creator", NotifySvgId::kBambuHandy},
        {"github", NotifySvgId::kGitHub},
        {"com.github.ios", NotifySvgId::kGitHub},
        {"com.github.stormbreaker.prod", NotifySvgId::kGitHub},
        {"com.github.android", NotifySvgId::kGitHub},
        {"gemini", NotifySvgId::kGemini},
        {"google gemini", NotifySvgId::kGemini},
        {"com.google.gemini", NotifySvgId::kGemini},
        {"com.google.android.apps.bard", NotifySvgId::kGemini},
        {"chatgpt", NotifySvgId::kChatGPT},
        {"chat gpt", NotifySvgId::kChatGPT},
        {"com.openai.chat", NotifySvgId::kChatGPT},
        {"com.openai.chatgpt", NotifySvgId::kChatGPT},
        {"grab", NotifySvgId::kGrab},
        {"com.grabtaxi.iphone", NotifySvgId::kGrab},
        {"com.grabtaxi.passenger", NotifySvgId::kGrab},
        {"techcombank", NotifySvgId::kTechcombank},
        {"techcombank mobile", NotifySvgId::kTechcombank},
        {"techcombank_mobile", NotifySvgId::kTechcombank},
        {"vn.com.techcombank.bb.app", NotifySvgId::kTechcombank},
        {"teams", NotifySvgId::kTeams},
        {"microsoft teams", NotifySvgId::kTeams},
        {"microsoft_teams", NotifySvgId::kTeams},
        {"com.microsoft.skype.teams", NotifySvgId::kTeams},
        {"com.microsoft.teams", NotifySvgId::kTeams},
        {"momo", NotifySvgId::kMoMo},
        {"com.mservice.momotransfer", NotifySvgId::kMoMo},
        {"com.mservice.momo", NotifySvgId::kMoMo},
        {"com.mservice.com.vn.momotransfer", NotifySvgId::kMoMo},
        {"vn.momo.platform", NotifySvgId::kMoMo},
    };
    for (const auto& alias : aliases) {
        if (EqualsIgnoreCaseAscii(app_id, alias.name)) return alias.id;
    }
    return NotifySvgId::kGeneric;
}

inline const NotifyVecIcon& GetNotifySvgIcon(NotifySvgId id) {
    const size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(NotifySvgId::kCount)) {
        return kNotifyIcons[0];
    }
    return kNotifyIcons[idx];
}

inline void DrawNotifySvgIcon(lv_layer_t* layer,
                              NotifySvgId id,
                              int32_t cx,
                              int32_t cy,
                              int32_t radius,
                              uint32_t stroke_rgb = 0xFFFFFFU) {
    if (layer == nullptr || radius <= 0) return;
    const auto& icon = GetNotifySvgIcon(id);
    for (uint8_t p = 0; p < icon.count; ++p) {
        const auto& path = icon.paths[p];
        if (path.count < 2U) continue;
        lv_draw_line_dsc_t dsc;
        lv_draw_line_dsc_init(&dsc);
        dsc.color = lv_color_hex(path.stroke_rgb != 0U ? path.stroke_rgb : stroke_rgb);
        int32_t w = (static_cast<int32_t>(path.width_scale) * radius) / 24;
        const int32_t minimum = path.width_scale <= 2 ? 1 : 2;
        if (w < minimum) w = minimum;
        dsc.width = w;
        dsc.opa = LV_OPA_COVER;
        dsc.round_start = 1;
        dsc.round_end = 1;
        for (uint8_t i = 0; i + 1U < path.count; ++i) {
            const int32_t x1 = cx + (static_cast<int32_t>(path.pts[i].x) * radius) / 100;
            const int32_t y1 = cy + (static_cast<int32_t>(path.pts[i].y) * radius) / 100;
            const int32_t x2 = cx + (static_cast<int32_t>(path.pts[i + 1U].x) * radius) / 100;
            const int32_t y2 = cy + (static_cast<int32_t>(path.pts[i + 1U].y) * radius) / 100;
            dsc.p1 = {static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1)};
            dsc.p2 = {static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2)};
            lv_draw_line(layer, &dsc);
        }
    }
}

} // namespace deskbot_fw
