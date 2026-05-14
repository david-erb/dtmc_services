/*
 * dtservice_adc2bq -- Service that reads ADC scans and delivers them to a buffer queue.
 *
 * Drives a dtadc device through its activate/scan-callback interface, frames each scan
 * under a configurable topic string, and pushes the result into a full buffer queue while
 * recycling buffers from a paired free queue. The happy_loop/recover cycle handles
 * transient ADC errors with a configurable cooldown before re-activating.
 *
 * cdox v1.0.2
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <dtcore/dterr.h>

#include <dtmc_base/dtadc.h>
#include <dtmc_base/dtbufferqueue.h>
#include <dtmc_base/dttasker.h>

// forward declare the service's privates
typedef struct dtservice_adc2bq_t dtservice_adc2bq_t;

// how the service can be configured
typedef struct dtservice_adc2bq_config_t
{
    dtadc_handle adc_handle;

    int32_t allocated_buffer_length;
    dtbufferqueue_handle free_bq;
    dtbufferqueue_handle full_bq;

    int32_t scan_count;
    int32_t channel_count;

    // how long to poll for input
    int32_t poll_timeout_ms;

    // how long to wait before trying to recover from an error
    int32_t recovery_cooldown_ms;

    // framing topic to use on the wire (e.g. "adc_scan")
    const char* framer_topic;

} dtservice_adc2bq_config_t;

// create a new instance, allocating memory as needed
extern dterr_t*
dtservice_adc2bq_create(dtservice_adc2bq_t** self);
extern dterr_t*
dtservice_adc2bq_init(dtservice_adc2bq_t* self);
extern dterr_t*
dtservice_adc2bq_configure(dtservice_adc2bq_t* self, dtservice_adc2bq_config_t* config);
extern dterr_t*
dtservice_adc2bq_happy_loop(dtservice_adc2bq_t* self);
extern dterr_t*
dtservice_adc2bq_recover(dtservice_adc2bq_t* self);
extern void
dtservice_adc2bq_dispose(dtservice_adc2bq_t* self);

// -----------------------------------------------------------------------------
// Interface plumbing (dtservice facade implementation).

DTSERVICE_DECLARE_API(dtservice_adc2bq);
