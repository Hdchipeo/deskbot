#!/usr/bin/env python3
"""Minimal audited TLS-terminating WebSocket reverse proxy for Nemo Direct Pilot.

Exposes ONLY exact path ``/voice`` with ``GET`` + ``Upgrade: websocket`` over
TLSv1.2+ (AEAD ciphers only, compression disabled) and forwards transparently
to a loopback-bound Nemo Voice Gateway. All other paths (/healthz,
/internal/voice-dsp-preview, /, etc.) receive an immediate 404 without
contacting the upstream Gateway.

Optional public-exposure hardening (env vars, defaults preserve P1 LAN behavior):
  - ``NEMO_PROXY_ALLOWED_HOSTS``: comma-separated Host allowlist (404 otherwise).
  - ``NEMO_PROXY_REQUIRE_AUTH=1``: require ``Authorization: Bearer <>=24 chars>`` (401 otherwise).
  - ``NEMO_PROXY_ALLOWED_DEVICES``: comma-separated ``X-Nemo-Device-Id`` allowlist (403 otherwise).
  - ``NEMO_PROXY_MAX_CONNS_PER_IP``: max simultaneous conns per client IP (429 otherwise).
  - ``NEMO_PROXY_RATE_LIMIT_PER_MIN``: sliding 60s connection limit per IP (0 = off; 429 otherwise).
  - ``NEMO_PROXY_IDLE_TIMEOUT_S``: bidirectional relay idle timeout (0 = off).
  - ``NEMO_PROXY_EXPIRY_FILE``: persistent JSON expiry file (max 48h window, fail-closed).
  - ``SIGHUP`` reloads TLS cert/key in-place without dropping active sessions.

Never logs Authorization headers, bearer tokens, or query strings.
"""
from __future__ import annotations

import argparse
import asyncio
from collections import deque
from dataclasses import dataclass
import json
import logging
import os
from pathlib import Path
import signal
import ssl
import sys
import time

log = logging.getLogger('nemo_tls_proxy')

MAX_HEADER_BYTES = 16384
HEADER_TIMEOUT_S = 10.0
UPSTREAM_CONNECT_TIMEOUT_S = 5.0
RELAY_BUF_BYTES = 65536
RATE_WINDOW_S = 60.0
MAX_TRACKED_IPS = 1024
MIN_BEARER_TOKEN_LEN = 24
MAX_EXPIRY_WINDOW_S = 48.0 * 3600.0
STRICT_TLS12_CIPHERS = 'ECDHE+AESGCM:ECDHE+CHACHA20:DHE+AESGCM'


def _parse_csv(raw: str) -> tuple[str, ...]:
    return tuple(item.strip().lower() for item in raw.split(',') if item.strip())


def write_expiry_file(path: str | Path, hours: float, hostname: str) -> dict:
    """Persist a bounded pilot expiry timestamp (0 < hours <= 48) atomically."""
    if not (0.0 < hours <= 48.0):
        raise ValueError('expiry hours must be in (0, 48]')
    now = time.time()
    duration_s = round(hours * 3600.0, 3)
    record = {
        'hostname': str(hostname).strip().lower(),
        'created_at': round(now, 3),
        'expires_at': round(now + duration_s, 3),
        'max_hours': round(hours, 6),
    }
    dst = Path(path)
    dst.parent.mkdir(parents=True, exist_ok=True)
    tmp = dst.with_suffix(dst.suffix + '.tmp')
    tmp.write_text(json.dumps(record, indent=2) + '\n', encoding='utf-8')
    os.chmod(tmp, 0o600)
    os.replace(tmp, dst)
    os.chmod(dst, 0o600)
    return record


