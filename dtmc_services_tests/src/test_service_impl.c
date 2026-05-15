#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <dtcore/dterr.h>
#include <dtcore/dtheaper.h>
#include <dtcore/dtkvp.h>

#include <dtmc_base/dtruntime.h>

#include <dtmc_services/dtservice.h>

#include "test_service_impl.h"

// All vtable functions are static -- only test_dtmc_services_service_create and
// test_dtmc_services_service_dispose need external linkage.  The vtable lives here so
// &test_service_vt is the same address in every translation unit, which keeps
// dtservice_set_vtable's idempotency check happy.

static dterr_t* test_service_happy_loop(test_dtmc_services_service_t* self);
static dterr_t* test_service_recover(test_dtmc_services_service_t* self);
static dterr_t* test_service_get_status(test_dtmc_services_service_t* self, dtservice_status_t* status);
static dterr_t* test_service_get_metrics(test_dtmc_services_service_t* self, dtkvp_list_t* kvp_list);
static dterr_t* test_service_to_string(
  test_dtmc_services_service_t* self, char* out_string, int32_t out_string_size);
static void     test_service_dispose_impl(test_dtmc_services_service_t* self);
static dterr_t* test_service_set_stop_poll(
  test_dtmc_services_service_t* self, dtservice_stop_poll_fn fn, void* context);

// vtable uses dispose_impl so the name test_dtmc_services_service_dispose remains free for
// the public extern that the header declares.
static dtservice_vt_t test_service_vt = {
    .happy_loop    = (dtservice_happy_loop_fn)test_service_happy_loop,
    .recover       = (dtservice_recover_fn)test_service_recover,
    .get_status    = (dtservice_get_status_fn)test_service_get_status,
    .get_metrics   = (dtservice_get_metrics_fn)test_service_get_metrics,
    .to_string     = (dtservice_to_string_fn)test_service_to_string,
    .dispose       = (dtservice_dispose_fn)test_service_dispose_impl,
    .set_stop_poll = (dtservice_set_stop_poll_fn)test_service_set_stop_poll,
};

// --------------------------------------------------------------------------------------
static dterr_t*
test_service_happy_loop(test_dtmc_services_service_t* self)
{
    self->happy_loop_call_count++;
    if (self->happy_loop_call_count <= self->fail_count)
        return dterr_new(DTERR_FAIL, DTERR_LOC, NULL, "simulated failure %d", (int)self->happy_loop_call_count);

    if (self->loops_until_stopped)
    {
        bool should_stop = false;
        while (!should_stop)
        {
            self->stop_poll_call_count++;
            dterr_t* err = self->stop_poll_fn(self->stop_poll_context, &should_stop);
            if (err != NULL)
                return err;
            if (!should_stop)
                dtruntime_sleep_milliseconds(1);
        }
    }

    return NULL;
}

static dterr_t*
test_service_recover(test_dtmc_services_service_t* self)
{
    self->recover_call_count++;
    return NULL;
}

static dterr_t*
test_service_get_status(test_dtmc_services_service_t* self, dtservice_status_t* status)
{
    self->get_status_call_count++;
    status->state = self->configured_state;
    status->dterr = self->configured_status_dterr;
    return NULL;
}

static dterr_t*
test_service_get_metrics(test_dtmc_services_service_t* self, dtkvp_list_t* kvp_list)
{
    (void)kvp_list;
    self->get_metrics_call_count++;
    return NULL;
}

static dterr_t*
test_service_to_string(test_dtmc_services_service_t* self, char* out_string, int32_t out_string_size)
{
    self->to_string_call_count++;
    snprintf(out_string, (size_t)out_string_size, "test_service(fail_count=%d)", (int)self->fail_count);
    return NULL;
}

static void
test_service_dispose_impl(test_dtmc_services_service_t* self)
{
    if (self == NULL)
        return;
    dterr_dispose(self->configured_status_dterr);
    memset(self, 0, sizeof(*self));
    dtheaper_free(self);
}

// --------------------------------------------------------------------------------------
static dterr_t*
test_service_set_stop_poll(test_dtmc_services_service_t* self, dtservice_stop_poll_fn fn, void* context)
{
    self->set_stop_poll_call_count++;
    self->stop_poll_fn = fn;
    self->stop_poll_context = context;
    return NULL;
}

// --------------------------------------------------------------------------------------
dterr_t*
test_dtmc_services_service_create(test_dtmc_services_service_t** self_ptr, int32_t fail_count)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* self = NULL;

    DTERR_ASSERT_NOT_NULL(self_ptr);
    *self_ptr = NULL;

    DTERR_C(dtheaper_alloc_and_zero(
      sizeof(test_dtmc_services_service_t), "test_dtmc_services_service_t", (void**)&self));
    self->model_number = TEST_SERVICE_MODEL_NUMBER;
    self->fail_count = fail_count;
    self->configured_state = DTSERVICE_STATE_ACTIVE;

    DTERR_C(dtservice_set_vtable(TEST_SERVICE_MODEL_NUMBER, &test_service_vt));

    *self_ptr = self;
    self = NULL;

cleanup:
    if (self != NULL)
        test_service_dispose_impl(self);
    return dterr;
}

// --------------------------------------------------------------------------------------
void
test_dtmc_services_service_dispose(test_dtmc_services_service_t* self)
{
    test_service_dispose_impl(self);
}
