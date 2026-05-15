#pragma once

#include <stdint.h>

#include <dtcore/dterr.h>

#include <dtmc_services/dtservice.h>

#define TEST_SERVICE_MODEL_NUMBER 1

typedef struct test_dtmc_services_service_t
{
    DTSERVICE_COMMON_MEMBERS

    int32_t fail_count;

    int32_t happy_loop_call_count;
    int32_t recover_call_count;
    int32_t get_status_call_count;
    int32_t get_metrics_call_count;
    int32_t to_string_call_count;
    int32_t set_stop_poll_call_count;
    int32_t stop_poll_call_count;

    // when true, happy_loop spins calling stop_poll_fn until should_stop is true
    bool loops_until_stopped;
    dtservice_stop_poll_fn stop_poll_fn;
    void* stop_poll_context;

    // configurable get_status response; defaults to ACTIVE/NULL
    dtservice_state_t configured_state;
    dterr_t* configured_status_dterr; // owned by test_dtmc_services_service_t, disposed on dispose
} test_dtmc_services_service_t;

extern dterr_t*
test_dtmc_services_service_create(test_dtmc_services_service_t** self_ptr, int32_t fail_count);

extern void
test_dtmc_services_service_dispose(test_dtmc_services_service_t* self);
