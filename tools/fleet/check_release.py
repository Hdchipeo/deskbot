"""Reject embedded Deskbot credentials before distributing an app or SD ZIP."""
from pathlib import Path
import os
import re
import sys
import zipfile

root = Path(__file__).resolve().parents[2]
fw = root / 'firmware/xiaozhi-esp32'
board = fw / 'main/boards/waveshare/esp32-s3-touch-amoled-1.75-deskbot'
build = Path(sys.argv[1]) if len(sys.argv) > 1 else fw / 'build'
for source in board.glob('*.cc'):
    if re.search(rb'deskbot_cloud_local\.h|DESKBOT_CLOUD_LOCAL_SECRET|cloud_pair\.json', source.read_bytes()):
        sys.exit('Forbidden provisioning fallback in ' + source.name)
secrets = {os.getenv('DEVICE_PAIR_SECRET','').encode()}
for path in (root/'cloud/deskbot-cloud/.env.local', board/'deskbot_cloud_local.h', *map(Path, sys.argv[2:])):
    if path.exists():
        secrets.update(re.findall(rb'''(?:DEVICE_PAIR_SECRET|DESKBOT_CLOUD_LOCAL_SECRET|["']secret["'])[\s:="'\x27]+([\w-]{16,})''', path.read_bytes()))
def check(blob):
    if any(key and key in blob for key in secrets):
        sys.exit('Embedded device key found')
app = (build/'xiaozhi.bin').read_bytes()
check(app)
with zipfile.ZipFile(build/'deskbot-sd.zip') as archive:
    if archive.read('firmware/update.bin') != app:
        sys.exit('Wrong OTA image')
    for name in archive.namelist():
        if Path(name).name.lower() in {'cloud_pair.json','deskbot_cloud_local.h','.env.local'}:
            sys.exit('Private provisioning file in ZIP')
        check(archive.read(name))
print('Release scan OK, known keys checked:', len(secrets-{b''}))
