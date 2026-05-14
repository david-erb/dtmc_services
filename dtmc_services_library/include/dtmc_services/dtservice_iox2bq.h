/*
 * dtservice_iox2bq -- Service that reads an IOX transport and delivers data to a buffer queue.
 *
 * Polls a dtiox channel for incoming bytes, copies each received payload into a buffer
 * drawn from a free queue, and pushes the filled buffer into a full queue for downstream
 * consumers. Supports a stop-poll callback so the read loop can yield cleanly on a
 * commanded shutdown without blocking the service supervisor.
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
typedef struct dtservice_iox2bq_t dtservice_iox2bq_t;

// how the svc can be configured
typedef struct dtservice_iox2bq_config_t
{
    dtiox_handle iox_handle;

    int32_t allocated_buffer_length;
    dtbufferqueue_handle free_bq;
    dtbufferqueue_handle full_bq;

    // how long to poll for input
    int32_t poll_timeout_ms;

    // how long to wait before trying to recover from an error
    int32_t recovery_cooldown_ms;

} dtservice_iox2bq_config_t;

extern dterr_t*
dtservice_iox2bq_create(dtservice_iox2bq_t** self);
extern dterr_t*
dtservice_iox2bq_init(dtservice_iox2bq_t* self);
extern dterr_t*
dtservice_iox2bq_configure(dtservice_iox2bq_t* self, dtservice_iox2bq_config_t* config);
extern dterr_t*
dtservice_iox2bq_set_stop_poll(dtservice_iox2bq_t* self, dtservice_stop_poll_fn fn, void* context);
extern dterr_t*
dtservice_iox2bq_happy_loop(dtservice_iox2bq_t* self);
extern dterr_t*
dtservice_iox2bq_recover(dtservice_iox2bq_t* self);
extern void
dtservice_iox2bq_dispose(dtservice_iox2bq_t* self);

// -----------------------------------------------------------------------------
// Interface plumbing (dtservice facade implementation).

DTSERVICE_DECLARE_API(dtservice_iox2bq);
