#!/usr/bin/env python3
import asyncio
import json
import os
import random
import ssl
import subprocess
from dataclasses import dataclass, field
from typing import Dict, Optional, Set, Tuple

TLS_PORT = 5543
UDP_PORT = 5544
STREAM_LIMIT = 4 * 1024 * 1024
READ_TIMEOUT = 12.0

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
CERT_FILE = os.path.join(BASE_DIR, "cert.pem")
KEY_FILE = os.path.join(BASE_DIR, "key.pem")


@dataclass
class ClientSession:
    client_id: str
    name: str
    writer: asyncio.StreamWriter
    udp_pub: Optional[Tuple[str, int]] = None
    udp_lan: Optional[Tuple[str, int]] = None
    pending_outgoing: Optional[str] = None
    active_peer: Optional[str] = None
    waiting_callers: Set[str] = field(default_factory=set)

    async def send_json(self, obj: dict) -> bool:
        try:
            line = (json.dumps(obj, separators=(",", ":")) + "\n").encode("utf-8")
            self.writer.write(line)
            await self.writer.drain()
            return True
        except Exception:
            return False


CLIENTS: Dict[str, ClientSession] = {}


def ensure_self_signed_cert() -> None:
    if os.path.exists(CERT_FILE) and os.path.exists(KEY_FILE):
        return
    subprocess.run(
        [
            "openssl", "req", "-x509", "-newkey", "rsa:2048",
            "-keyout", KEY_FILE, "-out", CERT_FILE,
            "-days", "3650", "-nodes",
            "-subj", "/CN=RemoteDesk",
        ],
        check=True,
    )


def generate_unique_id() -> str:
    while True:
        cid = f"{random.randint(100000000, 999999999)}"
        if cid not in CLIENTS:
            return cid


class UdpDiscoveryProtocol(asyncio.DatagramProtocol):
    def datagram_received(self, data: bytes, addr: Tuple[str, int]) -> None:
        try:
            text = data.decode("utf-8", errors="ignore").strip()
            parts = text.split()
            if len(parts) >= 4 and parts[0] == "HELLO":
                cid = parts[1]
                lan_ip = parts[2]
                lan_port = int(parts[3])
                sess = CLIENTS.get(cid)
                if sess:
                    sess.udp_pub = (addr[0], addr[1])
                    sess.udp_lan = (lan_ip, lan_port)
        except Exception:
            pass


