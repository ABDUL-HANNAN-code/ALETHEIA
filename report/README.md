# Final report

`VESTARA-OS-Report.pdf` is the semester-project report for VESTARA OS. It
covers:

1. Project overview and target environment (Debian 13 live, VESTARA OS)
2. System architecture: processes, IPC (P1/P2/P3, FIFOs), SQLite schema
3. One chapter per member module (processes, threads, signals, sync, algorithms, tests)
4. xv6 teaching-kernel add-on (`fcrc`, `protect`, `diskreads`)
5. Extra feature: session-scoped evidence write protection (kernel patch, sysfs, GUI, experiment)
6. M6 experiments and graphs (real measured numbers from `graphs/`)
7. Test cases and results
8. Compliance mapping, limitations and work split
9. Team contributions, repository layout and references

## Regenerate the PDF

The PDF is built with ReportLab (pure-Python) from the same measured CSVs in
`graphs/` and the text in this repository:

```sh
sudo apt-get install -y python3-reportlab   # once
python3 report/build_report.py              # writes report/VESTARA-OS-Report.pdf
```

The generator reads `graphs/verify_results.csv`, `chain_results.csv`,
`acquisition_results.csv` and `environment.txt` when present, so the report
tables match the committed experiment data. The protection matrix section
explicitly states that the live matrix is pending on a patched kernel and is
not fabricated.

## Honesty notes

* The kernel patch is apply-checked against Linux 6.12 but was not built or
  booted; the report states this in the extra-feature chapter.
* The team commit ownership rule is described in `CONTRIBUTORS.md`; the
  report lists the module split as implemented.
