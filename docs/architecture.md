# Architecture

## Processes

```text
                 pipe (progress / result)
  aletheia  ───────────────────────────────►  acq_worker
     │  fork + exec                                │
     │                                             └─ algorithm A or B
     │
     │  FIFO runtime/custody.fifo
     └──────────────────────────────────────────►  custodyd
                                                    │ listener thread
                                                    │ detached checkpoint thread
                                                    └─ fork/exec chain_check
     │
     │  fork + exec + pipe (digests)
     └──────────────────────────────────────────►  verify_worker
                                                    ├─ SHA-256 thread
                                                    └─ BLAKE2b-256 thread
```

`aletheia` never hashes or copies evidence itself. It validates arguments,
starts the correct worker, forwards signals, reads the worker's pipe, and
commits the result to the case database.

## Case database

SQLite file `case.db` inside the case directory.

| Table | Purpose |
| :--- | :--- |
| `cases` | case id, examiner, creation time, root path |
| `evidence` | id, label, source, destination, size, status, digests |
| `custody` | append-only hash-linked journal |
| `checkpoints` | periodic chain checks (time, entry count, tail hash, result) |
| `protection` | last known protection state per device |

WAL mode is enabled; `synchronous=FULL` is used so an acquisition record and
its custody event survive a crash after the CLI reports success.

## Status values

```text
evidence:  complete | partial | failed | verified | mismatch
chain:     valid | broken | error
```

A partial acquisition renames the image to `<id>.raw.partial`; it is never
reported as complete.

## Trust boundary

The dashboard and CLI run as the examiner. Kernel enforcement is not yet
implemented; on an ordinary kernel the CLI rejects block devices. The
dashboard itself is read-mostly: every mutating action shells out
to `aletheia`, which applies the same checks as the CLI.
