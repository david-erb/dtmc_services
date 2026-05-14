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
#include <dtmc_base/dtsemaphore.h>
#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_iox2bq.h>

#include <dtmc_services/dtservice_constants.h>

#define TAG "dtservice_iox2bq"

// vtable
DTSERVICE_INIT_VTABLE(dtservice_iox2bq);

#define MY_METRIC_MESSAGE_MAX_LENGTH 64
typedef struct my_metrics_t
{
    int32_t rx_call_count;
    int32_t rx_byte_count;
    char rx_message[MY_METRIC_MESSAGE_MAX_LENGTH];
    int32_t tx_call_count;
    int32_t tx_byte_count;
    char tx_message[MY_METRIC_MESSAGE_MAX_LENGTH];

} my_metrics_t;

// the svc's privates
typedef struct dtservice_iox2bq_t
{
    DTSERVICE_COMMON_MEMBERS

    dtservice_iox2bq_config_t config;
    dtsemaphore_handle rx_semaphore_handle;

    int32_t recovery_counter;
    dtlock_handle lock;

    dtservice_status_t status;

    my_metrics_t metrics;

    dtservice_stop_poll_fn stop_poll_fn;
    void* stop_poll_context;

    bool is_configured;
} dtservice_iox2bq_t;

// --------------------------------------------------------------------------------------
// forward declare helpers
static dterr_t*
dtservice_iox2bq__get_buffer(dtservice_iox2bq_t* self, dtbuffer_t** out_buffer);
static dterr_t*
dtservice_iox2bq__bump_rx_metrics(dtservice_iox2bq_t* self, int32_t bytes_received, dterr_t* error);
static dterr_t*
dtservice_iox2bq__bump_tx_metrics(dtservice_iox2bq_t* self, int32_t bytes_sent, dterr_t* error);
static void
dtservice_iox2bq__bump_error_metric(dtservice_iox2bq_t* self, dterr_t* error, char* metric_message);

