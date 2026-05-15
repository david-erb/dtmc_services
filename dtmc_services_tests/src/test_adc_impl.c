#include <stdio.h>
#include <string.h>

#include <dtcore/dterr.h>
#include <dtcore/dtheaper.h>

#include <dtmc_base/dtadc.h>
#include <dtmc_base/dtadc_scan.h>

#include "test_adc_impl.h"

static dterr_t* test_adc_activate(test_dtmc_services_adc_t* self DTADC_ACTIVATE_ARGS);
static dterr_t* test_adc_deactivate(test_dtmc_services_adc_t* self DTADC_DEACTIVATE_ARGS);
static dterr_t* test_adc_get_status(test_dtmc_services_adc_t* self DTADC_GET_STATUS_ARGS);
static dterr_t* test_adc_to_string(test_dtmc_services_adc_t* self DTADC_TO_STRING_ARGS);
static void     test_adc_dispose_impl(test_dtmc_services_adc_t* self);

// vtable uses dispose_impl so the name test_dtmc_services_adc_dispose remains free for
// the public extern that the header declares.
static dtadc_vt_t test_adc_vt = {
    .activate  = (dtadc_activate_fn)test_adc_activate,
    .deactivate = (dtadc_deactivate_fn)test_adc_deactivate,
    .get_status = (dtadc_get_status_fn)test_adc_get_status,
    .to_string  = (dtadc_to_string_fn)test_adc_to_string,
    .dispose    = (dtadc_dispose_fn)test_adc_dispose_impl,
};

// --------------------------------------------------------------------------------------
// Fires scans_to_fire scan callbacks synchronously before returning.
// The service accumulates scan_count scans per batch; after each full
// batch the flipper posts to the service's semaphore so happy_loop can
// encode and forward the frame — no background thread needed.

static dterr_t*
test_adc_activate(test_dtmc_services_adc_t* self DTADC_ACTIVATE_ARGS)
{
    dterr_t* dterr = NULL;

    self->activate_call_count++;

    int32_t channels[TEST_ADC_MAX_CHANNELS] = { 0 };
    dtadc_scan_t scan                       = { 0 };
    scan.channels                           = channels;

    for (int32_t i = 0; i < self->scans_to_fire; i++)
    {
        scan.timestamp_ns    = (uint64_t)i * 1000000ULL;
        scan.sequence_number = (uint64_t)(i + 1);
        for (int32_t j = 0; j < self->channel_count; j++)
            channels[j] = self->channel_values[j];
        DTERR_C(scan_callback_fn(scan_callback_context, &scan));
    }

cleanup:
    return dterr;
}

static dterr_t*
test_adc_deactivate(test_dtmc_services_adc_t* self DTADC_DEACTIVATE_ARGS)
{
    self->deactivate_call_count++;
    return NULL;
}

static dterr_t*
test_adc_get_status(test_dtmc_services_adc_t* self DTADC_GET_STATUS_ARGS)
{
    (void)self;
    status->state = DTADC_STATE_ACTIVE;
    status->dterr = NULL;
    return NULL;
}

static dterr_t*
test_adc_to_string(test_dtmc_services_adc_t* self DTADC_TO_STRING_ARGS)
{
    snprintf(out_string, (size_t)out_string_size, "test_adc(channel_count=%d)", (int)self->channel_count);
    return NULL;
}

static void
test_adc_dispose_impl(test_dtmc_services_adc_t* self)
{
    if (self == NULL)
        return;
    memset(self, 0, sizeof(*self));
    dtheaper_free(self);
}

// --------------------------------------------------------------------------------------
dterr_t*
test_dtmc_services_adc_create(test_dtmc_services_adc_t** self_ptr, int32_t channel_count, int32_t scans_to_fire)
{
    dterr_t*   dterr = NULL;
    test_dtmc_services_adc_t* self = NULL;

    DTERR_ASSERT_NOT_NULL(self_ptr);

    DTERR_C(dtheaper_alloc_and_zero(
      sizeof(test_dtmc_services_adc_t), "test_dtmc_services_adc_t", (void**)&self));

    self->model_number  = TEST_ADC_MODEL_NUMBER;
    self->channel_count = channel_count;
    self->scans_to_fire = scans_to_fire;

    DTERR_C(dtadc_set_vtable(TEST_ADC_MODEL_NUMBER, &test_adc_vt));

    *self_ptr = self;
    self      = NULL;

cleanup:
    if (self != NULL)
        test_adc_dispose_impl(self);
    return dterr;
}

// --------------------------------------------------------------------------------------
void
test_dtmc_services_adc_dispose(test_dtmc_services_adc_t* self)
{
    test_adc_dispose_impl(self);
}
