/*
 * dtflowmonitor -- Per-service throughput tracker for diagnostic output.
 *
 * Tracks the most-recently observed rx and tx byte counts for a named service handle
 * and computes incremental throughput when polled. dtflowmonitor_concat_rxtx appends
 * a human-readable rate string to a caller-managed buffer, suitable for embedding in
 * periodic status log lines across a fleet of running services.
 *
 * cdox v1.0.2
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <dtcore/dterr.h>
#include <dtcore/dtkvp.h>

#include <dtmc_base/dtruntime.h>
#include <dtmc_services/dtservice.h>

typedef struct dtflowmonitor_t
{
    const char* name;
    int32_t last_rx_byte_count;
    int32_t last_tx_byte_count;
} dtflowmonitor_t;

extern dterr_t*
dtflowmonitor_init(dtflowmonitor_t* self);

extern dterr_t*
dtflowmonitor_concat_rxtx(dtflowmonitor_t* self,
  dtservice_handle service_handle,
  dtruntime_milliseconds_t now,
  char* in_str,
  const char* separator,
  char** out_str);

extern void
dtflowmonitor_dispose(dtflowmonitor_t* self);
