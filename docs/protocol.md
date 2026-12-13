# Line protocols

All messages are UTF-8, one record per line, fields separated by `|`.

## Worker result (pipe)

Acquisition (`acq_worker`):

```text
PROGRESS|<bytes>|<total>
RESULT|OK|<sha256>|<bytes>|<dest>
RESULT|PARTIAL|<sha256>|<bytes>|<partial-path>
RESULT|FAIL||||<error>
```

Verification (`verify_worker`):

```text
RESULT|OK|<sha256>|<blake2b-256>|<bytes>
RESULT|FAIL||||<error>
```

The parent reads until EOF, then calls `waitpid`.

## Custody FIFO

```text
EVENT|<actor>|<event>|<subject>|<detail>
```

`detail` must not contain `|` or a newline; the CLI replaces those with `;`.
The daemon does not send a reply on the same FIFO (a shared FIFO would deliver
a reply to an arbitrary writer). If the daemon is absent, the CLI writes the
event directly to SQLite and the next checkpoint covers it.

## Chain check

```text
CHAIN|valid|<entries>|<tail-hash>
CHAIN|broken|<seq>|<expected-hash>|<found-hash>
```

Exit status: `0` valid, `1` broken, `2` error. `--json` emits the equivalent
object.

## Protection tool

```text
PROTECT|<disk>|protected
PROTECT|<disk>|unprotected
PROTECT|<disk>|unsupported|<reason>
PROTECT|<disk>|error|<reason>
```
