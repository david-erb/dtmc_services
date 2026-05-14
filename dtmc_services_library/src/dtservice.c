#include "stdint.h"
#include <inttypes.h>

#include <dtcore/dterr.h>
#include <dtcore/dtkvp.h>
#include <dtcore/dtvtable.h>

#include <dtmc_services/dtservice.h>

#define DTSERVICE_MAX_VTABLES 8

static int32_t dtservice_model_numbers[DTSERVICE_MAX_VTABLES] = { 0 };
static void* dtservice_vtables[DTSERVICE_MAX_VTABLES] = { 0 };

static dtvtable_registry_t dtservice_registry = {
    .model_numbers = dtservice_model_numbers,
    .vtables = dtservice_vtables,
    .max_vtables = DTSERVICE_MAX_VTABLES,
};

// --------------------------------------------------------------------------------------------
dterr_t*
dtservice_set_vtable(int32_t model_number, dtservice_vt_t* vtable)
{
    dterr_t* dterr = dtvtable_set(&dtservice_registry, model_number, (void*)vtable);
    if (dterr != NULL)
        dterr =
          dterr_new(DTERR_FAIL, DTERR_LOC, dterr, "setting dtservice vtable failed for model number %" PRId32, model_number);

    return dterr;
}

// --------------------------------------------------------------------------------------------
dterr_t*
dtservice_get_vtable(int32_t model_number, dtservice_vt_t** vtable)
{
    dterr_t* dterr = dtvtable_get(&dtservice_registry, model_number, (void**)vtable);
    if (dterr != NULL)
        dterr =
          dterr_new(DTERR_FAIL, DTERR_LOC, dterr, "getting dtservice vtable failed for model number %" PRId32, model_number);

    return dterr;
}

DTVTABLE_DISPATCH(dtservice, happy_loop, DTSERVICE_HAPPY_LOOP_ARGS, DTSERVICE_HAPPY_LOOP_PARAMS, dterr_t*)
DTVTABLE_DISPATCH(dtservice, recover, DTSERVICE_RECOVER_ARGS, DTSERVICE_RECOVER_PARAMS, dterr_t*)
DTVTABLE_DISPATCH(dtservice, get_status, DTSERVICE_GET_STATUS_ARGS, DTSERVICE_GET_STATUS_PARAMS, dterr_t*)
DTVTABLE_DISPATCH(dtservice, get_metrics, DTSERVICE_GET_METRICS_ARGS, DTSERVICE_GET_METRICS_PARAMS, dterr_t*)
DTVTABLE_DISPATCH(dtservice, to_string, DTSERVICE_TO_STRING_ARGS, DTSERVICE_TO_STRING_PARAMS, dterr_t*)
DTVTABLE_DISPATCH(dtservice, set_stop_poll, DTSERVICE_SET_STOP_POLL_ARGS, DTSERVICE_SET_STOP_POLL_PARAMS, dterr_t*)

// --------------------------------------------------------------------------------------------
void
dtservice_dispose(dtservice_handle handle)
{
    if (handle == NULL)
        return;
    int32_t model_number = *((int32_t*)handle);
    dtservice_vt_t* vtable;
    if (dtservice_get_vtable(model_number, &vtable) == NULL)
        vtable->dispose((void*)handle);
}
