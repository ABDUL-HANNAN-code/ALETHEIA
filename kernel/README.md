# Kernel protection: planned work

The course specification calls for a custom Linux block-layer write-protection
patch. **This repository does not yet contain a working kernel patch.**
`protect_ctl` expects `/sys/block/<disk>/aletheia_protected`; on an ordinary
kernel that attribute is absent and protection commands fail. Accordingly,
acquisition refuses `/dev/...` sources unless the flag reports protected.

Implement and validate the kernel patch on the target kernel before using real
evidence. Test write, discard, partition, passthrough and removable-media
bypasses; software protection is not a substitute for a hardware write blocker.