async def handle_client(reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> None:
    sess: Optional[ClientSession] = None
    try:
        raw = await asyncio.wait_for(reader.readline(), timeout=READ_TIMEOUT)
        if not raw:
            return
        reg = json.loads(raw.decode("utf-8", errors="ignore"))
        if reg.get("type") != "register":
            return

        req_id = str(reg.get("id", ""))
        if len(req_id) == 9 and req_id.isdigit():
            old_sess = CLIENTS.get(req_id)
            if old_sess is not None and old_sess.writer is not writer:
                try:
                    old_sess.writer.close()
                except Exception:
                    pass
            cid = req_id
        else:
            cid = generate_unique_id()

        name = str(reg.get("name", "PC"))[:64]
        sess = ClientSession(client_id=cid, name=name, writer=writer)
        CLIENTS[cid] = sess
        await sess.send_json({"type": "registered", "id": cid})

        while True:
            raw_line = await asyncio.wait_for(reader.readline(), timeout=READ_TIMEOUT)
            if not raw_line:
                break
            try:
                msg = json.loads(raw_line.decode("utf-8", errors="ignore"))
            except Exception:
                continue

            mtype = msg.get("type")
            if mtype == "ping":
                continue

            target_id = str(msg.get("target", ""))
            target = CLIENTS.get(target_id) if target_id else None

            if mtype == "connect":
                if not target or target_id == sess.client_id:
                    await sess.send_json({"type": "connect_error", "target": target_id})
                    continue
                sess.pending_outgoing = target_id
                target.waiting_callers.add(sess.client_id)
                await target.send_json({
                    "type": "connect_req",
                    "from": sess.client_id,
                    "name": sess.name,
                    "udp": list(sess.udp_pub) if sess.udp_pub else ["", 0],
                    "lan": list(sess.udp_lan) if sess.udp_lan else ["", 0],
                    "reconnect": "1" if msg.get("reconnect") else "0",
                })

            elif mtype == "connect_accept":
                sess.waiting_callers.discard(target_id)
                if not target or target.pending_outgoing != sess.client_id:
                    await sess.send_json({"type": "host_cancelled", "target": target_id})
                    continue
                target.pending_outgoing = None
                target.active_peer = sess.client_id
                sess.active_peer = target_id
                await sess.send_json({"type": "host_started", "target": target_id})
                await target.send_json({
                    "type": "connect_accepted",
                    "target": sess.client_id,
                    "name": sess.name,
                    "udp": list(sess.udp_pub) if sess.udp_pub else ["", 0],
                    "lan": list(sess.udp_lan) if sess.udp_lan else ["", 0],
                })

            elif mtype == "connect_reject":
                sess.waiting_callers.discard(target_id)
                if target and target.pending_outgoing == sess.client_id:
                    target.pending_outgoing = None
                    await target.send_json({"type": "connect_rejected", "target": sess.client_id})

            elif mtype == "relay_open":
                if target:
                    await target.send_json({"type": "relay_incoming", "from": sess.client_id})
                    await sess.send_json({"type": "relay_ready", "target": target_id})

            elif mtype == "disconnect":
                if sess.pending_outgoing == target_id:
                    sess.pending_outgoing = None
                if sess.active_peer == target_id:
                    sess.active_peer = None
                if target:
                    target.waiting_callers.discard(sess.client_id)
                    if target.active_peer == sess.client_id:
                        target.active_peer = None
                    await target.send_json({"type": "disconnect", "from": sess.client_id})

            elif mtype in ("frame", "input", "host_mouse", "quality", "chat"):
                if target:
                    msg["from"] = sess.client_id
                    await target.send_json(msg)

    except Exception:
        pass
    finally:
        if sess:
            CLIENTS.pop(sess.client_id, None)
            if sess.pending_outgoing:
                t = CLIENTS.get(sess.pending_outgoing)
                if t:
                    t.waiting_callers.discard(sess.client_id)
                    await t.send_json({"type": "disconnect", "from": sess.client_id})
            for caller_id in list(sess.waiting_callers):
                c = CLIENTS.get(caller_id)
                if c and c.pending_outgoing == sess.client_id:
                    c.pending_outgoing = None
                    await c.send_json({"type": "connect_error", "target": sess.client_id})
            if sess.active_peer:
                p = CLIENTS.get(sess.active_peer)
                if p:
                    if p.active_peer == sess.client_id:
                        p.active_peer = None
                    await p.send_json({"type": "peer_lost", "from": sess.client_id})
        try:
            writer.close()
            await writer.wait_closed()
        except Exception:
            pass


async def main() -> None:
    ensure_self_signed_cert()
    ssl_ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ssl_ctx.load_cert_chain(certfile=CERT_FILE, keyfile=KEY_FILE)

    loop = asyncio.get_running_loop()
    udp_transport, _ = await loop.create_datagram_endpoint(
        UdpDiscoveryProtocol,
        local_addr=("0.0.0.0", UDP_PORT),
    )
    tcp_server = await asyncio.start_server(
        handle_client,
        host="0.0.0.0",
        port=TLS_PORT,
        ssl=ssl_ctx,
        limit=STREAM_LIMIT,
    )

    print(f"RemoteDesk signaling/relay listening on TLS:{TLS_PORT} and UDP:{UDP_PORT}")
    try:
        async with tcp_server:
            await tcp_server.serve_forever()
    finally:
        udp_transport.close()


if __name__ == "__main__":
    asyncio.run(main())
