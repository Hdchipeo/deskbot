#!/usr/bin/env python3
"""Exercise the actual firmware ping watchdog using a deterministic clock."""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parents[2]
board = root / 'firmware/xiaozhi-esp32/main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot'
with tempfile.TemporaryDirectory(prefix='deskbot-cloud-health-') as tmp:
    tmp = Path(tmp)
    source = tmp / 'test.cc'
    source.write_text('''#include "deskbot_cloud_health.h"
#include <cassert>
#include <cstdio>
int main(){
 using H=deskbot_fw::CloudHeartbeat;using A=H::Action;H h;
 h.Reset(1);assert(h.Tick(15000000)==A::kNone);
 assert(h.Tick(15000001)==A::kPing);
 assert(h.Tick(30000001)==A::kNone); // pending Ping cannot keep extending deadline
 assert(h.Tick(60000000)==A::kNone);
 assert(h.Tick(60000001)==A::kReconnect);
 h.Reset(70000000);assert(h.Tick(85000000)==A::kPing);
 h.OnPong(85000001);assert(h.Tick(85000002)==A::kNone);
 assert(h.Tick(100000000)==A::kPing);
 h.OnPong(100000001);
 assert(h.Tick(200000000)==A::kPing); // a long SD operation after a received Pong is not a timeout
 h.OnPong(200000001);assert(h.Tick(200000002)==A::kNone);
 h.Reset(300000000);assert(h.Tick(315000000)==A::kPing);
 h.OnTraffic(340000000);assert(h.Tick(361000000)==A::kPing); // active RPC data acknowledges the old heartbeat
 h.OnTraffic(390000000);assert(h.Tick(400000000)==A::kPing);
 assert(h.Tick(445000000)==A::kReconnect); // silence still reconnects
 puts("PASS cloud watchdog: ping interval, missing Pong, fixed deadline, reconnect reset, delayed worker");
}
''')
    binary = tmp / 'check'
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I'+str(board), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
