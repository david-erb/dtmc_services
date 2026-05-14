#include <dtcore/dtbuffer.h>
#include <dtcore/dtcore_helper.h>
#include <dtcore/dterr.h>
#include <dtcore/dtheaper.h>
#include <dtcore/dtlog.h>
#include <dtcore/dtobject.h>
#include <dtcore/dtstr.h>
#include <dtcore/dtvtable.h>

#include <dtmc_base/dtbufferqueue.h>
#include <dtmc_base/dtcpu.h>
#include <dtmc_base/dtiox.h>
#include <dtmc_base/dtlock.h>
#include <dtmc_base/dtruntime.h>
#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_bq2iox.h>

#include <dtmc_services/dtservice_constants.h>

#define TAG "dtservice_bq2iox"

// #define dtlog_debug(...)

// vtable
DTSERVICE_INIT_VTABLE(dtservice_bq2iox);

#define MY_METRIC_MESSAGE_MAX_LENGTH 64

typedef struct my_metrics_t
{
    int32_t rx_call_count;
    int32_t rx_byte_count;
    char rx_message[MY_METRIC_MESSAGE_MAX_LENGTH];
    int32_t tx_call_count;
    int32_t tx_byte_count;
    int32_t tx_drop_count;
    char tx_message[MY_METRIC_MESSAGE_MAX_LENGTH];
} my_metrics_t;

// the svc's privates
typedef struct dtservice_bq2iox_t
{
    DTSERVICE_COMMON_MEMBERS

    dtservice_bq2iox_config_t config;
    int32_t recovery_counter;
    dtlock_handle lock;
    dtservice_status_t status;

    dtservice_stop_poll_fn stop_poll_fn;
    void* stop_poll_context;

    bool is_configured;

    my_metrics_t metrics;
} dtservice_bq2iox_t;

// --------------------------------------------------------------------------------------
// forward declare helpers
static dterr_t*
dtservice_bq2iox__bump_rx_metrics(dtservice_bq2iox_t* self, int32_t bytes_received, dterr_t* error);
static dterr_t*
dtservice_bq2iox__bump_tx_metrics(dtservice_bq2iox_t* self, int32_t bytes_sent, dterr_t* error);
static void
dtservice_bq2iox__bump_error_metric(dtservice_bq2iox_t* self, dterr_t* error, char* metric_message);
static void
dtservice_bq2iox__bump_dropped_metric(dtservice_bq2iox_t* self, int32_t remaining);

// --------------------------------------------------------------------------------------
// Create a new instance, allocating memory as needed
dterr_t*
dtservice_bq2iox_create(dtservice_bq2iox_t** self_ptr)
{
    dterr_t* dterr = NULL;
    dtservice_bq2iox_t* self = NULL;
    DTERR_ASSERT_NOT_NULL(self_ptr);

    DTERR_C(dtheaper_alloc_and_zero(sizeof(dtservice_bq2iox_t), "dtservice_bq2iox_t instance", (void**)self_ptr));

    self = *self_ptr;

    DTERR_C(dtservice_bq2iox_init(self));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_bq2iox_init( //
  dtservice_bq2iox_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    memset(self, 0, sizeof(*self));

    self->model_number = DTSERVICE_CONSTANTS_SERVICE_MODEL_BQ2IOX;

    DTERR_C(dtservice_set_vtable(self->model_number, &dtservice_bq2iox_vt));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
// Configure the svc instance with handles to implementations and settings
dterr_t*
dtservice_bq2iox_configure( //
  dtservice_bq2iox_t* self,
  dtservice_bq2iox_config_t* config)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(config);
    DTERR_ASSERT_NOT_NULL(config->iox_handle);
    DTERR_ASSERT_NOT_NULL(config->free_bq);
    DTERR_ASSERT_NOT_NULL(config->full_bq);

    if (self->is_configured)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "instance is already configured");
        goto cleanup;
    }

    self->is_configured = true;
    self->config = *config;

    self->config.recovery_cooldown_ms = self->config.recovery_cooldown_ms > 0 ? self->config.recovery_cooldown_ms : 2000;
    self->config.poll_timeout_ms = self->config.poll_timeout_ms > 0 ? self->config.poll_timeout_ms : 100;

    DTERR_C(dtlock_create(&self->lock));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_bq2iox_set_stop_poll( //
  dtservice_bq2iox_t* self,
  dtservice_stop_poll_fn fn,
  void* context)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);
    self->stop_poll_fn = fn;
    self->stop_poll_context = context;
cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
// do business logic, blocking until error

dterr_t*
dtservice_bq2iox_happy_loop(dtservice_bq2iox_t* self)
{
    dterr_t* dterr = NULL;
    bool is_phase_rx = true;
    dtbuffer_t* buffer = NULL;

    DTERR_C(dtservice_bq2iox__bump_rx_metrics(self, 0, NULL));
    DTERR_C(dtservice_bq2iox__bump_tx_metrics(self, 0, NULL));

    DTERR_C(dtiox_attach(self->config.iox_handle))
    DTERR_C(dtiox_enable(self->config.iox_handle, true));

    while (true)
    {
        bool was_timeout = false;

        // grab a full buffer
        DTERR_C(dtbufferqueue_get(self->config.full_bq, &buffer, self->config.poll_timeout_ms, &was_timeout));

        if (was_timeout)
        {
            if (self->stop_poll_fn)
            {
                bool should_stop = false;
                DTERR_C(self->stop_poll_fn(self->stop_poll_context, &should_stop));
                if (should_stop)
                    goto cleanup;
            }
            continue;
        }

        DTERR_C(dtservice_bq2iox__bump_rx_metrics(self, buffer->length, NULL));

        is_phase_rx = false;

        int32_t remaining = buffer->length;
        int32_t offset = 0;
        while (remaining > 0)
        {
            int32_t nput = 0;
            DTERR_C(dtiox_write(self->config.iox_handle, (uint8_t*)buffer->payload + offset, remaining, &nput));
            if (nput == 0)
                break;
            offset += nput;
            remaining -= nput;
        }

        DTERR_C(dtservice_bq2iox__bump_tx_metrics(self, offset, NULL));

        // bump dropped metric if we weren't able to write the whole buffer
        dtservice_bq2iox__bump_dropped_metric(self, remaining);

        DTERR_C(dtbufferqueue_put(self->config.free_bq, buffer, DTTIMEOUT_NOWAIT, &was_timeout));
        buffer = NULL;
    }

cleanup:
    if (dterr)
    {
        if (is_phase_rx)
        {
            dtservice_bq2iox__bump_rx_metrics(self, 0, dterr);
        }
        else
        {
            dtservice_bq2iox__bump_tx_metrics(self, 0, dterr);
        }
    }

    if (buffer)
    {
        // try to return the buffer to the free pool
        dterr_t* dterr2 = dtbufferqueue_put(self->config.free_bq, buffer, DTTIMEOUT_NOWAIT, NULL);
        if (dterr)
        {
            dterr_append(dterr, dterr2);
        }
        else
        {
            dterr = dterr2;
        }
    }
    return dterr;
}

// --------------------------------------------------------------------------------------
// recover the svc logic after an error
dterr_t*
dtservice_bq2iox_recover(dtservice_bq2iox_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    self->recovery_counter++;

    dtlog_debug(TAG,
      "recovery #%" PRId32 " cooling down for %d ms before trying to recover"
      " iox_handle=%p model_number=%" PRId32,
      self->recovery_counter,
      self->config.recovery_cooldown_ms,
      self->config.iox_handle,
      *((int32_t*)self->config.iox_handle));
    dtruntime_sleep_milliseconds(self->config.recovery_cooldown_ms);
    dtlog_debug(TAG,
      "after sleeping"
      " iox_handle=%p model_number=%" PRId32,
      self->config.iox_handle,
      *((int32_t*)self->config.iox_handle));

    dterr = dtiox_detach(self->config.iox_handle);

    if (dterr)
    {
        dtlog_error(TAG, "iox detach failed during recovery");
        dtlog_dterr(TAG, dterr);
        dterr_dispose(dterr);
        dterr = NULL;
    }

    dtlog_debug(TAG, "recovery #%" PRId32 " completed", self->recovery_counter);

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------------
// return status

dterr_t*
dtservice_bq2iox_get_status(dtservice_bq2iox_t* self DTSERVICE_GET_STATUS_ARGS)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(status);

    DTERR_C(dtlock_acquire(self->lock));
    is_locked = true;

    *status = self->status;

cleanup:
    if (is_locked)
        dtlock_release(self->lock);
    return dterr;
}

// --------------------------------------------------------------------------------------------
// return metrics

