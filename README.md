# Distributed Tick Store & Backtesting Engine

A C++20 system that stores market tick data in a compact columnar format and replays it
through trading strategies, on one machine or across a cluster of workers.

## How it works

```mermaid
flowchart LR
    SRC[CSV / synthetic feed] --> ING[Ingest]
    ING --> SEG[(Segment files)]
    SEG --> READ[Read path]
    READ --> Q[Queries]
    READ --> BT[Backtest engine]
    COORD[Coordinator] -- tasks --> W[Workers]
    W -- checkpoints and results --> COORD
    W --> BT
```

### Storage

Ticks are written into immutable segment files. Each segment is divided into blocks that hold
a single symbol, with timestamps, prices, quantities and flags kept as separate columns. An
index at the end of the file records where every block sits and which time range it covers,
so a query reads only what it needs. A catalog tracks the live segments, and compaction
merges small ones.

### Compression

Columns are delta encoded where that helps, then bit packed in small groups. The layout is
designed for SIMD decoding, with NEON, SSE2 and AVX2 paths and a portable scalar fallback.
Checksums and content hashes protect the data.

### Read path

A cursor selects the relevant blocks, requests them in batches through `io_uring` (or `pread`),
verifies and decodes them, and returns one time-ordered stream per symbol. As-of joins and
bar aggregation are built on this stream, and data can be handed to other tools through
Apache Arrow.

### Backtesting

The engine feeds events to a strategy one at a time. It simulates order latency and queue
position, applies risk limits and keeps track of the portfolio. Momentum, mean reversion,
imbalance and market making strategies are included, and new ones plug into the same
interface. Runs are deterministic: the same data and settings produce the same result.

### Distributed execution

A coordinator splits a job into one task per symbol, and workers pull tasks over gRPC.
Idle workers take over queued work from busy ones. Workers save checkpoints as they go, so if
one fails, another resumes its task from the last checkpoint. The cluster can be deployed
with the included Docker and Kubernetes files.

## Getting started

Requires CMake 3.20+ and a C++20 compiler. gRPC and Arrow are optional.

```sh
./scripts/quickstart.sh
```

## Project layout

| Path | Contents |
|---|---|
| `include/tickstore/`, `src/` | Core library: codec, I/O, storage, query, backtest, cluster |
| `src/rpc/`, `proto/` | gRPC server, client and service definition |
| `tools/` | The `tsctl` command line tool |
| `deploy/` | Dockerfile and Kubernetes manifests |
| `configs/`, `scripts/` | Sample data and helper scripts |
