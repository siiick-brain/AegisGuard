"""Loopback TCP proxy that adds latency and loss-like stalls in both directions."""

import argparse
import asyncio
import time
from random import Random

from tools.cheatsim.fixtures import address

# TCP retransmits a lost segment, so loss shows up as a stall of about one
# retransmission timeout on that segment and everything queued behind it.
RETRANSMIT_SECONDS = 0.2


async def pipe(reader: asyncio.StreamReader, writer: asyncio.StreamWriter,
               delay: float, loss_percent: float, rng: Random) -> None:
    queue: asyncio.Queue[tuple[float, bytes]] = asyncio.Queue()

    async def deliver() -> None:
        while True:
            due, data = await queue.get()
            if not data:
                break
            await asyncio.sleep(max(0.0, due - time.monotonic()))
            writer.write(data)
            await writer.drain()
        writer.close()

    sender = asyncio.create_task(deliver())
    last_due = 0.0
    try:
        while data := await reader.read(65536):
            stall = RETRANSMIT_SECONDS if rng.random() * 100 < loss_percent else 0.0
            last_due = max(last_due, time.monotonic() + delay + stall)
            queue.put_nowait((last_due, data))
    except ConnectionError:
        pass
    queue.put_nowait((last_due, b""))
    await sender


async def serve(listen_port: int, target_port: int, delay_ms: int, loss_percent: float, seed: int) -> None:
    rng = Random(seed)

    async def handle(client_reader: asyncio.StreamReader, client_writer: asyncio.StreamWriter) -> None:
        server_reader, server_writer = await asyncio.open_connection("127.0.0.1", target_port)
        await asyncio.gather(
            pipe(client_reader, server_writer, delay_ms / 1000, loss_percent, rng),
            pipe(server_reader, client_writer, delay_ms / 1000, loss_percent, rng),
            return_exceptions=True,
        )

    server = await asyncio.start_server(handle, "127.0.0.1", listen_port)
    async with server:
        await server.serve_forever()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--listen-port", type=int, required=True)
    parser.add_argument("--target-port", type=int, required=True)
    parser.add_argument("--target-host", default="127.0.0.1")
    parser.add_argument("--delay-ms", type=int, default=0, help="added to each direction")
    parser.add_argument("--loss-percent", type=float, default=0.0)
    parser.add_argument("--seed", type=int, default=0)
    options = parser.parse_args()
    if not address(options.target_host).is_loopback:
        parser.error("the proxy only forwards to a loopback address")
    if not 0 <= options.delay_ms <= 500 or not 0 <= options.loss_percent <= 100:
        parser.error("delay must be 0 to 500 ms and loss 0 to 100 percent")
    asyncio.run(serve(options.listen_port, options.target_port, options.delay_ms,
                      options.loss_percent, options.seed))


if __name__ == "__main__":
    main()