dterr_t*
dtservice_bq2iox_get_metrics(dtservice_bq2iox_t* self DTSERVICE_GET_METRICS_ARGS)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(kvp_list);

    my_metrics_t metrics_copy;
    DTERR_C(dtlock_acquire(self->lock));
    metrics_copy = self->metrics;
    is_locked = true;
    DTERR_C(dtlock_release(self->lock));
    is_locked = false;

    char tmp[128];
    sprintf(tmp, "%" PRId32, metrics_copy.rx_byte_count);
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_RX_BYTE_COUNT, tmp));
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_RX_ERROR_MESSAGE, metrics_copy.rx_message));

    sprintf(tmp, "%" PRId32, metrics_copy.tx_byte_count);
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_TX_BYTE_COUNT, tmp));
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_TX_ERROR_MESSAGE, metrics_copy.tx_message));

cleanup:
    if (is_locked)
        dtlock_release(self->lock);
    return dterr;
}

// --------------------------------------------------------------------------------------------
// Convert to string

dterr_t*
dtservice_bq2iox_to_string(dtservice_bq2iox_t* self, char* buffer, int32_t buffer_size)
{
    dterr_t* dterr = NULL;
    char* s = NULL;
    char* g = " ";

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(buffer);

    if (buffer_size <= 0)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "buffer_size must be > 0");
        goto cleanup;
    }

    s = dtstr_concat_format(s, g, "dtservice_bq2iox");

    DTERR_C(dtiox_concat_format(self->config.iox_handle, s, g, &s));

    int32_t len = buffer_size - 1;
    if (strlen(s) < len)
        len = strlen(s);
    memcpy(buffer, s, len);
    buffer[len] = '\0';

cleanup:
    dtstr_dispose(s);

    return dterr;
}

// --------------------------------------------------------------------------------------
// Stop, unregister and dispose of the svc instance resources
void
dtservice_bq2iox_dispose(dtservice_bq2iox_t* self)
{
    if (self == NULL)
        return;

    memset(self, 0, sizeof(*self));
    dtheaper_free(self);
}

// --------------------------------------------------------------------------------------
// bump rx metrics

static dterr_t*
dtservice_bq2iox__bump_rx_metrics(dtservice_bq2iox_t* self, int32_t bytes_received, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock));
    is_locked = true;

    dtservice_bq2iox__bump_error_metric(self, error, self->metrics.rx_message);

    if (!error)
    {
        DTCORE_HELPER_INC32(self->metrics.rx_call_count);
        DTCORE_HELPER_ADD32(self->metrics.rx_byte_count, bytes_received);
    }

cleanup:
    if (is_locked)
        dtlock_release(self->lock);
    return dterr;
}

// --------------------------------------------------------------------------------------
// bump tx metrics

static dterr_t*
dtservice_bq2iox__bump_tx_metrics(dtservice_bq2iox_t* self, int32_t bytes_sent, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock));
    is_locked = true;

    dtservice_bq2iox__bump_error_metric(self, error, self->metrics.tx_message);

    if (!error)
    {
        DTCORE_HELPER_INC32(self->metrics.tx_call_count);
        DTCORE_HELPER_ADD32(self->metrics.tx_byte_count, bytes_sent);
    }

cleanup:
    if (is_locked)
        dtlock_release(self->lock);
    return dterr;
}

// --------------------------------------------------------------------------------------
static void
dtservice_bq2iox__bump_error_metric(dtservice_bq2iox_t* self, dterr_t* error, char* metric_message)
{
    if (error)
    {
        while (error->inner_err)
            error = error->inner_err;
        strncpy(metric_message, error->message, MY_METRIC_MESSAGE_MAX_LENGTH - 1);
        metric_message[MY_METRIC_MESSAGE_MAX_LENGTH - 1] = '\0';
    }
    else
    {
        strcpy(metric_message, "ok");
    }
}

// --------------------------------------------------------------------------------------
static void
dtservice_bq2iox__bump_dropped_metric(dtservice_bq2iox_t* self, int32_t remaining)
{
    if (remaining <= 0)
        return;

    DTCORE_HELPER_ADD32(self->metrics.tx_drop_count, remaining);

    snprintf( //
      self->metrics.tx_message,
      MY_METRIC_MESSAGE_MAX_LENGTH - 1,
      "dropped %" PRId32 " bytes",
      self->metrics.tx_drop_count);
    self->metrics.tx_message[MY_METRIC_MESSAGE_MAX_LENGTH - 1] = '\0';
}