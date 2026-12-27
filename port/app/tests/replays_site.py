#!/usr/bin/env python3
"""A site for replays_curl_test: a proxy that answers for net.ourtaiko.org itself and never goes further.

  replays_site.py <certificate> <another nobody trusts> <file for the port>
"""
import gzip, json, os, socket, ssl, sys, threading, time

SONG = "7" * 32
ROW = dict(id="made-up", userId="nobody", songId=SONG, course="Oni", side="single", title="T", subtitle="", nickname="N", difficultyId=1,
           score=1, level=1, good=1, ok=0, bad=0, max_combo=1, ClearStatus=1, isLatest=True, submittedAt="2026-12-25T00:00:00Z")
PAGE = json.dumps(dict(items=[ROW] * 20, total=40, pageSize=20)).encode()
RECORD = json.dumps(dict(score=ROW, replay=dict(version=1, audio_offset_ms=0, visual_offset_ms=0,
                                                inputs=[[i * 10.123456789, i % 4] for i in range(100000)]))).encode()
LISTS = json.dumps(dict(sources=[dict(id="fanmade", name="Fanmade", catalog=dict(categories=[], playlists=[], genreFrame=10, danVersion=1, charts=[
    dict(id="1", title="T", difficulties=[dict(id=1, course="Oni", side="single", level=1)])]))])).encode()

trouble = ("", 0)  # what becomes of new connections, and until when
def now(): return trouble[0] if time.time() < trouble[1] else ""


def tls(name):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(name + ".pem", name + ".key")
    return context


def reply(s, body, extra="", status="200 OK", length=None):
    s.sendall(f"HTTP/1.1 {status}\r\nContent-Length: {len(body) if length is None else length}\r\n{extra}\r\n".encode() + body)


def endless(s, seconds):
    """A body that never ends, as fast as it is taken or a byte at a time."""
    s.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
    until = time.time() + 60
    while time.time() < until:
        s.sendall(b"1\r\n \r\n" if seconds else b"10000\r\n" + b" " * 65536 + b"\r\n")
        time.sleep(seconds)


def answer(s, path):
    """False when the connection is over."""
    global trouble
    if "parts=catalog" in path: reply(s, LISTS)
    elif path.endswith("/replay"): reply(s, gzip.compress(RECORD), "Content-Encoding: gzip\r\n")
    elif "/replays?" not in path: reply(s, b"{}", status="404 Not Found")
    else:
        what = int(path.split("page=")[1].split("&")[0])
        if what == 1: reply(s, PAGE)
        elif what == 2: reply(s, gzip.compress(PAGE), "Content-Encoding: gzip\r\n")
        elif what == 3: reply(s, PAGE, length=len(PAGE) + 10); return False                            # all of it, but it said more
        elif what == 4: s.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n%x\r\n" % len(PAGE) + PAGE); return False
        elif what == 5: endless(s, 0)
        elif what == 6: reply(s, gzip.compress(b" " * (100 << 20), 1), "Content-Encoding: gzip\r\n")   # small only on its way
        elif what == 7: endless(s, 0.2)
        elif what == 8: time.sleep(60)
        elif what == 9: return False
        elif what == 10: reply(s, b"<html>", status="503 Service Unavailable")
        elif what == 11: reply(s, b"", "Location: https://net.ourtaiko.org/elsewhere\r\n", status="302 Found")
        elif what == 12: reply(s, gzip.compress(PAGE)[:-20], "Content-Encoding: gzip\r\n")
        else:
            trouble = {20: "bad", 21: "noise", 22: "gone"}[what], time.time() + 4
            reply(s, PAGE, "Connection: close\r\n")
            return False
    return True


def lines(s):
    data = b""
    while b"\r\n\r\n" not in data:
        more = s.recv(4096)
        if not more: return None
        data += more
    return data.decode("latin-1").split("\r\n")


def serve(s, good, bad):
    try:
        if not lines(s): return
        s.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
        if now() == "noise":
            s.recv(4096)
            s.sendall(b"nothing like it\r\n")
            return
        s = (bad if now() == "bad" else good).wrap_socket(s, server_side=True)
        while True:
            request = lines(s)
            if not request or not answer(s, request[0].split(" ")[1]): return
    except OSError:
        pass
    finally:
        s.close()


def listen(port):
    listener = socket.create_server(("127.0.0.1", port))
    listener.settimeout(0.05)
    return listener


listener = listen(0)
port = listener.getsockname()[1]
contexts = tls(sys.argv[1]), tls(sys.argv[2])
with open(sys.argv[3] + ".tmp", "w") as f: f.write(str(port))
os.replace(sys.argv[3] + ".tmp", sys.argv[3])
while True:
    if now() == "gone":
        listener.close()
        while now(): time.sleep(0.05)
        listener = listen(port)
    try: s = listener.accept()[0]
    except socket.timeout: continue
    s.settimeout(None)
    threading.Thread(target=serve, args=(s, *contexts), daemon=True).start()