// --------------------------------------------------------------------------------------
// Create a new instance, allocating memory as needed
dterr_t*
dtservice_iox2bq_create(dtservice_iox2bq_t** self_ptr)
{
    dterr_t* dterr = NULL;
    dtservice_iox2bq_t* self = NULL;
    DTERR_ASSERT_NOT_NULL(self_ptr);

    DTERR_C(dtheaper_alloc_and_zero(sizeof(dtservice_iox2bq_t), "dtservice_iox2bq_t instance", (void**)self_ptr));

    self = *self_ptr;

    DTERR_C(dtservice_iox2bq_init(self));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_iox2bq_init( //
  dtservice_iox2bq_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    memset(self, 0, sizeof(*self));

    self->model_number = DTSERVICE_CONSTANTS_SERVICE_MODEL_IOX2BQ;

    DTERR_C(dtservice_set_vtable(self->model_number, &dtservice_iox2bq_vt));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
// Configure the svc instance with handles to implementations and settings
dterr_t*
dtservice_iox2bq_configure( //
  dtservice_iox2bq_t* self,
  dtservice_iox2bq_config_t* config)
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

    if (config->allocated_buffer_length <= 0)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "allocated_buffer_length must be > 0");
        goto cleanup;
    }

    self->is_configured = true;

    self->config = *config;

    self->config.recovery_cooldown_ms = self->config.recovery_cooldown_ms > 0 ? self->config.recovery_cooldown_ms : 2000;
    self->config.poll_timeout_ms = self->config.poll_timeout_ms > 0 ? self->config.poll_timeout_ms : 100;

    DTERR_C(dtlock_create(&self->lock));

    DTERR_C(dtsemaphore_create(&self->rx_semaphore_handle, 0, 0));

    DTERR_C(dtiox_set_rx_semaphore(self->config.iox_handle, self->rx_semaphore_handle));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_iox2bq_set_stop_poll( //
  dtservice_iox2bq_t* self,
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
dtservice_iox2bq_happy_loop(dtservice_iox2bq_t* self)
{
    dterr_t* dterr = NULL;
    bool is_phase_rx = true;
    dtbuffer_t* buffer = NULL;

    DTERR_C(dtservice_iox2bq__bump_rx_metrics(self, 0, NULL));
    DTERR_C(dtservice_iox2bq__bump_tx_metrics(self, 0, NULL));

    DTERR_C(dtiox_attach(self->config.iox_handle))
    DTERR_C(dtiox_enable(self->config.iox_handle, true));

    while (true)
    {
        is_phase_rx = true;
        bool was_timeout = false;

        // wait for some data to arrive via the iox
        DTERR_C(dtsemaphore_wait(self->rx_semaphore_handle, self->config.poll_timeout_ms, &was_timeout));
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

        int32_t ngot = 0;

        // grab a free buffer
        DTERR_C(dtservice_iox2bq__get_buffer(self, &buffer));

        // fill buffer from the iox, up to the known allocated buffer length
        DTERR_C(dtiox_read(self->config.iox_handle, buffer->payload, self->config.allocated_buffer_length, &ngot));

        if (ngot == 0)
        {
            // put it back in the free bq
            DTERR_C(dtbufferqueue_put(self->config.free_bq, buffer, DTTIMEOUT_NOWAIT, &was_timeout));

            if (was_timeout)
            {
                dterr = dterr_new(DTERR_TIMEOUT, DTERR_LOC, NULL, "free buffer queue is full, cannot return unused buffer");
                goto cleanup;
            }
            continue;
        }

        DTERR_C(dtservice_iox2bq__bump_rx_metrics(self, ngot, NULL));

        is_phase_rx = false;

        // here we cheat a bit an pass the actual number of bytes read via the buffer length, which is a bit hacky but
        // avoids needing to allocate a new buffer or have some other side channel for the length
        buffer->length = ngot;

        // put it in the full bq for processing by another thread
        DTERR_C(dtbufferqueue_put(self->config.full_bq, buffer, DTTIMEOUT_NOWAIT, &was_timeout));
        buffer = NULL;

        if (was_timeout)
        {
            dterr = dterr_new(DTERR_TIMEOUT, DTERR_LOC, NULL, "full buffer queue is full, cannot put new data in");
            goto cleanup;
        }

        DTERR_C(dtservice_iox2bq__bump_tx_metrics(self, ngot, NULL));
    }

cleanup:
    if (dterr)
    {
        if (is_phase_rx)
        {
            dtservice_iox2bq__bump_rx_metrics(self, 0, dterr);
        }
        else
        {
            dtservice_iox2bq__bump_tx_metrics(self, 0, dterr);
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
dtservice_iox2bq_recover(dtservice_iox2bq_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    self->recovery_counter++;

    dtlog_info(TAG,
      "recovery #%" PRId32 " cooling down for %d ms before trying to recover",
      self->recovery_counter,
      self->config.recovery_cooldown_ms);
    dtruntime_sleep_milliseconds(self->config.recovery_cooldown_ms);

    dterr = dtiox_detach(self->config.iox_handle);

    if (dterr)
    {
        dtlog_error(TAG, "iox detach failed during recovery");
        dtlog_dterr(TAG, dterr);
        dterr_dispose(dterr);
        dterr = NULL;
    }

    dtlog_info(TAG, "recovery #%" PRId32 " completed", self->recovery_counter);

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------------
// return status

dterr_t*
dtservice_iox2bq_get_status(dtservice_iox2bq_t* self DTSERVICE_GET_STATUS_ARGS)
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
dtservice_iox2bq_get_metrics(dtservice_iox2bq_t* self DTSERVICE_GET_METRICS_ARGS)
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
dtservice_iox2bq_to_string(dtservice_iox2bq_t* self, char* buffer, int32_t buffer_size)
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

    s = dtstr_concat_format(s, g, "dtservice_iox2bq");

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
dtservice_iox2bq_dispose(dtservice_iox2bq_t* self)
{
    if (self == NULL)
        return;

    dtsemaphore_dispose(self->rx_semaphore_handle);

    memset(self, 0, sizeof(*self));
    dtheaper_free(self);
}

// --------------------------------------------------------------------------------------
// helpers
// ------------------------------------------------------------------------------------

// --------------------------------------------------------------------------------------
// get a buffer from the free bq, or if there isn't one, reuse one from the full bq

static dterr_t*
dtservice_iox2bq__get_buffer(dtservice_iox2bq_t* self, dtbuffer_t** out_buffer)
{
    dterr_t* dterr = NULL;

    bool was_timeout = false;

    // grab a free buffer
    DTERR_C(dtbufferqueue_get(self->config.free_bq, out_buffer, DTTIMEOUT_NOWAIT, &was_timeout));

    // no free buffer?
    if (was_timeout)
    {
        // use the oldest full one
        DTERR_C(dtbufferqueue_get(self->config.full_bq, out_buffer, DTTIMEOUT_NOWAIT, &was_timeout));

        if (was_timeout)
        {
            dterr = dterr_new(DTERR_TIMEOUT, DTERR_LOC, NULL, "no free buffer available and no full buffer to recycle");
            goto cleanup;
        }
    }

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
// bump rx metrics

static dterr_t*
dtservice_iox2bq__bump_rx_metrics(dtservice_iox2bq_t* self, int32_t bytes_received, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock));
    is_locked = true;

    dtservice_iox2bq__bump_error_metric(self, error, self->metrics.rx_message);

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
dtservice_iox2bq__bump_tx_metrics(dtservice_iox2bq_t* self, int32_t bytes_sent, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock));
    is_locked = true;

    dtservice_iox2bq__bump_error_metric(self, error, self->metrics.tx_message);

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
dtservice_iox2bq__bump_error_metric(dtservice_iox2bq_t* self, dterr_t* error, char* metric_message)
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