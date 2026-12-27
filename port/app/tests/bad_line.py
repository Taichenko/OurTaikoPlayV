#!/usr/bin/env python3
"""A bad way to a server on this machine, for one player's game: what goes through it is late, by another amount each time,
and now and then held up as a lost packet holds up a connection until it is sent again. Nothing overtakes anything else.

    bad_line.py <the server's port> [--late MS] [--jitter MS] [--lost PERCENT] [--seed N]

It prints two ports: the way itself, and one that takes orders, a line each:
    cut SEC     every connection breaks, and none is made for so long
    quiet SEC   nothing arrives any more, either way, and nobody is told: what was on its way comes afterwards
"""
import argparse, asyncio, random, time

RESENT = .25  # what a lost packet costs, s

args = argparse.ArgumentParser()
args.add_argument("server", type=int)
args.add_argument("--late", type=float, default=0)
args.add_argument("--jitter", type=float, default=0)
args.add_argument("--lost", type=float, default=0)
args.add_argument("--seed", type=int, default=1)
args = args.parse_args()
luck = random.Random(args.seed)
shut_until = quiet_until = 0.0
lines = set()

async def carry(reader, writer):
    queue, last = asyncio.Queue(), 0.0
    async def deliver():
        while (item := await queue.get()) is not None:
            at, data = item
            while (left := max(at, quiet_until) - time.monotonic()) > 0: await asyncio.sleep(left)
            writer.write(data)
            await writer.drain()
        writer.close()
    delivering = asyncio.ensure_future(deliver())
    try:
        while data := await reader.read(16384):
            last = max(last, time.monotonic() + (args.late + luck.uniform(0, args.jitter)) / 1000 + (RESENT if luck.random() * 100 < args.lost else 0))
            queue.put_nowait((last, data))
        queue.put_nowait(None)
        await delivering
    finally:
        delivering.cancel()

async def line(reader, writer):
    if time.monotonic() < shut_until: return writer.transport.abort()
    try: far_reader, far_writer = await asyncio.open_connection("127.0.0.1", args.server)
    except OSError: return writer.transport.abort()
    both = (writer.transport, far_writer.transport)
    lines.add(both)
    ways = [asyncio.ensure_future(carry(reader, far_writer)), asyncio.ensure_future(carry(far_reader, writer))]
    await asyncio.wait(ways, return_when=asyncio.FIRST_COMPLETED)
    for way in ways: way.cancel()
    for end in both: end.abort()
    lines.discard(both)

async def orders(reader, writer):
    global shut_until, quiet_until
    while order := (await reader.readline()).split():
        until = time.monotonic() + float(order[1])
        if order[0] == b"cut":
            shut_until = until
            for both in list(lines):
                for end in both: end.abort()
        elif order[0] == b"quiet": quiet_until = until
        writer.write(b"done\n")
    writer.close()

async def main():
    servers = [await asyncio.start_server(who, "127.0.0.1", 0) for who in (line, orders)]
    print(*(s.sockets[0].getsockname()[1] for s in servers), flush=True)
    await asyncio.gather(*(s.serve_forever() for s in servers))

asyncio.run(main())
