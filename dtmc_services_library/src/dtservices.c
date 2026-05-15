#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <dtcore/dterr.h>
#include <dtcore/dtheaper.h>
#include <dtcore/dtlog.h>
#include <dtcore/dtstr.h>

#include <dtmc_base/dtruntime.h>
#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtflowmonitor.h>
#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_registry.h>
#include <dtmc_services/dtservices.h>

#define TAG "dtservices"
#define dtlog_debug(...)

typedef struct dtservices_slot_t
{
    dtservice_handle service_handle;
    dttasker_handle tasker_handle;
    char name[32];
} dtservices_slot_t;

typedef struct dtservices_t
{
    dtservice_registry_t* registry;
    dtservices_slot_t* slots;
    int32_t count;
    volatile bool _stop;
} dtservices_t;

// --------------------------------------------------------------------------------------
static dterr_t*
dtservices__stop_poll(void* context, bool* should_stop)
{
    dtservices_t* self = (dtservices_t*)context;
    *should_stop = self->_stop;
    return NULL;
}

// --------------------------------------------------------------------------------------
static dterr_t*
dtservices__thread_entry(void* arg, dttasker_handle tasker_handle)
{
    dtservice_handle service_handle = (dtservice_handle)arg;
    dterr_t* dterr = NULL;

    DTERR_C(dttasker_ready(tasker_handle));

    bool should_stop = false;
    for (;;)
    {
        // stop if requested before running happy loop
        DTERR_C(dttasker_poll(tasker_handle, &should_stop));
        if (should_stop)
            break;

        // run the happy loop
        dterr = dtservice_happy_loop(service_handle);

        // happy loop returns true only on a commanded stop
        if (dterr == NULL)
            break;

        dtlog_dterr(TAG, dterr);
        dterr_dispose(dterr);
        dterr = NULL;

        // stop if requested before recovering
        DTERR_C(dttasker_poll(tasker_handle, &should_stop));
        if (should_stop)
            break;

        DTERR_C(dtservice_recover(service_handle));
    }

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservices_create(dtservices_t** self_ptr, dtservice_registry_t* registry)
{
    dterr_t* dterr = NULL;
    dtservices_t* self = NULL;

    DTERR_ASSERT_NOT_NULL(self_ptr);
    DTERR_ASSERT_NOT_NULL(registry);
    *self_ptr = NULL;

    DTERR_C(dtheaper_alloc_and_zero(sizeof(dtservices_t), "dtservices_t", (void**)&self));

    self->registry = registry;
    self->count = registry->count;

    if (self->count > 0)
    {
        int32_t bytes = (int32_t)(sizeof(dtservices_slot_t) * (size_t)self->count);
        DTERR_C(dtheaper_alloc_and_zero(bytes, "dtservices_slots", (void**)&self->slots));
    }

    *self_ptr = self;
    self = NULL;

cleanup:
    if (self != NULL)
        dtservices_dispose(self);
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservices_start(dtservices_t* self)
{
    dterr_t* dterr = NULL;

    DTERR_ASSERT_NOT_NULL(self);

    // Re-sync from registry: services may have been registered after create
    if (self->slots != NULL)
    {
        dtheaper_free(self->slots);
        self->slots = NULL;
    }
    self->count = self->registry->count;
    if (self->count > 0)
    {
        int32_t bytes = (int32_t)(sizeof(dtservices_slot_t) * (size_t)self->count);
        DTERR_C(dtheaper_alloc_and_zero(bytes, "dtservices_slots", (void**)&self->slots));
    }

    for (int32_t i = 0; i < self->count; i++)
    {
        dtservice_handle handle = NULL;
        dtservice_registry_config_t registry_config = { 0 };
        DTERR_C(dtservice_registry_get(self->registry, i, &handle, &registry_config));

        self->slots[i].service_handle = handle;
        {
            DTERR_C(dtservice_to_string(handle, self->slots[i].name, sizeof(self->slots[i].name)));
            char* space = strchr(self->slots[i].name, ' ');
            if (space != NULL)
                *space = '\0';
        }

        dttasker_config_t c = { 0 };
        c.tasker_entry_point_fn = dtservices__thread_entry;
        c.tasker_entry_point_arg = handle;
        c.name = self->slots[i].name;
        c.stack_size = registry_config.stack_size > 0 ? registry_config.stack_size : 4096;
        c.priority = registry_config.priority;

        DTERR_C(dttasker_create(&self->slots[i].tasker_handle, &c));
        DTERR_C(dtservice_set_stop_poll(handle, dtservices__stop_poll, self));
    }

    for (int32_t i = 0; i < self->count; i++)
    {
        DTERR_C(dttasker_start(self->slots[i].tasker_handle));
    }

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservices_stop(dtservices_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);
    self->_stop = true;
cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservices_poll(dtservices_t* self, bool* should_stop)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(should_stop);

    *should_stop = false;

    for (int32_t i = 0; i < self->count; i++)
    {
        dttasker_info_t info = { 0 };
        DTERR_C(dttasker_get_info(self->slots[i].tasker_handle, &info));
        if (info.status == STOPPED)
        {
            dtlog_debug(TAG, "tasker[%d] %s has stopped", (int)i, self->slots[i].name);
            *should_stop = true;
            break;
        }
    }

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservices_join(dtservices_t* self, dttimeout_millis_t timeout_millis, bool* was_any_timeout)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    if (was_any_timeout != NULL)
        *was_any_timeout = false;

    for (int32_t i = 0; i < self->count; i++)
    {
        dtlog_debug(TAG, "joining tasker[%d] %s", (int)i, self->slots[i].name);
        bool was_timeout = false;
        dterr_t* err = dttasker_join(self->slots[i].tasker_handle, timeout_millis, &was_timeout);
        if (err != NULL)
        {
            dtlog_dterr(TAG, err);
            dterr_dispose(err);
        }
        else if (was_timeout)
        {
            if (was_any_timeout != NULL)
                *was_any_timeout = true;
            dtlog_debug(TAG, "join timed out on tasker[%d] %s", (int)i, self->slots[i].name);
        }
        else
        {
            dtlog_debug(TAG, "joined tasker[%d] %s", (int)i, self->slots[i].name);
        }
    }

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
static const char*
dtservices__state_to_string(dtservice_state_t state)
{
    switch (state)
    {
        case DTSERVICE_STATE_IDLE:
            return "idle";
        case DTSERVICE_STATE_STARTING:
            return "starting";
        case DTSERVICE_STATE_ACTIVE:
            return "active";
        case DTSERVICE_STATE_STOPPED:
            return "stopped";
        case DTSERVICE_STATE_ERROR:
            return "error";
        default:
            return "unknown";
    }
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservices_concat_format(dtservices_t* self, char** out_str)
{
    dterr_t* dterr = NULL;
    char* s = NULL;
    char buf[256];

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(out_str);

    *out_str = NULL;

    for (int32_t i = 0; i < self->count; i++)
    {
        dtservice_status_t status = { 0 };
        DTERR_C(dtservice_to_string(self->slots[i].service_handle, buf, sizeof(buf)));
        DTERR_C(dtservice_get_status(self->slots[i].service_handle, &status));
        const char* state_str = dtservices__state_to_string(status.state);
        if (status.dterr != NULL)
        {
            const char* msg = status.dterr->message ? status.dterr->message : "(no message)";
            s = dtstr_concat_format(s, "\n", "[%d] %s state=%s error: %s", (int)i, buf, state_str, msg);
        }
        else
        {
            s = dtstr_concat_format(s, "\n", "[%d] %s state=%s", (int)i, buf, state_str);
        }
    }

    if (s == NULL)
        s = dtstr_concat_format(s, NULL, "(no services)");

    *out_str = s;
    s = NULL;

cleanup:
    dtstr_dispose(s);
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservices_flowmonitor(dtservices_t* self, char** out_str)
{
    dterr_t* dterr = NULL;
    char* s = NULL;
    char* g = " |=| ";
    dtruntime_milliseconds_t now = dtruntime_now_milliseconds();

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(out_str);

    *out_str = NULL;

    for (int32_t i = 0; i < self->count; i++)
    {
        dtflowmonitor_t fm = { 0 };
        DTERR_C(dtflowmonitor_init(&fm));
        fm.name = self->slots[i].name;

        DTERR_C(dtflowmonitor_concat_rxtx(&fm, self->slots[i].service_handle, now, s, g, &s));
    }

    if (s == NULL)
        s = dtstr_concat_format(s, NULL, "(no services)");

    *out_str = s;
    s = NULL;

cleanup:
    dtstr_dispose(s);
    return dterr;
}

// --------------------------------------------------------------------------------------
void
dtservices_dispose(dtservices_t* self)
{
    if (self == NULL)
        return;

    if (self->slots != NULL)
    {
        for (int32_t i = 0; i < self->count; i++)
        {
            dttasker_dispose(self->slots[i].tasker_handle);
        }
        dtheaper_free(self->slots);
    }

    dtheaper_free(self);
}
