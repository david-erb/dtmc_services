/*
 * dtservice_bq2iox -- Service that drains a buffer queue to a raw IOX transport.
 *
 * Dequeues buffers from a full buffer queue and writes their contents directly to a
 * dtiox channel without framing or transformation. Recycled buffers return to the free
 * queue. Used in pipeline stages where the transport carries implicit structure or the
 * downstream receiver handles framing independently.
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
typedef struct dtservice_bq2iox_t dtservice_bq2iox_t;

// how the svc can be configured
typedef struct dtservice_bq2iox_config_t
{
    dtiox_handle iox_handle;
    dtbufferqueue_handle free_bq;
    dtbufferqueue_handle full_bq;

    // how long to poll for input
    int32_t poll_timeout_ms;

    // how long to wait before trying to recover from an error
    int32_t recovery_cooldown_ms;

} dtservice_bq2iox_config_t;

// create a new instance, allocating memory as needed
extern dterr_t*
dtservice_bq2iox_create(dtservice_bq2iox_t** self);
extern dterr_t*
dtservice_bq2iox_init(dtservice_bq2iox_t* self);
extern dterr_t*
dtservice_bq2iox_configure(dtservice_bq2iox_t* self, dtservice_bq2iox_config_t* config);
extern dterr_t*
dtservice_bq2iox_happy_loop(dtservice_bq2iox_t* self);
extern dterr_t*
dtservice_bq2iox_recover(dtservice_bq2iox_t* self);
extern void
dtservice_bq2iox_dispose(dtservice_bq2iox_t* self);

// -----------------------------------------------------------------------------
// Interface plumbing (dtservice facade implementation).

DTSERVICE_DECLARE_API(dtservice_bq2iox);
