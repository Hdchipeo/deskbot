"""Operator-only provisioning. Never pass a device key in argv or log serial output."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import time


def validate(record):
    for field, pattern in [('device_id', '[a-z0-9][a-z0-9-]{2,22}'),
                           ('hardware_id', '[a-f0-9]{12}'),
                           ('secret', '[A-Za-z0-9_-]{43}')]:
        if not re.fullmatch(pattern, record[field]):
            raise ValueError('Invalid ' + field)
    if type(record['version']) is not int or record['version'] < 1:
        raise ValueError('Invalid version')


def statement(action, record):
    validate(record)
    uid, mac, version = record['device_id'], record['hardware_id'], record['version']
    digest = hashlib.sha256(record['secret'].encode()).hexdigest()
    selector = f"device_id='{uid}' AND hardware_id='{mac}'"
    if action == 'reserve' and version == 1:
        return ("INSERT INTO device_credentials(device_id,hardware_id,key_hash,key_version,state) "
                f"VALUES('{uid}','{mac}','{digest}',1,'pending');")
    if action == 'rotate' and version > 1:
        return (f"UPDATE device_credentials SET key_hash='{digest}',key_version={version},"
                f"updated_at=unixepoch(),expires_at=NULL WHERE {selector} "
                f"AND key_version={version-1} AND state='active';")
    if action in ('activate', 'revoke'):
        state = 'active' if action == 'activate' else 'revoked'
        allowed = "state='pending'" if action == 'activate' else "state!='revoked'"
        return (f"UPDATE device_credentials SET state='{state}',updated_at=unixepoch() "
                f"WHERE {selector} AND key_version={version} AND key_hash='{digest}' AND {allowed};")
    raise ValueError('Use reserve for v1 and rotate for subsequent versions')


def send_usb(record, port):
    import serial
    from serial.tools.list_ports import comports
    mac = record['hardware_id']
    if not any(p.device == port and p.vid == 0x303a and p.pid == 0x1001 and
               (p.serial_number or '').replace(':','').lower() == mac for p in comports()):
        raise SystemExit('USB serial mismatch')
    with serial.Serial(port, 115200, timeout=.25, write_timeout=1) as link:
        link.dtr = False
        link.rts = True
        time.sleep(.12)
        link.reset_input_buffer()
        link.rts = False
        sent = False
        end = time.monotonic()+12
        while time.monotonic() < end:
            line = link.readline(512)
            if not sent and ('DBPROV1 READY '+mac).encode() in line:
                link.write('DBPROV1:{hardware_id}:{device_id}:{secret}\n'.format(**record).encode())
                sent = True
            elif sent and b'DBPROV1 SAVED' in line:
                print('NVS verified:', record['device_id'])
                return
    raise SystemExit('No verified NVS acknowledgment. Check board before changing D1.')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('action', choices=['generate','reserve','activate','rotate','revoke','usb'])
    parser.add_argument('file', type=Path)
    parser.add_argument('--device')
    parser.add_argument('--mac')
    parser.add_argument('--version', type=int, default=1)
    parser.add_argument('--port')
    args = parser.parse_args()
    path = args.file.resolve()
    if Path(__file__).resolve().parents[2] in path.parents:
        parser.error('Store credentials outside the repository')
    if args.action == 'generate':
        record = dict(device_id=args.device or '',hardware_id=(args.mac or '').replace(':','').lower(),
                      secret=secrets.token_urlsafe(32),version=args.version)
        validate(record)
        with os.fdopen(os.open(path, os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'w') as f:
            json.dump(record,f)
        return
    if path.stat().st_mode & 0o077:
        parser.error('Credential file must be private (chmod 600)')
    record = json.loads(path.read_text())
    validate(record)
    if args.action == 'usb':
        send_usb(record,args.port)
    else:
        print(statement(args.action,record))


if __name__ == '__main__':
    main()
