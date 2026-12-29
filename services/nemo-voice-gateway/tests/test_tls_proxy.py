import asyncio
import ssl
import subprocess
import tempfile
import unittest
from pathlib import Path

import websockets

from nemo_gateway.tls_proxy import (
    ProxyConfig,
    TlsWebSocketProxy,
    build_ssl_context,
    load_expiry_epoch,
    parse_upgrade_request,
    write_expiry_file,
)


def _generate_self_signed_cert(directory: Path, prefix: str = 'cert') -> tuple[Path, Path]:
    cert = directory / f'{prefix}.pem'
    key = directory / f'{prefix}.key'
    subprocess.run(
        [
            'openssl', 'req', '-x509', '-newkey', 'ec',
            '-pkeyopt', 'ec_paramgen_curve:prime256v1',
            '-keyout', str(key), '-out', str(cert),
            '-days', '2', '-nodes', '-subj', '/CN=localhost',
            '-addext', 'subjectAltName=DNS:localhost,IP:127.0.0.1',
        ],
        check=True,
        capture_output=True,
    )
    return cert, key


class TestTlsProxy(unittest.TestCase):
    def test_parse_upgrade_request_rules(self):
        good = (
            b'GET /voice HTTP/1.1\r\n'
            b'Host: direct-db001.chotdiy.store:8444\r\n'
            b'Upgrade: websocket\r\n'
            b'Connection: Upgrade\r\n'
            b'Authorization: Bearer 0123456789abcdef0123456789abcdef\r\n'
            b'X-Nemo-Device-Id: deskbot-01\r\n\r\n'
        )
        self.assertEqual(parse_upgrade_request(good), (True, '/voice', 'ok'))
        self.assertEqual(
            parse_upgrade_request(
                good,
                allowed_hosts=('direct-db001.chotdiy.store', 'direct-db001.chotdiy.store:8444'),
                require_auth_header=True,
                allowed_devices=('deskbot-01',),
            ),
            (True, '/voice', 'ok'),
        )

        # Wrong Host rejected
        self.assertEqual(
            parse_upgrade_request(good, allowed_hosts=('other.chotdiy.store',)),
            (False, '/voice', 'host_denied'),
        )
        # Missing Bearer rejected
        no_auth = (
            b'GET /voice HTTP/1.1\r\n'
            b'Host: direct-db001.chotdiy.store:8444\r\n'
            b'Upgrade: websocket\r\n'
            b'Connection: Upgrade\r\n'
            b'X-Nemo-Device-Id: deskbot-01\r\n\r\n'
        )
        self.assertEqual(
            parse_upgrade_request(no_auth, require_auth_header=True),
            (False, '/voice', 'auth_missing'),
        )
        # Wrong device rejected
        self.assertEqual(
            parse_upgrade_request(good, allowed_devices=('deskbot-04',)),
            (False, '/voice', 'device_denied'),
        )

        for denied in (
            b'GET /healthz HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n',
            b'GET /internal/voice-dsp-preview HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n',
            b'GET /voice?foo=bar HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n',
            b'GET / HTTP/1.1\r\nHost: x\r\n\r\n',
        ):
            allowed, _, reason = parse_upgrade_request(denied)
            self.assertFalse(allowed)
            self.assertEqual(reason, 'path_denied')

        post_req = b'POST /voice HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n'
        self.assertEqual(parse_upgrade_request(post_req), (False, '/voice', 'method_not_allowed'))

        no_upg = b'GET /voice HTTP/1.1\r\nHost: x\r\n\r\n'
        self.assertEqual(parse_upgrade_request(no_upg), (False, '/voice', 'missing_ws_upgrade'))

    def test_tls_proxy_allows_voice_and_blocks_other_paths(self):
        async def run():
            seen_paths = []
            seen_headers = {}

            async def upstream_handler(ws):
                seen_paths.append(ws.request.path)
                seen_headers['Authorization'] = ws.request.headers.get('Authorization')
                seen_headers['X-Nemo-Device-Id'] = ws.request.headers.get('X-Nemo-Device-Id')
                msg = await ws.recv()
                await ws.send(f'echo:{msg}')

            with tempfile.TemporaryDirectory() as td:
                cert, key = _generate_self_signed_cert(Path(td))
                async with websockets.serve(upstream_handler, '127.0.0.1', 0) as upstream:
                    up_port = upstream.sockets[0].getsockname()[1]
                    cfg = ProxyConfig(
                        host='127.0.0.1',
                        port=0,
                        upstream_host='127.0.0.1',
                        upstream_port=up_port,
                        cert_path=str(cert),
                        key_path=str(key),
                        max_conns=4,
                    )
                    proxy = TlsWebSocketProxy(cfg)
                    await proxy.start()
                    try:
                        p_port = proxy.bound_port
                        client_ctx = ssl.create_default_context(cafile=str(cert))

                        async with websockets.connect(
                            f'wss://127.0.0.1:{p_port}/voice',
                            ssl=client_ctx,
                            additional_headers={
                                'Authorization': 'Bearer test-token-value',
                                'X-Nemo-Device-Id': 'deskbot-01',
                            },
                        ) as ws:
                            await ws.send('hello')
                            reply = await ws.recv()
                            self.assertEqual(reply, 'echo:hello')

                        self.assertEqual(seen_paths, ['/voice'])
                        self.assertEqual(seen_headers['Authorization'], 'Bearer test-token-value')
                        self.assertEqual(seen_headers['X-Nemo-Device-Id'], 'deskbot-01')

                        for path in ('/healthz', '/internal/voice-dsp-preview', '/other'):
                            r, w = await asyncio.open_connection('127.0.0.1', p_port, ssl=client_ctx)
                            w.write(f'GET {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n'.encode())
                            await w.drain()
                            resp = await asyncio.wait_for(r.read(1024), timeout=3.0)
                            w.close()
                            await w.wait_closed()
                            self.assertTrue(resp.startswith(b'HTTP/1.1 404 Not Found'), f'path={path} resp={resp!r}')

                        r, w = await asyncio.open_connection('127.0.0.1', p_port, ssl=client_ctx)
                        w.write(b'GET /voice HTTP/1.1\r\nX-Big: ' + (b'a' * 17000) + b'\r\n\r\n')
                        await w.drain()
                        resp = await asyncio.wait_for(r.read(1024), timeout=3.0)
                        w.close()
                        await w.wait_closed()
                        self.assertTrue(resp.startswith(b'HTTP/1.1 400 Bad Request'), f'resp={resp!r}')

                        self.assertEqual(seen_paths, ['/voice'])
                    finally:
                        await proxy.close()

        asyncio.run(run())

    def test_tls_proxy_public_hardening_limits_and_cert_reload(self):
        async def run():
            seen_paths = []

            async def upstream_handler(ws):
                seen_paths.append(ws.request.path)
                await ws.wait_closed()

            async def raw_http(port, ctx, raw_req):
                r, w = await asyncio.open_connection('127.0.0.1', port, ssl=ctx)
                w.write(raw_req)
                await w.drain()
                resp = await asyncio.wait_for(r.read(1024), timeout=3.0)
                w.close()
                await w.wait_closed()
                return resp

            with tempfile.TemporaryDirectory() as td:
                td_path = Path(td)
                cert, key = _generate_self_signed_cert(td_path, 'v1')
                async with websockets.serve(upstream_handler, '127.0.0.1', 0) as upstream:
                    up_port = upstream.sockets[0].getsockname()[1]

                    # 1. Host / Auth / Device allowlist checks
                    cfg = ProxyConfig(
                        host='127.0.0.1', port=0,
                        upstream_host='127.0.0.1', upstream_port=up_port,
                        cert_path=str(cert), key_path=str(key),
                        max_conns=4, max_conns_per_ip=2,
                        allowed_hosts=('direct-db001.chotdiy.store', 'direct-db001.chotdiy.store:8444'),
                        require_auth_header=True,
                        allowed_devices=('deskbot-01',),
                    )
                    proxy = TlsWebSocketProxy(cfg)
                    await proxy.start()
                    try:
                        p = proxy.bound_port
                        ctx = ssl.create_default_context(cafile=str(cert))
                        self.assertTrue((await raw_http(
                            p, ctx,
                            b'GET /voice HTTP/1.1\r\nHost: 1.2.3.4:8444\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                            b'Authorization: Bearer ' + b'a' * 30 + b'\r\nX-Nemo-Device-Id: deskbot-01\r\n\r\n'
                        )).startswith(b'HTTP/1.1 404 Not Found'))
                        self.assertTrue((await raw_http(
                            p, ctx,
                            b'GET /voice HTTP/1.1\r\nHost: direct-db001.chotdiy.store:8444\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                            b'X-Nemo-Device-Id: deskbot-01\r\n\r\n'
                        )).startswith(b'HTTP/1.1 401 Unauthorized'))
                        self.assertTrue((await raw_http(
                            p, ctx,
                            b'GET /voice HTTP/1.1\r\nHost: direct-db001.chotdiy.store:8444\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                            b'Authorization: Bearer ' + b'a' * 30 + b'\r\nX-Nemo-Device-Id: deskbot-04\r\n\r\n'
                        )).startswith(b'HTTP/1.1 403 Forbidden'))
                        self.assertEqual(seen_paths, [])

                        # Cert hot-reload succeeds on valid replacement and fails safely on invalid file
                        cert2, key2 = _generate_self_signed_cert(td_path, 'v2')
                        cert.write_bytes(cert2.read_bytes())
                        key.write_bytes(key2.read_bytes())
                        self.assertTrue(proxy.reload_cert())
                        cert.write_text('not-a-cert')
                        self.assertFalse(proxy.reload_cert())
                        cert.write_bytes(cert2.read_bytes())
                    finally:
                        await proxy.close()

                    # 2. Per-IP concurrency cap (max_conns_per_ip=1) & idle timeout (0.3s)
                    cfg_ip = ProxyConfig(
                        host='127.0.0.1', port=0,
                        upstream_host='127.0.0.1', upstream_port=up_port,
                        cert_path=str(cert), key_path=str(key),
                        max_conns=4, max_conns_per_ip=1, idle_timeout_s=0.3,
                    )
                    p_ip = TlsWebSocketProxy(cfg_ip)
                    await p_ip.start()
                    try:
                        port_ip = p_ip.bound_port
                        ctx_ip = ssl.create_default_context(cafile=str(cert))
                        async with websockets.connect(
                            f'wss://127.0.0.1:{port_ip}/voice', ssl=ctx_ip, ping_interval=None
                        ) as ws1:
                            resp = await raw_http(
                                port_ip, ctx_ip,
                                b'GET /voice HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n'
                            )
                            self.assertTrue(resp.startswith(b'HTTP/1.1 429 Too Many Requests'), f'resp={resp!r}')
                            with self.assertRaises(websockets.exceptions.ConnectionClosed):
                                await asyncio.wait_for(ws1.recv(), timeout=1.5)
                    finally:
                        await p_ip.close()

                    # 3. Rate limit per minute (2 allowed, 3rd gets 429)
                    cfg_rl = ProxyConfig(
                        host='127.0.0.1', port=0,
                        upstream_host='127.0.0.1', upstream_port=up_port,
                        cert_path=str(cert), key_path=str(key),
                        max_conns=4, max_conns_per_ip=4, rate_limit_per_min=2,
                    )
                    p_rl = TlsWebSocketProxy(cfg_rl)
                    await p_rl.start()
                    try:
                        port_rl = p_rl.bound_port
                        ctx_rl = ssl.create_default_context(cafile=str(cert))
                        req = b'GET /healthz HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n'
                        self.assertTrue((await raw_http(port_rl, ctx_rl, req)).startswith(b'HTTP/1.1 404 Not Found'))
                        self.assertTrue((await raw_http(port_rl, ctx_rl, req)).startswith(b'HTTP/1.1 404 Not Found'))
                        self.assertTrue((await raw_http(port_rl, ctx_rl, req)).startswith(b'HTTP/1.1 429 Too Many Requests'))
                    finally:
                        await p_rl.close()

        asyncio.run(run())

    def test_tls_proxy_strict_ciphers_and_persistent_expiry_fail_closed(self):
        async def run():
            async def upstream_handler(ws):
                await ws.wait_closed()

            with tempfile.TemporaryDirectory() as td:
                td_path = Path(td)
                cert, key = _generate_self_signed_cert(td_path, 'exp')
                ctx = build_ssl_context(str(cert), str(key))
                self.assertEqual(ctx.minimum_version, ssl.TLSVersion.TLSv1_2)
                self.assertTrue(bool(ctx.options & ssl.OP_NO_COMPRESSION))

                # Missing / corrupt / >48h expiry files fail closed
                with self.assertRaises(ValueError):
                    load_expiry_epoch(td_path / 'absent.json')
                bad = td_path / 'bad.json'
                bad.write_text('{not json', encoding='utf-8')
                with self.assertRaises(ValueError):
                    load_expiry_epoch(bad)
                too_long = td_path / 'too_long.json'
                too_long.write_text('{"created_at": 1000, "expires_at": 200000}', encoding='utf-8')
                with self.assertRaises(ValueError):
                    load_expiry_epoch(too_long)

                # Short live expiry drops active WS and refuses restart on the same persisted file
                exp_file = td_path / 'expiry.json'
                write_expiry_file(exp_file, hours=0.4 / 3600.0, hostname='direct-db001.chotdiy.store')

                async with websockets.serve(upstream_handler, '127.0.0.1', 0) as upstream:
                    up_port = upstream.sockets[0].getsockname()[1]
                    cfg = ProxyConfig(
                        host='127.0.0.1', port=0,
                        upstream_host='127.0.0.1', upstream_port=up_port,
                        cert_path=str(cert), key_path=str(key),
                        expiry_file=str(exp_file),
                    )
                    proxy = TlsWebSocketProxy(cfg)
                    await proxy.start()
                    p = proxy.bound_port
                    c_ctx = ssl.create_default_context(cafile=str(cert))
                    async with websockets.connect(f'wss://127.0.0.1:{p}/voice', ssl=c_ctx, ping_interval=None) as ws:
                        with self.assertRaises(websockets.exceptions.ConnectionClosed):
                            await asyncio.wait_for(ws.recv(), timeout=2.0)
                    await asyncio.sleep(0.05)
                    self.assertTrue(proxy.is_expired())
                    await proxy.close()

                    # Restarting with the same elapsed expiry file must refuse to bind
                    proxy2 = TlsWebSocketProxy(cfg)
                    with self.assertRaises(RuntimeError) as rerr:
                        await proxy2.start()
                    self.assertEqual(str(rerr.exception), 'pilot_expiry_elapsed')

        asyncio.run(run())

    def test_deny_devices_file_rejects_and_drops_only_target_device(self):
        async def run():
            async def upstream_handler(ws):
                try:
                    await ws.send('ready')
                    async for msg in ws:
                        await ws.send(f'echo:{msg}')
                except websockets.exceptions.ConnectionClosed:
                    pass

            with tempfile.TemporaryDirectory() as td:
                td_path = Path(td)
                cert, key = _generate_self_signed_cert(td_path)
                deny_file = td_path / 'deny.txt'
                async with websockets.serve(upstream_handler, '127.0.0.1', 0) as upstream:
                    up_port = upstream.sockets[0].getsockname()[1]
                    cfg = ProxyConfig(
                        host='127.0.0.1', port=0,
                        upstream_host='127.0.0.1', upstream_port=up_port,
                        cert_path=str(cert), key_path=str(key),
                        deny_devices_file=str(deny_file),
                    )
                    proxy = TlsWebSocketProxy(cfg)
                    await proxy.start()
                    p = proxy.bound_port
                    c_ctx = ssl.create_default_context(cafile=str(cert))
                    hdr_01 = {'X-Nemo-Device-Id': 'deskbot-01'}
                    hdr_04 = {'X-Nemo-Device-Id': 'deskbot-04'}

                    async with websockets.connect(
                        f'wss://127.0.0.1:{p}/voice', ssl=c_ctx,
                        additional_headers=hdr_01, ping_interval=None,
                    ) as ws01, websockets.connect(
                        f'wss://127.0.0.1:{p}/voice', ssl=c_ctx,
                        additional_headers=hdr_04, ping_interval=None,
                    ) as ws04:
                        self.assertEqual(await ws01.recv(), 'ready')
                        self.assertEqual(await ws04.recv(), 'ready')

                        # Deny ONLY deskbot-01 and trigger reload_cert (SIGHUP handler).
                        deny_file.write_text('deskbot-01\n', encoding='utf-8')
                        self.assertTrue(proxy.reload_cert())

                        with self.assertRaises(websockets.exceptions.ConnectionClosed):
                            await asyncio.wait_for(ws01.recv(), timeout=2.0)

                        # Unrelated device stays connected and functional.
                        await ws04.send('alive')
                        self.assertEqual(await asyncio.wait_for(ws04.recv(), timeout=2.0), 'echo:alive')

                    # New connection from denied device receives 503.
                    with self.assertRaises(Exception) as exc_ctx:
                        async with websockets.connect(
                            f'wss://127.0.0.1:{p}/voice', ssl=c_ctx,
                            additional_headers=hdr_01, ping_interval=None,
                        ):
                            pass
                    self.assertIn('503', str(exc_ctx.exception))

                    # Removing deny file restores access immediately.
                    deny_file.unlink()
                    async with websockets.connect(
                        f'wss://127.0.0.1:{p}/voice', ssl=c_ctx,
                        additional_headers=hdr_01, ping_interval=None,
                    ) as ws01_back:
                        self.assertEqual(await ws01_back.recv(), 'ready')

                    await proxy.close()

        asyncio.run(run())


if __name__ == '__main__':
    unittest.main()
