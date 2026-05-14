/*
 * dtservice_bq2adc -- Service that dequeues framed ADC data and delivers it via callback.
 *
 * Pulls framed buffers from a full buffer queue, deframes scan data under the configured
 * topic string, and delivers each scan to a caller-supplied callback. Recycled buffers
 * return to the free queue. Intended as the receive side of an adc2bq pipeline where ADC
 * scan data crosses a transport boundary before final processing.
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
typedef struct dtservice_bq2adc_t dtservice_bq2adc_t;

typedef dterr_t* (*dtservice_bq2adc_callback_fn_t)(void* context, uint8_t* buffer, int32_t length);

// how the svc can be configured
typedef struct dtservice_bq2adc_config_t
{
    dtservice_bq2adc_callback_fn_t callback_fn;
    void* callback_context;

    dtbufferqueue_handle free_bq;
    dtbufferqueue_handle full_bq;

    // how long to poll for input
    int32_t poll_timeout_ms;

    // how long to wait before trying to recover from an error
    int32_t recovery_cooldown_ms;

    int32_t scan_count;
    int32_t channel_count;

    // framing topic to use on the wire (e.g. "adc_scan")
    const char* framer_topic;
} dtservice_bq2adc_config_t;

// create a new instance, allocating memory as needed
extern dterr_t*
dtservice_bq2adc_create(dtservice_bq2adc_t** self);
extern dterr_t*
dtservice_bq2adc_init(dtservice_bq2adc_t* self);
extern dterr_t*
dtservice_bq2adc_configure(dtservice_bq2adc_t* self, dtservice_bq2adc_config_t* config);
extern dterr_t*
dtservice_bq2adc_happy_loop(dtservice_bq2adc_t* self);
extern dterr_t*
dtservice_bq2adc_recover(dtservice_bq2adc_t* self);
extern void
dtservice_bq2adc_dispose(dtservice_bq2adc_t* self);

// -----------------------------------------------------------------------------
// Interface plumbing (dtservice facade implementation).

DTSERVICE_DECLARE_API(dtservice_bq2adc);