def load_expiry_epoch(path: str | Path, max_window_s: float = MAX_EXPIRY_WINDOW_S) -> float:
    """Read and validate persistent pilot expiry file; fails closed on any error."""
    p = Path(path)
    if not p.is_file():
        raise ValueError(f'expiry file missing: {p}')
    try:
        data = json.loads(p.read_text(encoding='utf-8'))
    except Exception as exc:
        raise ValueError(f'expiry file unreadable or invalid JSON: {type(exc).__name__}') from exc
    if not isinstance(data, dict):
        raise ValueError('expiry file root must be a JSON object')
    created_at = data.get('created_at')
    expires_at = data.get('expires_at')
    if not isinstance(created_at, (int, float)) or not isinstance(expires_at, (int, float)):
        raise ValueError('expiry file missing numeric created_at/expires_at')
    if isinstance(created_at, bool) or isinstance(expires_at, bool):
        raise ValueError('expiry file timestamps cannot be booleans')
    if expires_at <= created_at:
        raise ValueError('expiry file has expires_at <= created_at')
    if (expires_at - created_at) > (max_window_s + 60.0):
        raise ValueError('expiry file window exceeds 48h cap')
    return float(expires_at)


@dataclass(frozen=True)
class ProxyConfig:
    host: str
    port: int
    upstream_host: str
    upstream_port: int
    cert_path: str
    key_path: str
    max_conns: int = 8
    header_timeout_s: float = HEADER_TIMEOUT_S
    allowed_path: str = '/voice'
    allowed_hosts: tuple[str, ...] = ()
    require_auth_header: bool = False
    allowed_devices: tuple[str, ...] = ()
    max_conns_per_ip: int = 8
    rate_limit_per_min: int = 0
    idle_timeout_s: float = 0.0
    expiry_file: str = ''
    bind_retry_s: float = 0.0
    deny_devices_file: str = ''

    @staticmethod
    def from_env() -> 'ProxyConfig':
        return ProxyConfig(
            host=os.environ.get('NEMO_PROXY_HOST', '192.168.1.7').strip(),
            port=int(os.environ.get('NEMO_PROXY_PORT', '8443')),
            upstream_host=os.environ.get('NEMO_PROXY_UPSTREAM_HOST', '127.0.0.1').strip(),
            upstream_port=int(os.environ.get('NEMO_PROXY_UPSTREAM_PORT', '8081')),
            cert_path=os.environ['NEMO_PROXY_CERT'].strip(),
            key_path=os.environ['NEMO_PROXY_KEY'].strip(),
            max_conns=max(1, min(64, int(os.environ.get('NEMO_PROXY_MAX_CONNS', '8')))),
            allowed_hosts=_parse_csv(os.environ.get('NEMO_PROXY_ALLOWED_HOSTS', '')),
            require_auth_header=os.environ.get('NEMO_PROXY_REQUIRE_AUTH', '').strip() in ('1', 'true', 'yes'),
            allowed_devices=_parse_csv(os.environ.get('NEMO_PROXY_ALLOWED_DEVICES', '')),
            max_conns_per_ip=max(1, min(64, int(os.environ.get('NEMO_PROXY_MAX_CONNS_PER_IP', '8')))),
            rate_limit_per_min=max(0, min(600, int(os.environ.get('NEMO_PROXY_RATE_LIMIT_PER_MIN', '0')))),
            idle_timeout_s=max(0.0, float(os.environ.get('NEMO_PROXY_IDLE_TIMEOUT_S', '0'))),
            expiry_file=os.environ.get('NEMO_PROXY_EXPIRY_FILE', '').strip(),
            bind_retry_s=max(0.0, min(300.0, float(os.environ.get('NEMO_PROXY_BIND_RETRY_S', '0')))),
            deny_devices_file=os.environ.get('NEMO_PROXY_DENY_DEVICES_FILE', '').strip(),
        )


def _load_denied_devices(path: str) -> set[str]:
    """Load device IDs from an optional fault-injection deny file (empty if absent)."""
    if not path:
        return set()
    p = Path(path)
    if not p.is_file():
        return set()
    try:
        out = set()
        for raw in p.read_text(encoding='utf-8').splitlines():
            line = raw.strip().lower()
            if line and not line.startswith('#'):
                out.add(line)
        return out
    except Exception:
        return set()


