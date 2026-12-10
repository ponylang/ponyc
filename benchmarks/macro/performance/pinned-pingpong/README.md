# pinned-pingpong

Measures round trips between a pinned actor and an unpinned one.

`Main` pins itself, then sends `ping` to an unpinned `Peer`, which answers with `pong`. Each round trip moves work from the pinned actor thread to a scheduler thread and back. The program prints the total time and the time per round trip.

## Building

```bash
cd build/release
./ponyc -b pinned-pingpong ../../benchmarks/macro/performance/pinned-pingpong
```

## Running

```bash
./pinned-pingpong --round-trips 100000 --ponymaxthreads 1
```

## Options

| Flag | Default | Description |
|------|---------|-------------|
| `--round-trips` | 100000 | Number of round trips |

One scheduler thread is enough: the peer is the only unpinned actor that runs.

## Output

```text
round-trips,100000,ns,63467109,ns-per-round-trip,634
```
