# Experiments

The specification asks for A/B comparisons at three points. The harness in
`tests/experiment.py` covers acquisition and verification; the journal
experiment uses the same idea with `chain_check`.

## Acquisition

* Independent variable: source size in MiB.
* Dependent variable: wall-clock time for `aletheia acquire`.
* Lines: algorithm A (single-thread copy) and B (ring buffer).
* Method: `python3 tests/experiment.py --sizes 1,4,16,64`.

On a warm page cache both algorithms are dominated by hashing and writing, so
the difference is small. On a cold device, B overlaps reading with writing and
is expected to improve throughput. Report measured values, not expectations.

## Verification

* Independent variable: image size.
* Dependent variable: wall-clock time for `aletheia verify`.
* Lines: single-hash baseline (run `verify_worker` with one thread) and the
  normal two-thread parallel hashing.
* Method: the same script records verification time after each acquisition.

For a single-hash baseline, time `sha256sum` on the image and compare it with
the parallel worker. The parallel worker reads the file twice, so on a slow
disk the gain may disappear; that is itself a useful finding.

## Chain check

* Independent variable: number of custody entries.
* Dependent variable: `chain_check` wall-clock time in milliseconds.
* Method: generate events with repeated `aletheia` operations (or a loop over
  `custody.fifo` while `custodyd` runs), then time:

```bash
for i in $(seq 1 20); do
  /usr/bin/time -f '%e' build/chain_check --db cases/CASE/case.db --case CASE
done
```

SHA-256 chain verification is linear in the number of entries. Use the
observed slope to discuss whether checkpointing every N events is acceptable.

## Reporting

Record the machine, kernel, filesystem and whether the page cache was warm.
Do not mix runs from different conditions in one table.
