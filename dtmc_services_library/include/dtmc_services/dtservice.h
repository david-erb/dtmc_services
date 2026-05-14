/*
 * dtservice -- Vtable-based service facade for uniform lifecycle dispatch.
 *
 * Defines the interface contract shared by all service implementations: an opaque handle,
 * a five-state lifecycle enum, and a virtual dispatch table covering happy_loop, recover,
 * get_status, get_metrics, to_string, dispose, and set_stop_poll. Companion macros
 * DTSERVICE_DECLARE_API and DTSERVICE_INIT_VTABLE reduce the per-implementation wiring to
 * a single line each, while DTSERVICE_COMMON_MEMBERS enforces the struct layout required
 * by the model-number registry.
 *
 * cdox v1.0.2
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <dtcore/dterr.h>
#include <dtcore/dtkvp.h>

#include <dtmc_base/dtruntime.h>

// opaque handle for dispatch calls
struct dtservice_handle_t;
typedef struct dtservice_handle_t* dtservice_handle;

// state of the process, returned in get_status
typedef enum dtservice_state_t
{
    DTSERVICE_STATE_IDLE,
    DTSERVICE_STATE_STARTING,
    DTSERVICE_STATE_ACTIVE,
    DTSERVICE_STATE_STOPPED,
    DTSERVICE_STATE_ERROR,
} dtservice_state_t;

// status returned by get_status
typedef struct dtservice_status_t
{
    dterr_t* dterr;
    dtservice_state_t state;
} dtservice_status_t;

// arguments
#define DTSERVICE_HAPPY_LOOP_ARGS
#define DTSERVICE_HAPPY_LOOP_PARAMS
#define DTSERVICE_RECOVER_ARGS
#define DTSERVICE_RECOVER_PARAMS
#define DTSERVICE_GET_STATUS_ARGS , dtservice_status_t* status
#define DTSERVICE_GET_STATUS_PARAMS , status
#define DTSERVICE_GET_METRICS_ARGS , dtkvp_list_t* kvp_list
#define DTSERVICE_GET_METRICS_PARAMS , kvp_list
#define DTSERVICE_TO_STRING_ARGS , char *out_string, int32_t out_string_size
#define DTSERVICE_TO_STRING_PARAMS , out_string, out_string_size
#define DTSERVICE_SET_STOP_POLL_ARGS , dtservice_stop_poll_fn fn, void* context
#define DTSERVICE_SET_STOP_POLL_PARAMS , fn, context

// stop-poll callback: called periodically by a service's happy loop to check whether a
// commanded stop is pending.  Return should_stop=true to cause the loop to exit cleanly.
typedef dterr_t* (*dtservice_stop_poll_fn)(void* context, bool* should_stop);

// delegates
typedef dterr_t* (*dtservice_happy_loop_fn)(void* self DTSERVICE_HAPPY_LOOP_ARGS);
typedef dterr_t* (*dtservice_recover_fn)(void* self DTSERVICE_RECOVER_ARGS);
typedef dterr_t* (*dtservice_get_status_fn)(void* self DTSERVICE_GET_STATUS_ARGS);
typedef dterr_t* (*dtservice_get_metrics_fn)(void* self DTSERVICE_GET_METRICS_ARGS);
typedef dterr_t* (*dtservice_to_string_fn)(void* self DTSERVICE_TO_STRING_ARGS);
typedef void (*dtservice_dispose_fn)(void* self);
typedef dterr_t* (*dtservice_set_stop_poll_fn)(void* self, dtservice_stop_poll_fn fn, void* context);

// virtual table type
typedef struct dtservice_vt_t
{
    dtservice_happy_loop_fn happy_loop;
    dtservice_recover_fn recover;
    dtservice_get_status_fn get_status;
    dtservice_get_metrics_fn get_metrics;
    dtservice_to_string_fn to_string;
    dtservice_dispose_fn dispose;
    dtservice_set_stop_poll_fn set_stop_poll;
} dtservice_vt_t;

// vtable registration
extern dterr_t*
dtservice_set_vtable(int32_t model_number, dtservice_vt_t* vtable);
extern dterr_t*
dtservice_get_vtable(int32_t model_number, dtservice_vt_t** vtable);

// dispatcher
extern dterr_t*
dtservice_happy_loop(dtservice_handle handle DTSERVICE_HAPPY_LOOP_ARGS);
extern dterr_t*
dtservice_recover(dtservice_handle handle DTSERVICE_RECOVER_ARGS);
extern dterr_t*
dtservice_get_status(dtservice_handle handle DTSERVICE_GET_STATUS_ARGS);
extern dterr_t*
dtservice_get_metrics(dtservice_handle handle DTSERVICE_GET_METRICS_ARGS);
extern dterr_t*
dtservice_to_string(dtservice_handle handle DTSERVICE_TO_STRING_ARGS);
extern void
dtservice_dispose(dtservice_handle handle);
extern dterr_t*
dtservice_set_stop_poll(dtservice_handle handle, dtservice_stop_poll_fn fn, void* context);

// declaration macro for implementations (put in their .h)
#define DTSERVICE_DECLARE_API(NAME)                                                                                            \
    extern dterr_t* NAME##_happy_loop(NAME##_t* self DTSERVICE_HAPPY_LOOP_ARGS);                                               \
    extern dterr_t* NAME##_recover(NAME##_t* self DTSERVICE_RECOVER_ARGS);                                                     \
    extern dterr_t* NAME##_get_status(NAME##_t* self DTSERVICE_GET_STATUS_ARGS);                                               \
    extern dterr_t* NAME##_get_metrics(NAME##_t* self DTSERVICE_GET_METRICS_ARGS);                                             \
    extern dterr_t* NAME##_to_string(NAME##_t* self DTSERVICE_TO_STRING_ARGS);                                                 \
    extern void NAME##_dispose(NAME##_t* self);                                                                                \
    extern dterr_t* NAME##_set_stop_poll(NAME##_t* self DTSERVICE_SET_STOP_POLL_ARGS);

// vtable init macro (put in .c)
#define DTSERVICE_INIT_VTABLE(NAME)                                                                                            \
    static dtservice_vt_t NAME##_vt = {                                                                                        \
        .happy_loop    = (dtservice_happy_loop_fn)NAME##_happy_loop,                                                           \
        .recover       = (dtservice_recover_fn)NAME##_recover,                                                                 \
        .get_status    = (dtservice_get_status_fn)NAME##_get_status,                                                           \
        .get_metrics   = (dtservice_get_metrics_fn)NAME##_get_metrics,                                                         \
        .to_string     = (dtservice_to_string_fn)NAME##_to_string,                                                             \
        .dispose       = (dtservice_dispose_fn)NAME##_dispose,                                                                 \
        .set_stop_poll = (dtservice_set_stop_poll_fn)NAME##_set_stop_poll,                                                     \
    };

// expected base members in all adc structs
#define DTSERVICE_COMMON_MEMBERS int32_t model_number;

#define DTSERVICE_METRIC_RX_SCAN_COUNT "rx_scan_count"
#define DTSERVICE_METRIC_RX_BYTE_COUNT "rx_byte_count"
#define DTSERVICE_METRIC_RX_ERROR_MESSAGE "rx_error_message"
#define DTSERVICE_METRIC_TX_PUSH_COUNT "tx_push_count"
#define DTSERVICE_METRIC_TX_BYTE_COUNT "tx_byte_count"
#define DTSERVICE_METRIC_TX_ERROR_MESSAGE "tx_error_message"