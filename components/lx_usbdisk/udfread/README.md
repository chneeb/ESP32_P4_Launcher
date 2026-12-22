# libudfread integration

These files are [VideoLAN libudfread](https://code.videolan.org/videolan/libudfread) **1.2.0**
(tag 1.2.0, commit c3cd5cbb09), `src/` copied unchanged: `udfread.c/.h`, `ecma167.c/.h`,
`blockinput.h`, `default_blockinput.h`, `attributes.h`. Licensed under LGPL-2.1-or-later; see
`COPYING` and the source headers. To update, copy the same files from a newer tag.

Launcher additions (not upstream):
- `udf_psram.h` is forced into the two `.c` files by `../CMakeLists.txt`: libudfread's allocations
  go to PSRAM (small mallocs would otherwise take the short internal RAM).
- `default_blockinput.c` (the host-file backend) is left out; `lx_usbdisk.c` defines a
  `block_input_new()` that returns NULL and supplies its own block input (SCSI READ(10) in 16 KB
  transfers).

The launcher uses the library's block-input interface to read UDF volumes directly
from a USB mass-storage optical drive. It does not write to media or implement Blu-ray video
playback/decryption. This supports browsing and copying ordinary files from UDF data discs,
including UDF 2.50 metadata partitions.
