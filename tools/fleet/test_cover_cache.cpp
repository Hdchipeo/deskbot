#include "deskbot_cover_cache.h"
#include <cassert>
struct Track { const char *title,*artist,*album; unsigned duration_ms; };
int main() {
    using namespace deskbot_fw;
    Track t{"As It Was","Harry Styles","Harry's House",167000};
    CoverKey key(t);
    CoverRecord record;
    uint16_t pixels[52*52]{1234};
    record.Set(key,pixels);
    assert(record.Valid(key,sizeof(record)));
    assert(!record.Valid(key,sizeof(record)-1));
    assert(!record.Valid(key,sizeof(record)+1));
    t.duration_ms+=128000;
    CoverKey collision(t);
    assert(!std::strcmp(key.path,collision.path));
    assert(!record.Valid(collision,sizeof(record)));
    record.pixels[200]^=1;
    assert(!record.Valid(key,sizeof(record)));
}
