# Flash storage training handoff

This branch starts from the team's `flash` branch. The team's W25Q32JV driver
in `Drivers/flash` is unchanged. The existing `flash_thread.c` now links the
driver to the storage interface, uses a static stack, and retains the team's
76-byte DLOG encoder for export. The board can identify the chip and serve
live BMI088/BMP390 data and USB prints. The storage worker reports
`NOT_READY` until you implement the backend.

- `Core/Inc/storage.h` declares the catalog, append, read, protection, and
  maintenance operations. Implement them in `Core/Src/storage.c` and add that
  file to the root CMake sources. The C structs are RAM state.
- `Core/Inc/storage_service.h` declares the task entry points, and
  `Core/Src/storage_service.c` has starter bodies for `init` and `step`.
  Return `STORE_OK` from init when the worker can serve real status. If mount
  finds corrupt media, keep the worker available to report the fault and
  accept a confirmed clear, with acquisition stopped.
- `compact_record.c` encodes and decodes DRP2 pages. The compact codec and
  launch detector are supplied and tested separately from your backend.
  [Storage format](storage-integration.md) specifies all persistent bytes,
  including catalog and metadata headers.

## Work in this order

1. Validate the team's SPI driver. Verify JEDEC ID, busy wait behavior, WEL,
   page boundaries and readback on a spare sector of a disposable test chip.
   Check that status waits leave the shared SPI mutex available to sensors.
   Limit reads to short transfers that fit the HAL timeout.
2. Mount the catalog. Check CRC and commit words on both copies and use the
   newest valid one. A fully blank chip can be initialized. Leave
   unrecognized nonblank media intact until the host confirms a clear.
3. Start recording with a fresh positive pressure reference. Commit session
   metadata before calling `acquisition_start()`. Consume a bounded batch
   from `records_to_data` per pass. Compact flash stores the raw frames.
   Seal each page before programming its body and CRC, verify them, then
   program the separate commit word. Publish the new durable count after
   verification. On STOP, cut off acquisition and drain the queue before
   flushing and closing.
4. Expose closed files over USB. For each raw sample, reconstruct the
   processed frame with that session's saved metadata and pressure reference.
   The wire export is a raw/processed pair of 80-byte DLOG frames. The supplied
   `flash_encode_record()` writes the 76-byte body and CRC. Append four zero
   bytes per verified logical export frame. A READ offset addresses the
   logical stream, so a request may begin or end inside a frame.
5. Add rolling retention and protected events. Use the supplied detector,
   preserve 20 seconds of prehistory, and record 300 seconds after a trigger.
   Journal ownership and deletion intent. Retain protected and leased data
   through ordinary rolling reclamation. Validate recovery by interrupting
   writes in the host model before testing on hardware.

## What the current UI expects

All text replies end in LF. Status should include a stable silicon `uid`,
`state`, `active`, `storage`, `durable`, drop and fault counters, and
`phys_bytes` for data on flash. Advertise `metadata=1`, `unpin=1`,
`events=1` and `clear=1` only as each corresponding command becomes usable.
The UI uses `CLEARING` and `CAPTURING` as storage states.

| Request | Response |
|---|---|
| `START`, `STOP` | `OK START <id>` or `OK STOP` after the transition completes |
| `LIST` | `OK SESSION <id> <generation> <export_bytes> <incomplete>` per closed rolling file, then `OK END` |
| `EVENTS` | `OK EVENT <id> <generation> <export_bytes> <incomplete> <reasons> <trigger_ms> <pre_ms> <post_ms> <CAPTURING\|CLOSED>` per event, then `OK END` |
| `READ <id> <offset> <count>`, `META <id>` | Exactly the requested bytes or the 256-byte header through `USB_REPLY_DATA`. The adapter frames the response. |
| `UNPIN <id>` | `OK UNPIN <id>` after releasing the export lease |
| `ERASE_PREPARE <id>`, `ERASE_CONFIRM <id> <generation> <token>` | `OK ERASE_PREPARE <id> <generation> <token>`, then `OK ERASE_CONFIRM <operation_id>` |
| `OP_STATUS <operation_id>` | `OK OP_STATUS <operation_id> state=<state> done=<sectors> total=<sectors> error=<code>` |
| `CLEAR_PREPARE`, `CLEAR_CONFIRM <token>` | `OK CLEAR_PREPARE <token>`, then `OK CLEAR_CONFIRM` |
| `CLEAR_STATUS` | `OK CLEAR_STATUS state=<IDLE\|RUNNING\|DONE\|FAILED> done=<sectors> total=<sectors> error=<code>` |

Confirmations and leases expire and belong to the current USB connection.
An accepted deletion continues after disconnect. See
[USB integration](usb-integration.md) for reply ownership, retry, and framing.
Use `ERR <code> <detail>` for failed requests.

Build Debug and Release, then run `python3 -m unittest discover -s tests`.
On a board running the starter, verify `STATUS` says `NOT_READY` and
**Live sensors (bypass flash)** shows readings in the current desktop client.
Use a blank test chip to verify recording once your backend is hooked up.
