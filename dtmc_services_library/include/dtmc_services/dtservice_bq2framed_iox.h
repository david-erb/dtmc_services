/*
 * dtservice_bq2framed_iox -- Service that frames buffer queue data and writes it to an IOX transport.
 *
 * Dequeues buffers from a full buffer queue, wraps each payload in a framing envelope
 * under the configured topic string, and writes the result to a dtiox channel. Recycled
 * buffers return to the free queue. Designed for transmit-side pipeline stages where
 * structured messages must be distinguished from raw byte streams on a shared transport.
 *
 * cdox v1.0.2
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <dtcore/dterr.h>

#include <dtmc_base/dtbufferqueue.h>
#include <dtmc_base/dtiox.h>
#include <dtmc_base/dttasker.h>

// forward declare the svc's privates
typedef struct dtservice_bq2framed_iox_t dtservice_bq2framed_iox_t;

// how the svc can be configured
typedef struct dtservice_bq2framed_iox_config_t
{
    dtbufferqueue_handle free_bq;
    dtbufferqueue_handle full_bq;

    int32_t deframed_buffer_length;
    dtiox_handle iox_handle;

    // how long to poll for input
    int32_t poll_timeout_ms;

    // how long to wait before trying to recover from an error
    int32_t recovery_cooldown_ms;

    // framing topic to use on the wire (e.g. "adc_scan")
    const char* framer_topic;
} dtservice_bq2framed_iox_config_t;

// create a new instance, allocating memory as needed
extern dterr_t*
dtservice_bq2framed_iox_create(dtservice_bq2framed_iox_t** self);
extern dterr_t*
dtservice_bq2framed_iox_init(dtservice_bq2framed_iox_t* self);
extern dterr_t*
dtservice_bq2framed_iox_configure(dtservice_bq2framed_iox_t* self, dtservice_bq2framed_iox_config_t* config);
extern dterr_t*
dtservice_bq2framed_iox_happy_loop(dtservice_bq2framed_iox_t* self);
extern dterr_t*
dtservice_bq2framed_iox_recover(dtservice_bq2framed_iox_t* self);
extern void
dtservice_bq2framed_iox_dispose(dtservice_bq2framed_iox_t* self);

// -----------------------------------------------------------------------------
// Interface plumbing (dtservice facade implementation).

DTSERVICE_DECLARE_API(dtservice_bq2framed_iox);