def extract_device_id(raw_header: bytes) -> str:
    """Extract normalized X-Nemo-Device-Id header without logging secrets."""
    try:
        text = raw_header.decode('iso-8859-1')
    except Exception:
        return ''
    for line in text.split('\r\n')[1:]:
        if ':' not in line:
            continue
        name, value = line.split(':', 1)
        if name.strip().lower() == 'x-nemo-device-id':
            return value.strip().lower()
    return ''


def build_ssl_context(cert_path: str, key_path: str) -> ssl.SSLContext:
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.options |= ssl.OP_NO_COMPRESSION
    ctx.set_ciphers(STRICT_TLS12_CIPHERS)
    ctx.load_cert_chain(certfile=cert_path, keyfile=key_path)
    return ctx


def parse_upgrade_request(
    raw_header: bytes,
    allowed_path: str = '/voice',
    allowed_hosts: tuple[str, ...] = (),
    require_auth_header: bool = False,
    allowed_devices: tuple[str, ...] = (),
) -> tuple[bool, str, str]:
    """Validate the initial HTTP/1.1 WebSocket upgrade header.

    Returns ``(allowed, sanitized_path, reason)``.
    """
    try:
        text = raw_header.decode('iso-8859-1')
    except Exception:
        return False, '-', 'decode_error'
    lines = text.split('\r\n')
    if not lines or not lines[0]:
        return False, '-', 'empty_request'
    parts = lines[0].split(' ')
    if len(parts) != 3:
        return False, '-', 'malformed_request_line'
    method, target, version = parts
    # Strip query string from logged path (never log query params / tokens).
    path_only = target.split('?', 1)[0][:64]
    if method != 'GET':
        return False, path_only, 'method_not_allowed'
    if version not in ('HTTP/1.1', 'HTTP/1.0'):
        return False, path_only, 'bad_http_version'
    # Require exact path match (no query string allowed on /voice).
    if target != allowed_path:
        return False, path_only, 'path_denied'

    upgrade_ws = False
    conn_upgrade = False
    host_val = ''
    auth_ok = False
    device_val = ''
    for line in lines[1:]:
        if not line:
            continue
        if ':' not in line:
            return False, path_only, 'malformed_header'
        name, value = line.split(':', 1)
        lname = name.strip().lower()
        sval = value.strip()
        lval = sval.lower()
        if lname == 'upgrade' and lval == 'websocket':
            upgrade_ws = True
        elif lname == 'connection' and 'upgrade' in [tok.strip() for tok in lval.split(',')]:
            conn_upgrade = True
        elif lname == 'host':
            host_val = lval
        elif lname == 'authorization':
            if sval.startswith('Bearer ') and len(sval[7:].strip()) >= MIN_BEARER_TOKEN_LEN:
                auth_ok = True
        elif lname == 'x-nemo-device-id':
            device_val = lval

    if allowed_hosts:
        allowed_hosts_norm = {h.strip().lower() for h in allowed_hosts if h.strip()}
        if not host_val or host_val not in allowed_hosts_norm:
            return False, path_only, 'host_denied'
    if not (upgrade_ws and conn_upgrade):
        return False, path_only, 'missing_ws_upgrade'
    if require_auth_header and not auth_ok:
        return False, path_only, 'auth_missing'
    if allowed_devices:
        allowed_dev_norm = {d.strip().lower() for d in allowed_devices if d.strip()}
        if not device_val or device_val not in allowed_dev_norm:
            return False, path_only, 'device_denied'
    return True, path_only, 'ok'


