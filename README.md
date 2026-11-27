# Mini-Redis

A small, dependency-free, in-memory key-value store written in **C++17**, inspired by Redis. It provides a Redis-style CLI REPL with **SET / GET / DEL / EXIT**, bounded memory through **LRU eviction**, crash recovery through a **write-ahead log (WAL)**, and thread safety via a reader-writer lock.

## Features

- **Redis-like commands** — `SET key value`, `GET key`, `DEL key`, `EXIT`
- **Bounded memory** — LRU eviction with `O(1)` `get`, `set`, and `remove`
- **Persistence** — append-only WAL replayed on startup for crash recovery
- **Thread safety** — every public method is protected by `std::shared_mutex`
- **Zero dependencies** — standard library + `pthread` only
- **21,000+ automated test cases** — model-based randomized tests, LRU, eviction, capacity, WAL replay, and 8-thread concurrency tests

## Project Structure

```
mini-redis/
├── Makefile
├── README.md
├── .gitignore
├── include/
│   └── KeyValueStore.h      # Class declaration
├── src/
│   ├── main.cpp             # CLI REPL / entry point
│   └── KeyValueStore.cpp    # Core store implementation
└── tests/
    └── test_mini_redis.cpp  # 21,000+ test cases
```

## Build

Requires `g++` with C++17 support.

```bash
make
```

## Run

```bash
./mini_redis [capacity]
```

`capacity` defaults to `100`. The WAL file is `mini_redis.wal` in the current directory.

## Usage

```text
$ ./mini_redis 3
Mini Redis - Phase 4
Capacity: 3
Commands: SET key value | GET key | DEL key | EXIT
> SET a 1
OK
> SET b 2
OK
> SET c 3
OK
> GET a
1
> SET d 4
OK
> GET b
(nil)
> DEL c
1
> EXIT
```

Because `GET a` marks `a` as recently used, inserting `d` evicts `b` (the least recently used key). Restarting the process replays `mini_redis.wal` and restores `a` and `d`.

## Tests

The test suite compiles the core store with a dedicated harness:

```bash
make test
```

```text
Ran 21019 test cases: 21019 passed, 0 failed
```

The suite covers:

- Basic `SET` / `GET` / `DEL` behaviour and Redis-style responses
- LRU recency updates and eviction order
- Duplicate `SET` handling
- Capacity edge cases (`capacity == 0` is normalized to `1`)
- WAL replay after reopening the store, including evicted and deleted keys
- **16,000 randomized model-based test cases** comparing the store against a reference LRU implementation
- **8-thread concurrency test** — each thread writes, reads, and deletes its own key range while sharing one store
- **Thread Sanitizer clean** — the same suite passes under `-fsanitize=thread`

## How It Works

### LRU Cache

The store combines an `unordered_map` with a doubly linked `std::list`:

- `unordered_map<string, Entry>` gives `O(1)` key lookup.
- `std::list<string> lru` tracks recency; the front is the most recently used key.
- Each `Entry` stores the key's list iterator, so moving a key to the front is an `O(1)` `splice`.

When capacity is reached, the key at the back of the list (least recently used) is evicted.

### Write-Ahead Log

Every mutation is appended to a tab-separated text log:

```text
SET<TAB>key<TAB>value
DEL<TAB>key
```

On startup, the constructor replays the log to rebuild the in-memory state, then reopens the file in append mode. `flush()` is called after each write for durability.

### Thread Safety

All public methods acquire an exclusive `std::unique_lock<std::shared_mutex>`. `get()` also takes the exclusive lock because it updates LRU recency, which mutates internal state.

## Complexity

| Operation | Average Complexity |
|-----------|--------------------|
| `get`     | `O(1)`             |
| `set`     | `O(1)`             |
| `remove`  | `O(1)`             |
| eviction  | `O(1)`             |

## Known Limitations

- WAL compaction and snapshotting are not implemented, so the log grows unbounded.
- `flush()` is used instead of `fsync()`, so OS-level durability after power loss is not guaranteed.
- No checksums, TTL/expiration, networking, or RESP protocol.
- Values cannot contain spaces, tabs, or newlines.
- Reads are serialized because `get()` updates LRU order.

## License

This project is provided for educational purposes.
