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
#include <dtmc_base/dthttpd.h>
#include <dtmc_base/dtiox.h>
#include <dtmc_base/dtlock.h>
#include <dtmc_base/dtruntime.h>
#include <dtmc_base/dtsemaphore.h>
#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_httpd.h>

#include <dtmc_services/dtservice_constants.h>

#define TAG "dtservice_httpd"

// vtable
DTSERVICE_INIT_VTABLE(dtservice_httpd);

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
typedef struct dtservice_httpd_t
{
    DTSERVICE_COMMON_MEMBERS

    dtservice_httpd_config_t config;

    dtlock_handle lock;

    int32_t recovery_counter;
    dtservice_status_t status;

    my_metrics_t metrics;

    bool is_configured;
} dtservice_httpd_t;

// --------------------------------------------------------------------------------------
// forward declare helpers
static dterr_t*
dtservice_httpd__bump_rx_metrics(dtservice_httpd_t* self, int32_t bytes_received, dterr_t* error);
static dterr_t*
dtservice_httpd__bump_tx_metrics(dtservice_httpd_t* self, int32_t bytes_sent, dterr_t* error);
static void
dtservice_httpd__bump_error_metric(dtservice_httpd_t* self, dterr_t* error, char* metric_message);

// --------------------------------------------------------------------------------------
// Create a new instance, allocating memory as needed
dterr_t*
dtservice_httpd_create(dtservice_httpd_t** self_ptr)
{
    dterr_t* dterr = NULL;
    dtservice_httpd_t* self = NULL;
    DTERR_ASSERT_NOT_NULL(self_ptr);

    DTERR_C(dtheaper_alloc_and_zero(sizeof(dtservice_httpd_t), "dtservice_httpd_t instance", (void**)self_ptr));

    self = *self_ptr;

    DTERR_C(dtservice_httpd_init(self));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_httpd_init( //
  dtservice_httpd_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    memset(self, 0, sizeof(*self));

    self->model_number = DTSERVICE_CONSTANTS_SERVICE_MODEL_HTTPD;

    DTERR_C(dtservice_set_vtable(self->model_number, &dtservice_httpd_vt));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
// Configure the svc instance with handles to implementations and settings
dterr_t*
dtservice_httpd_configure( //
  dtservice_httpd_t* self,
  dtservice_httpd_config_t* config)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(config);
    DTERR_ASSERT_NOT_NULL(config->httpserver_handle);
    DTERR_ASSERT_NOT_NULL(config->rpc_registry);

    if (self->is_configured)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "instance is already configured");
        goto cleanup;
    }

    if (config->recovery_cooldown_ms < 0)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "recovery_cooldown_ms must be >= 0");
        goto cleanup;
    }
    if (config->recovery_join_timeout_ms < 0)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "recovery_join_timeout_ms must be >= 0");
        goto cleanup;
    }

    self->config = *config;
    self->is_configured = true;

    if (self->config.recovery_cooldown_ms == 0)
        self->config.recovery_cooldown_ms = 2 * 1000;
    if (self->config.recovery_join_timeout_ms == 0)
        self->config.recovery_join_timeout_ms = 2 * 1000;

    DTERR_C(dtlock_create(&self->lock));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_httpd_set_stop_poll( //
  dtservice_httpd_t* self,
  dtservice_stop_poll_fn fn,
  void* context)
{
    (void)self;
    (void)fn;
    (void)context;
    return NULL;
}

// --------------------------------------------------------------------------------------
// do business logic, blocking until error

dterr_t*
dtservice_httpd_happy_loop(dtservice_httpd_t* self)
{
    dterr_t* dterr = NULL;
    bool is_phase_rx = true;

    // start the http daemon thread running
    DTERR_C(dthttpd_loop(self->config.httpserver_handle));

    // block for it to finish (which will be when it encounters an error, since it loops forever until then)
    DTERR_C(dthttpd_join(self->config.httpserver_handle, DTTIMEOUT_FOREVER, NULL));

cleanup:
    if (dterr)
    {
        if (is_phase_rx)
        {
            dtservice_httpd__bump_rx_metrics(self, 0, dterr);
        }
        else
        {
            dtservice_httpd__bump_tx_metrics(self, 0, dterr);
        }
    }

    return dterr;
}

// --------------------------------------------------------------------------------------
// recover the svc logic after an error
dterr_t*
dtservice_httpd_recover(dtservice_httpd_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    self->recovery_counter++;

    dtlog_info(TAG,
      "recovery #%" PRId32 " cooling down for %d ms before trying to recover",
      self->recovery_counter,
      self->config.recovery_cooldown_ms);
    dtruntime_sleep_milliseconds(self->config.recovery_cooldown_ms);

    dterr = dthttpd_stop(self->config.httpserver_handle);

    if (dterr)
    {
        dtlog_error(TAG, "httpd stop failed during recovery");
        dtlog_dterr(TAG, dterr);
        dterr_dispose(dterr);
        dterr = NULL;
    }

    bool was_timeout = false;
    dterr = dthttpd_join(self->config.httpserver_handle, self->config.recovery_join_timeout_ms, &was_timeout);

    if (dterr == NULL && was_timeout)
    {
        dterr = dterr_new(DTERR_TIMEOUT,
          DTERR_LOC,
          NULL,
          "httpd join timed out during recovery after waiting %" PRId32 " ms",
          self->config.recovery_join_timeout_ms);
    }

    if (dterr)
    {
        dtlog_error(TAG, "httpd join failed during recovery");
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
dtservice_httpd_get_status(dtservice_httpd_t* self DTSERVICE_GET_STATUS_ARGS)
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
dtservice_httpd_get_metrics(dtservice_httpd_t* self DTSERVICE_GET_METRICS_ARGS)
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
dtservice_httpd_to_string(dtservice_httpd_t* self, char* buffer, int32_t buffer_size)
{
    dterr_t* dterr = NULL;
    char* s = NULL;

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(buffer);

    if (buffer_size <= 0)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "buffer_size must be > 0");
        goto cleanup;
    }

    s = dtstr_concat_format(s, NULL, "dtservice_httpd");
    DTERR_C(dthttpd_concat_format(self->config.httpserver_handle, s, " ", &s));

    int32_t len = buffer_size - 1;
    if (strlen(s) < (size_t)len)
        len = (int32_t)strlen(s);
    memcpy(buffer, s, (size_t)len);
    buffer[len] = '\0';

cleanup:
    dtstr_dispose(s);
    return dterr;
}

// --------------------------------------------------------------------------------------
// Stop, unregister and dispose of the svc instance resources
void
dtservice_httpd_dispose(dtservice_httpd_t* self)
{
    if (self == NULL)
        return;

    memset(self, 0, sizeof(*self));
    dtheaper_free(self);
}

// --------------------------------------------------------------------------------------
// helpers
// ------------------------------------------------------------------------------------

// --------------------------------------------------------------------------------------
// bump rx metrics

static dterr_t*
dtservice_httpd__bump_rx_metrics(dtservice_httpd_t* self, int32_t bytes_received, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock));
    is_locked = true;

    dtservice_httpd__bump_error_metric(self, error, self->metrics.rx_message);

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
dtservice_httpd__bump_tx_metrics(dtservice_httpd_t* self, int32_t bytes_sent, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock));
    is_locked = true;

    dtservice_httpd__bump_error_metric(self, error, self->metrics.tx_message);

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
dtservice_httpd__bump_error_metric(dtservice_httpd_t* self, dterr_t* error, char* metric_message)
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