class TlsWebSocketProxy:
    def __init__(self, cfg: ProxyConfig):
        self.cfg = cfg
        self.ssl_ctx = build_ssl_context(cfg.cert_path, cfg.key_path)
        self._sem = asyncio.Semaphore(cfg.max_conns)
        self._server: asyncio.AbstractServer | None = None
        self._conn_seq = 0
        self._ip_active: dict[str, int] = {}
        self._ip_hits: dict[str, deque[float]] = {}
        self._expires_at: float | None = None
        self._expired_event = asyncio.Event()
        self._expiry_task: asyncio.Task | None = None
        self._active_writers: set[asyncio.StreamWriter] = set()
        self._writer_devices: dict[asyncio.StreamWriter, str] = {}

    def is_expired(self) -> bool:
        return self._expires_at is not None and time.time() >= self._expires_at

    def reload_cert(self) -> bool:
        """Reload TLS cert/key in-place and enforce per-device fault-injection drops."""
        ok = False
        try:
            self.ssl_ctx.load_cert_chain(certfile=self.cfg.cert_path, keyfile=self.cfg.key_path)
            log.info('reloaded TLS certificate from %s', self.cfg.cert_path)
            ok = True
        except Exception as exc:
            log.error('failed to reload TLS certificate (keeping active cert): %s', type(exc).__name__)
        denied = _load_denied_devices(self.cfg.deny_devices_file)
        if denied:
            closed_by_dev: dict[str, int] = {}
            for writer, dev in list(self._writer_devices.items()):
                if dev in denied:
                    closed_by_dev[dev] = closed_by_dev.get(dev, 0) + 1
                    try:
                        writer.close()
                    except Exception:
                        pass
            for dev, cnt in sorted(closed_by_dev.items()):
                log.warning('fault_injected_closed_active device=%s count=%d', dev, cnt)
        return ok

    def _allow_ip_rate(self, peer_ip: str, now: float) -> bool:
        limit = self.cfg.rate_limit_per_min
        if limit <= 0:
            return True
        cutoff = now - RATE_WINDOW_S
        # Bound memory under distributed scans by pruning stale entries first.
        if len(self._ip_hits) >= MAX_TRACKED_IPS and peer_ip not in self._ip_hits:
            stale = [ip for ip, dq in self._ip_hits.items() if not dq or dq[-1] < cutoff]
            for ip in stale:
                self._ip_hits.pop(ip, None)
            if len(self._ip_hits) >= MAX_TRACKED_IPS:
                return False
        dq = self._ip_hits.get(peer_ip)
        if dq is None:
            dq = deque()
            self._ip_hits[peer_ip] = dq
        while dq and dq[0] < cutoff:
            dq.popleft()
        if len(dq) >= limit:
            return False
        dq.append(now)
        return True

    async def _expiry_watchdog(self) -> None:
        assert self._expires_at is not None
        while True:
            remaining = self._expires_at - time.time()
            if remaining <= 0.0:
                break
            await asyncio.sleep(min(5.0, max(0.05, remaining)))
        log.warning('pilot expiry window reached; closing active connections and shutting down')
        self._expired_event.set()
        for writer in list(self._active_writers):
            try:
                writer.close()
            except Exception:
                pass
        await self.close()

    async def start(self) -> None:
        if self.cfg.expiry_file:
            expires_at = load_expiry_epoch(self.cfg.expiry_file)
            if time.time() >= expires_at:
                log.error('refusing to start: pilot expiry file %s already elapsed', self.cfg.expiry_file)
                raise RuntimeError('pilot_expiry_elapsed')
            self._expires_at = expires_at

        deadline = time.monotonic() + max(0.0, self.cfg.bind_retry_s)
        while True:
            try:
                self._server = await asyncio.start_server(
                    self._handle_client,
                    host=self.cfg.host,
                    port=self.cfg.port,
                    ssl=self.ssl_ctx,
                    reuse_address=True,
                    backlog=16,
                    ssl_handshake_timeout=self.cfg.header_timeout_s,
                )
                break
            except OSError as exc:
                if time.monotonic() >= deadline:
                    raise
                log.warning('bind %s:%d failed (%s); retrying in 1.0s', self.cfg.host, self.cfg.port, exc)
                await asyncio.sleep(1.0)
        if self._expires_at is not None:
            self._expiry_task = asyncio.create_task(self._expiry_watchdog())
        addrs = [str(s.getsockname()) for s in (self._server.sockets or [])]
        exp_rem = f'{max(0.0, self._expires_at - time.time()):.0f}s' if self._expires_at is not None else 'none'
        log.info(
            'listening on %s -> %s:%d (allowed_path=%s max_conns=%d max_per_ip=%d rate_per_min=%d idle_s=%.0f hosts=%d auth_req=%d devs=%d expiry_in=%s)',
            addrs,
            self.cfg.upstream_host,
            self.cfg.upstream_port,
            self.cfg.allowed_path,
            self.cfg.max_conns,
            self.cfg.max_conns_per_ip,
            self.cfg.rate_limit_per_min,
            self.cfg.idle_timeout_s,
            len(self.cfg.allowed_hosts),
            1 if self.cfg.require_auth_header else 0,
            len(self.cfg.allowed_devices),
            exp_rem,
        )

    @property
    def bound_port(self) -> int:
        assert self._server and self._server.sockets
        return int(self._server.sockets[0].getsockname()[1])

    async def close(self) -> None:
        current = asyncio.current_task()
        if self._expiry_task is not None and self._expiry_task is not current:
            self._expiry_task.cancel()
            await asyncio.gather(self._expiry_task, return_exceptions=True)
            self._expiry_task = None
        if self._server is not None:
            srv, self._server = self._server, None
            srv.close()
            await srv.wait_closed()

    async def serve_forever(self) -> None:
        assert self._server is not None
        async with self._server:
            await self._server.serve_forever()

    async def _send_error(self, writer: asyncio.StreamWriter, status: str) -> None:
        resp = (
            f'HTTP/1.1 {status}\r\n'
            'Connection: close\r\n'
            'Content-Length: 0\r\n'
            '\r\n'
        ).encode('ascii')
        try:
            writer.write(resp)
            await asyncio.wait_for(writer.drain(), timeout=2.0)
        except Exception:
            pass

    async def _close_writer(self, writer: asyncio.StreamWriter | None) -> None:
        if writer is None:
            return
        self._active_writers.discard(writer)
        self._writer_devices.pop(writer, None)
        try:
            writer.close()
            await asyncio.wait_for(writer.wait_closed(), timeout=2.0)
        except Exception:
            pass

    async def _read_headers(self, reader: asyncio.StreamReader) -> bytes | None:
        buf = bytearray()
        deadline = time.monotonic() + self.cfg.header_timeout_s
        while len(buf) < MAX_HEADER_BYTES:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return None
            chunk = await asyncio.wait_for(
                reader.read(min(4096, MAX_HEADER_BYTES - len(buf))),
                timeout=remaining,
            )
            if not chunk:
                return None
            buf.extend(chunk)
            idx = buf.find(b'\r\n\r\n')
            if idx >= 0:
                return bytes(buf[:idx + 4])
        return None

    async def _pipe(
        self,
        src: asyncio.StreamReader,
        dst: asyncio.StreamWriter,
        activity: list[float],
    ) -> int:
        total = 0
        try:
            while True:
                data = await src.read(RELAY_BUF_BYTES)
                if not data:
                    break
                activity[0] = time.monotonic()
                dst.write(data)
                await dst.drain()
                total += len(data)
        except (ConnectionError, OSError, asyncio.CancelledError):
            pass
        finally:
            try:
                if dst.can_write_eof():
                    dst.write_eof()
            except Exception:
                pass
        return total

    async def _idle_watchdog(self, activity: list[float], timeout_s: float) -> None:
        while True:
            remaining = (activity[0] + timeout_s) - time.monotonic()
            if remaining <= 0:
                return
            await asyncio.sleep(min(remaining, max(0.05, timeout_s / 4.0)))

    async def _handle_client(self, c_reader: asyncio.StreamReader, c_writer: asyncio.StreamWriter) -> None:
        t0 = time.monotonic()
        self._conn_seq += 1
        cid = self._conn_seq
        peer_info = c_writer.get_extra_info('peername')
        peer_ip = peer_info[0] if isinstance(peer_info, tuple) and peer_info else str(peer_info)
        ssl_obj = c_writer.get_extra_info('ssl_object')
        tls_ver = ssl_obj.version() if ssl_obj else 'none'

        if self.is_expired():
            log.warning('conn=%d peer=%s rejected=pilot_expired', cid, peer_ip)
            await self._send_error(c_writer, '503 Service Unavailable')
            await self._close_writer(c_writer)
            return

        if not self._allow_ip_rate(peer_ip, t0):
            log.warning('conn=%d peer=%s rejected=rate_limit', cid, peer_ip)
            await self._send_error(c_writer, '429 Too Many Requests')
            await self._close_writer(c_writer)
            return

        cur_ip_conns = self._ip_active.get(peer_ip, 0)
        if cur_ip_conns >= self.cfg.max_conns_per_ip:
            log.warning('conn=%d peer=%s rejected=max_conns_per_ip', cid, peer_ip)
            await self._send_error(c_writer, '429 Too Many Requests')
            await self._close_writer(c_writer)
            return

        if self._sem.locked():
            log.warning('conn=%d peer=%s rejected=max_conns', cid, peer_ip)
            await self._send_error(c_writer, '503 Service Unavailable')
            await self._close_writer(c_writer)
            return

        self._ip_active[peer_ip] = cur_ip_conns + 1
        self._active_writers.add(c_writer)
        try:
            async with self._sem:
                up_writer: asyncio.StreamWriter | None = None
                bytes_in = 0
                bytes_out = 0
                path_log = '-'
                outcome = 'unknown'
                try:
                    raw_hdr = await self._read_headers(c_reader)
                    if raw_hdr is None:
                        outcome = 'header_timeout_or_oversize'
                        await self._send_error(c_writer, '400 Bad Request')
                        return
                    allowed, path_log, reason = parse_upgrade_request(
                        raw_hdr,
                        allowed_path=self.cfg.allowed_path,
                        allowed_hosts=self.cfg.allowed_hosts,
                        require_auth_header=self.cfg.require_auth_header,
                        allowed_devices=self.cfg.allowed_devices,
                    )
                    if not allowed:
                        outcome = f'denied:{reason}'
                        if reason in ('path_denied', 'host_denied'):
                            status = '404 Not Found'
                        elif reason == 'auth_missing':
                            status = '401 Unauthorized'
                        elif reason == 'device_denied':
                            status = '403 Forbidden'
                        else:
                            status = '400 Bad Request'
                        await self._send_error(c_writer, status)
                        return

                    device_id = extract_device_id(raw_hdr)
                    if device_id and device_id in _load_denied_devices(self.cfg.deny_devices_file):
                        outcome = 'denied:fault_injected'
                        await self._send_error(c_writer, '503 Service Unavailable')
                        return

                    up_t0 = time.monotonic()
                    try:
                        u_reader, up_writer = await asyncio.wait_for(
                            asyncio.open_connection(self.cfg.upstream_host, self.cfg.upstream_port),
                            timeout=UPSTREAM_CONNECT_TIMEOUT_S,
                        )
                    except Exception as exc:
                        outcome = f'upstream_connect_error:{type(exc).__name__}'
                        await self._send_error(c_writer, '502 Bad Gateway')
                        return
                    self._active_writers.add(up_writer)
                    if device_id:
                        self._writer_devices[c_writer] = device_id
                        self._writer_devices[up_writer] = device_id
                    upstream_ms = (time.monotonic() - up_t0) * 1000.0

                    up_writer.write(raw_hdr)
                    await asyncio.wait_for(up_writer.drain(), timeout=5.0)
                    bytes_in += len(raw_hdr)
                    log.info(
                        'conn=%d peer=%s tls=%s path=%s allowed=1 upstream_ms=%.2f',
                        cid, peer_ip, tls_ver, path_log, upstream_ms,
                    )

                    activity = [time.monotonic()]
                    t_c2u = asyncio.create_task(self._pipe(c_reader, up_writer, activity))
                    t_u2c = asyncio.create_task(self._pipe(u_reader, c_writer, activity))
                    tasks = {t_c2u, t_u2c}
                    t_idle = None
                    if self.cfg.idle_timeout_s > 0.0:
                        t_idle = asyncio.create_task(self._idle_watchdog(activity, self.cfg.idle_timeout_s))
                        tasks.add(t_idle)

                    done, pending = await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
                    for task in pending:
                        task.cancel()
                    results = await asyncio.gather(t_c2u, t_u2c, return_exceptions=True)
                    if t_idle is not None:
                        await asyncio.gather(t_idle, return_exceptions=True)
                    if isinstance(results[0], int):
                        bytes_in += results[0]
                    if isinstance(results[1], int):
                        bytes_out = results[1]
                    if self.is_expired():
                        outcome = 'pilot_expired'
                    elif t_idle is not None and t_idle in done:
                        outcome = 'idle_timeout'
                    else:
                        outcome = 'closed'
                except asyncio.TimeoutError:
                    outcome = 'timeout'
                except Exception as exc:
                    outcome = f'error:{type(exc).__name__}'
                finally:
                    elapsed_ms = (time.monotonic() - t0) * 1000.0
                    log.info(
                        'conn=%d peer=%s path=%s outcome=%s bytes_in=%d bytes_out=%d elapsed_ms=%.1f',
                        cid, peer_ip, path_log, outcome, bytes_in, bytes_out, elapsed_ms,
                    )
                    await self._close_writer(up_writer)
                    await self._close_writer(c_writer)
        finally:
            remaining = self._ip_active.get(peer_ip, 1) - 1
            if remaining <= 0:
                self._ip_active.pop(peer_ip, None)
            else:
                self._ip_active[peer_ip] = remaining


