# xv6 teaching exercises: not integrated

The course specification asks for three xv6-riscv syscalls: `diskreads`,
`protect` and `fcrc`. `tests/` contains example *user programs* for these
syscalls, **not compilable against an unmodified xv6 tree**. Their kernel
implementations, syscall registration, synchronization, and tests remain to
be developed and verified by the members. No xv6 changes are included in
the top-level build.
