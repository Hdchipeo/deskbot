#include "deskbot_lyrics.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace deskbot_fw;
    Lyrics song;
    assert(song.Parse("[ti:Demo]\r\n[00:01.800]<00:01.800>Đèn <00:02.400>trong "
                      "<00:02.900>phòng <00:03.500>vừa <00:04.100>sáng\n"
                      "[00:05.80]Mưa\n[00:10.5]\n[00:12]Đêm", 24000));
    assert(song.Find(1799) == -1 && song.Find(1800) == 0);
    assert(song.Find(5800) == 1 && song.Find(12000) == 3);
    size_t split = std::string::npos;
    uint32_t next = 5800;
    auto line = song.Line(song.Find(3300), 3300, split, next);
    assert(line.substr(0, split) == "Đèn trong phòng " && next == 3500);
    next = 5800;
    song.Line(0, 3500, split, next);
    assert(line.substr(split) == "sáng" && next == 4100);
    assert(song.Line(song.Find(10500), 10500, split, next).empty());
    assert(song.Find(2000) == 0);
    assert(Playhead(3300, 1000, 0, 24000) == 3300);
    assert(Playhead(3300, 1000, 1.5, 24000) == 4800);
    assert(Playhead(23000, 2000, 1, 24000) == 24000);
    for (auto bad : {"", "[00:60]x", "[00:02]x\n[00:01]y", "[00:01]x\n[00:01]y",
                     "[00:01]<00:00>x", "[00:01]<00:04>x\n[00:03]y",
                     "[00:01]<bad>x", "[00:25]x", "[00:01.1234]x"}) {
        assert(!song.Parse(bad, 24000));
    }
    assert(!song.Parse(std::string(32769, 'a'), 0));
    assert(!song.Parse("[00:00]" + std::string(1025, 'a'), 0));
    std::string many;
    for (int i = 0; i < 300; ++i) many += "[" + std::to_string(i) + ":00]x\n";
    assert(song.Parse(many, 0));
    assert(!song.Parse(many + "[300:00]x", 0));
    std::cout << "Lyrics OK\n";
}