async def _amain() -> None:
    logging.basicConfig(
        level=os.environ.get('NEMO_PROXY_LOG_LEVEL', 'INFO').upper(),
        format='%(asctime)s %(levelname)s %(name)s %(message)s',
        stream=sys.stderr,
    )
    cfg = ProxyConfig.from_env()
    proxy = TlsWebSocketProxy(cfg)
    await proxy.start()

    stop = asyncio.Event()
    loop = asyncio.get_running_loop()
    for sig in (signal.SIGINT, signal.SIGTERM):
        loop.add_signal_handler(sig, stop.set)
    loop.add_signal_handler(signal.SIGHUP, proxy.reload_cert)

    stop_task = asyncio.create_task(stop.wait())
    exp_task = asyncio.create_task(proxy._expired_event.wait())
    done, pending = await asyncio.wait({stop_task, exp_task}, return_when=asyncio.FIRST_COMPLETED)
    for task in pending:
        task.cancel()
    await asyncio.gather(*pending, return_exceptions=True)
    await proxy.close()


def main(argv: list[str] | None = None) -> None:
    ap = argparse.ArgumentParser(add_help=True)
    ap.add_argument('--init-expiry', default='', help='Write persistent pilot expiry JSON file and exit')
    ap.add_argument('--hours', type=float, default=48.0, help='Expiry window in hours (0 < hours <= 48)')
    ap.add_argument('--hostname', default='', help='Hostname recorded in expiry metadata')
    ap.add_argument('--bind-retry-s', type=float, default=None, help='Retry bind for N seconds on post-boot interface delay')
    args = ap.parse_args(argv)
    if args.init_expiry:
        rec = write_expiry_file(args.init_expiry, args.hours, args.hostname)
        print(json.dumps(rec))
        return
    if args.bind_retry_s is not None:
        os.environ['NEMO_PROXY_BIND_RETRY_S'] = str(args.bind_retry_s)
    asyncio.run(_amain())


if __name__ == '__main__':
    main()
