# nrf_edgeai_obsv_memfault

Memfault transport glue for the Edge AI observability module. Registers the
serialized observability payload as a Memfault Custom Data Recording (CDR) source so
it rides out over the standard Memfault packetizer / transport chain.

## Responsibilities

- Serialize the current observability state into an internal buffer on demand
  (`nrf_edgeai_obsv_memfault_collect`).
- Expose that buffer to the Memfault SDK via the CDR callback triple
  (`has_cdr_cb`, `read_data_cb`, `mark_cdr_read_cb`).
- Optionally refresh the payload on a periodic timer
  (`CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT`).
- Nothing else. Transport (HTTP, BLE MDS, UART, ...) is owned by the Memfault
  SDK or, for custom transports, by the application.

## Typical cadence

`collect` and the transport drain are expected to run on a slow schedule
(hourly, daily). Calling `collect()` more often than you flush is wasteful --
each `collect()` overwrites the single-slot buffer, so earlier snapshots would
be lost anyway.

With `AUTO_COLLECT` enabled the module schedules the refresh for you on the
system workqueue, so the application does not have to wire a timer. The first
refresh runs one interval after `nrf_edgeai_obsv_memfault_init()`. When
the HTTP periodic uploader is also enabled, a build assertion checks that our
interval is less than or equal to `MEMFAULT_HTTP_PERIODIC_UPLOAD_INTERVAL_SECS`
so every upload sees a fresh snapshot.

## End-to-end data flow

### Recommended: AUTO_COLLECT + HTTP periodic upload or BT MDS

```mermaid
sequenceDiagram
    autonumber
    participant App as Application
    participant Inf as Inference engine
    participant Tlm as nrf_edgeai_obsv (core)
    participant Glue as nrf_edgeai_obsv_memfault
    participant WQ as System workqueue
    participant Mflt as Memfault SDK (packetizer + HTTP/MDS)
    participant Cloud as Memfault cloud / phone

    Note over App,Glue: One-time init
    App->>Tlm: nrf_edgeai_obsv_init(&ctx, ...)
    App->>Glue: nrf_edgeai_obsv_memfault_init(&ctx)
    Glue->>Mflt: memfault_cdr_register_source(...)
    Glue->>WQ: schedule auto_collect after INTERVAL

    Note over Inf,Tlm: Steady-state (many times per second)
    loop every inference
        Inf->>Tlm: obsv_update(...)
        Tlm->>Tlm: accumulate counters
    end

    Note over WQ,Mflt: Auto-collect tick (every AUTO_COLLECT_INTERVAL_SEC)
    WQ->>Glue: auto_collect_work_handler
    Glue->>Tlm: serialize into internal buffer
    Glue->>Glue: obsv_ready = true
    Glue->>WQ: reschedule after INTERVAL

    Note over Mflt,Cloud: Transport drain (independent cadence)
    Mflt->>Glue: has_cdr_cb / read_data_cb (mutex-protected)
    Glue-->>Mflt: bytes
    Mflt->>Cloud: POST /chunks  or  GATT notify (MDS)
    Mflt->>Glue: mark_cdr_read_cb
    Glue->>Glue: obsv_ready = false
```

The application is not in the flush path at all. Everything below the "Steady-state" block happens automatically on the system workqueue and inside the Memfault SDK.

### Fallback: custom transport (app drives the packetizer)

```mermaid
sequenceDiagram
    autonumber
    participant App as Application
    participant Glue as nrf_edgeai_obsv_memfault
    participant Mflt as Memfault SDK (packetizer)
    participant Tx as Custom transport (UART/BLE/...)

    Note over App,Mflt: Publish worker (app-scheduled)
    App->>Glue: nrf_edgeai_obsv_memfault_collect()
    Glue-->>App: 0

    loop until packetizer empty
        App->>Mflt: memfault_packetizer_get_chunk(chunk, &len)
        Mflt->>Glue: has_cdr_cb / read_data_cb
        Glue-->>Mflt: bytes
        Mflt-->>App: chunk ready
        App->>Tx: send(chunk)
    end

    Mflt->>Glue: mark_cdr_read_cb
```

Here the app owns both the cadence (`collect()`) and the transport loop.

## Notes

- **Registration happens once.** After `nrf_edgeai_obsv_memfault_init()`,
  Memfault knows where to pull the CDR from.
- **`update` and `collect` are decoupled in time.** Updates accumulate into
  counters every inference; `collect()` snapshots the counters when invoked.
- **One CDR may span many chunks.** The packetizer slices the payload into
  transport-sized chunks; do not try to parse chunks on-device.
- **Single-slot buffer.** If `collect()` is called again before the previous
  payload is drained, the older snapshot is overwritten. By design: we always
  ship the latest state, not a queue of past states.
- **Draining ships everything.** The Memfault packetizer drains all registered
  sources (heartbeats, events, coredumps, our CDR) in one call. This is
  expected Memfault behaviour.

## App integration

### NCS HTTP or BLE MDS (recommended)

The Memfault NCS port drains the packetizer itself (HTTP periodic upload) or
the BT MDS GATT handler drains it on demand (phone pull). Enable
`AUTO_COLLECT` and the application never touches Memfault or chunk APIs:

```c
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_memfault.h>

int app_init(void)
{
    /* ... set up ctx, register metrics, feed inferences via
     *     nrf_edgeai_obsv_update(...) as usual ...
     */

    return nrf_edgeai_obsv_memfault_init(&ctx);
}
```

Kconfig:

```kconfig
CONFIG_NRF_EDGEAI_OBSV_MEMFAULT=y
CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT=y
CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT_INTERVAL_SEC=3600

# HTTP transport
CONFIG_MEMFAULT_HTTP_ENABLE=y
CONFIG_MEMFAULT_HTTP_PERIODIC_UPLOAD=y
CONFIG_MEMFAULT_HTTP_PERIODIC_UPLOAD_INTERVAL_SECS=3600

# ...or BT MDS transport (mutually exclusive with HTTP)
# CONFIG_BT_MDS=y
```

### Custom transport (UART, proprietary BLE, ...)

If the transport is not HTTP or MDS, leave `AUTO_COLLECT` off and drive
everything from the application:

```c
#include <memfault/core/data_packetizer.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_memfault.h>

static int obsv_publish(void)
{
    int err = nrf_edgeai_obsv_memfault_collect();
    if (err) {
        return err;
    }

    uint8_t chunk[MY_MTU];
    size_t  chunk_len;

    while (true) {
        chunk_len = sizeof(chunk);

        bool more = memfault_packetizer_get_chunk(chunk, &chunk_len);
        if (!more) {
            break;
        }

        err = my_transport_send(chunk, chunk_len);
        if (err) {
            return err;
        }
    }

    return 0;
}
```
