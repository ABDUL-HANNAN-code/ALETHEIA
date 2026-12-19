/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef VESTARA_PROTOCOL_H
#define VESTARA_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

/* Runtime FIFOs live under <case-dir>/runtime/. */
#define VESTARA_FIFO_EVIDENCE "evidence.fifo"
#define VESTARA_FIFO_CUSTODY  "custody.fifo"

/* Sysfs attribute exported by the optional VESTARA block-layer patch. */
#define VESTARA_PROTECT_ATTR  "vestara_protected"

/* custodian event line:
 *   EVENT|<actor>|<event>|<subject>|<detail>\n
 */
int protocol_send_event(const char *case_dir, const char *actor,
                        const char *event, const char *subject,
                        const char *detail);

/* evidence request line (vestara -> vestara-verify):
 *   EVIDENCE|<case-dir>|<id>|<image-path>|<size>|<sha256>|<status>\n
 */
int protocol_send_evidence(const char *case_dir, const char *case_id,
                           const char *id, const char *image, uint64_t size,
                           const char *sha256, const char *status,
                           int timeout_ms);

/* Fill a line buffer with the evidence request above. */
int protocol_format_evidence(char *out, size_t cap, const char *case_dir,
                             const char *case_id, const char *id,
                             const char *image, uint64_t size,
                             const char *sha256, const char *status);

#endif /* VESTARA_PROTOCOL_H */
