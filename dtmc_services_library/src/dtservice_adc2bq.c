#include <dtcore/dtbuffer.h>
#include <dtcore/dtcore_helper.h>
#include <dtcore/dterr.h>
#include <dtcore/dtflipper.h>
#include <dtcore/dtheaper.h>
#include <dtcore/dtkvp.h>
#include <dtcore/dtlog.h>
#include <dtcore/dtobject.h>
#include <dtcore/dtpackx.h>
#include <dtcore/dtringfifo.h>
#include <dtcore/dtstr.h>

#include <dtmc_base/dtadc.h>
#include <dtmc_base/dtadc_scan.h>
#include <dtmc_base/dtadc_scanlist.h>
#include <dtmc_base/dtbufferqueue.h>
#include <dtmc_base/dtcpu.h>
#include <dtmc_base/dtframer.h>
#include <dtmc_base/dtframer_simple.h>
#include <dtmc_base/dtlock.h>
#include <dtmc_base/dtruntime.h>
#include <dtmc_base/dtsemaphore.h>
#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_adc2bq.h>

#include <dtmc_services/dtservice_constants.h>

#define TAG "dtservice_adc2bq"

// vtable
DTSERVICE_INIT_VTABLE(dtservice_adc2bq);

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

// the dtservice_adc2bq's privates
typedef struct dtservice_adc2bq_t
{
    DTSERVICE_COMMON_MEMBERS

    dtservice_adc2bq_config_t config;

    dtadc_scanlist_t _scanlist1, *scanlist1;
    dtadc_scanlist_t _scanlist2, *scanlist2;
    dtflipper_t _scanlist_flipper, *scanlist_flipper;
    dtadc_scanlist_t* scanlist_incoming;

    int32_t rx_scan_index;

    dtsemaphore_handle flipped_semaphore;

    int32_t scanlist_packed_length;
    dtbuffer_t* scanlist_packed_buffer;

    dtframer_handle framer;

    int32_t recovery_counter;
    dtlock_handle lock_metrics_access;
    dtlock_handle lock_scan_callback;
    dtservice_status_t status;

    dtservice_stop_poll_fn stop_poll_fn;
    void* stop_poll_context;

    bool is_configured;

    my_metrics_t metrics;
} dtservice_adc2bq_t;

// --------------------------------------------------------------------------------------
// forward declare helpers
static dterr_t*
dtservice_adc2bq__scan_callback(void* context, dtadc_scan_t* scan);
static dterr_t*
dtservice_adc2bq__get_buffer(dtservice_adc2bq_t* self, dtbuffer_t** out_buffer);
static dterr_t*
dtservice_adc2bq__bump_rx_metrics(dtservice_adc2bq_t* self, int32_t bytes_received, dterr_t* error);
static dterr_t*
dtservice_adc2bq__bump_tx_metrics(dtservice_adc2bq_t* self, int32_t bytes_sent, dterr_t* error);
static void
dtservice_adc2bq__bump_error_metric(dtservice_adc2bq_t* self, dterr_t* error, char* metric_message);
// --------------------------------------------------------------------------------------
// Create a new instance, allocating memory as needed
dterr_t*
dtservice_adc2bq_create(dtservice_adc2bq_t** self_ptr)
{
    dterr_t* dterr = NULL;
    dtservice_adc2bq_t* self = NULL;
    DTERR_ASSERT_NOT_NULL(self_ptr);

    DTERR_C(dtheaper_alloc_and_zero(sizeof(dtservice_adc2bq_t), "dtservice_adc2bq_t instance", (void**)self_ptr));

    self = *self_ptr;

    DTERR_C(dtservice_adc2bq_init(self));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_adc2bq_init( //
  dtservice_adc2bq_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    memset(self, 0, sizeof(*self));

    self->model_number = DTSERVICE_CONSTANTS_SERVICE_MODEL_ADC2BQ;

    DTERR_C(dtservice_set_vtable(self->model_number, &dtservice_adc2bq_vt));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
// Configure the dtservice_adc2bq instance with handles to implementations and settings
dterr_t*
dtservice_adc2bq_configure( //
  dtservice_adc2bq_t* self,
  dtservice_adc2bq_config_t* config)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(config);
    DTERR_ASSERT_NOT_NULL(config->adc_handle);
    DTERR_ASSERT_NOT_NULL(config->free_bq);
    DTERR_ASSERT_NOT_NULL(config->full_bq);
    DTERR_ASSERT_NOT_NULL(config->framer_topic);

    if (self->is_configured)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "instance is already configured");
        goto cleanup;
    }

    if (config->scan_count <= 0)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "scan_count must be positive");
        goto cleanup;
    }

    if (config->channel_count <= 0)
    {
        dterr = dterr_new(DTERR_BADARG, DTERR_LOC, NULL, "channel_count must be positive");
        goto cleanup;
    }

    self->is_configured = true;
    self->config = *config;

    self->config.recovery_cooldown_ms = self->config.recovery_cooldown_ms > 0 ? self->config.recovery_cooldown_ms : 2000;

    self->scanlist1 = &self->_scanlist1;
    self->scanlist1->scan_count = self->config.scan_count;
    self->scanlist1->channel_count = self->config.channel_count;
    DTERR_C(dtadc_scanlist_init(self->scanlist1));

    self->scanlist2 = &self->_scanlist2;
    self->scanlist2->scan_count = self->config.scan_count;
    self->scanlist2->channel_count = self->config.channel_count;
    DTERR_C(dtadc_scanlist_init(self->scanlist2));

    DTERR_C(dtflipper_init(&self->_scanlist_flipper, self->scanlist1, self->scanlist2));
    self->scanlist_flipper = &self->_scanlist_flipper;

    self->scanlist_packed_length = 0;
    DTERR_C(dtadc_scanlist_packx_length(self->scanlist1, &self->scanlist_packed_length));

    // for packing the scanlist for the wire
    DTERR_C(dtbuffer_create(&self->scanlist_packed_buffer, self->scanlist_packed_length));

    {
        dtframer_simple_t* o;
        DTERR_C(dtframer_simple_create(&o));
        self->framer = (dtframer_handle)o;
        dtframer_simple_config_t c = {
            .protocol_version = 1,
            .maximum_topic_length = 64,
            .maximum_payload_length = self->scanlist_packed_length,
            .framing_mode = DTFRAMER_SIMPLE_FRAMING_MODE_STREAM,
        };
        DTERR_C(dtframer_simple_configure(o, &c));
    }

    DTERR_C(dtlock_create(&self->lock_metrics_access));
    DTERR_C(dtlock_create(&self->lock_scan_callback));

    DTERR_C(dtsemaphore_create(&self->flipped_semaphore, 0, 0));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
dterr_t*
dtservice_adc2bq_set_stop_poll( //
  dtservice_adc2bq_t* self,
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
dtservice_adc2bq_happy_loop(dtservice_adc2bq_t* self)
{
    dterr_t* dterr = NULL;
    bool is_phase_rx = true;
    dtbuffer_t* buffer = NULL;

    DTERR_C(dtservice_adc2bq__bump_rx_metrics(self, 0, NULL));
    DTERR_C(dtservice_adc2bq__bump_tx_metrics(self, 0, NULL));

    // grab control of the upper scanlist for filling in the adc callback
    DTERR_C(dtflipper_init(&self->_scanlist_flipper, self->scanlist1, self->scanlist2));
    DTERR_C(dtflipper_control_upper(self->scanlist_flipper, (void**)&self->scanlist_incoming));

    DTERR_C(dtadc_activate(self->config.adc_handle, self, dtservice_adc2bq__scan_callback));

    int32_t encoded_length;
    while (true)
    {
        buffer = NULL;
        bool was_timeout = false;
        DTERR_C(dtsemaphore_wait(self->flipped_semaphore, self->config.poll_timeout_ms, &was_timeout));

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

        dtadc_scanlist_t* scanlist = NULL;
        DTERR_C(dtflipper_control_lower(self->scanlist_flipper, (void*)&scanlist));

        // pack the filled scanlist into the pre-allocated buffer
        int32_t offset = 0;
        DTERR_C(dtadc_scanlist_packx( //
          scanlist,
          self->scanlist_packed_buffer->payload,
          &offset,
          self->scanlist_packed_buffer->length));

        DTERR_C(dtflipper_release_lower(self->scanlist_flipper));

        is_phase_rx = false;

        // grab a free buffer to encode the scanlist into
        DTERR_C(dtservice_adc2bq__get_buffer(self, &buffer));

        // encode the scan data in the bq buffer
        buffer->length = self->config.allocated_buffer_length;
        DTERR_C(dtframer_encode( //
          self->framer,
          self->config.framer_topic,
          self->scanlist_packed_buffer,
          buffer,
          &encoded_length));

        // here we cheat a bit and pass the actual number of bytes read via the buffer length, which is a bit hacky but
        // avoids needing to allocate a new buffer or have some other side channel for the length
        buffer->length = encoded_length;

        was_timeout = false;
        DTERR_C(dtbufferqueue_put(self->config.full_bq, buffer, DTTIMEOUT_NOWAIT, &was_timeout));
        buffer = NULL;

        if (was_timeout)
        {
            dterr = dterr_new(DTERR_TIMEOUT, DTERR_LOC, NULL, "full buffer queue is full, cannot put new data in");
            goto cleanup;
        }

        DTERR_C(dtservice_adc2bq__bump_tx_metrics(self, encoded_length, NULL));
    }

cleanup:
    if (dterr)
    {
        if (is_phase_rx)
        {
            dtservice_adc2bq__bump_rx_metrics(self, 0, dterr);
        }
        else
        {
            dtservice_adc2bq__bump_tx_metrics(self, 0, dterr);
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
// recover the dtservice_adc2bq logic after an error
dterr_t*
dtservice_adc2bq_recover(dtservice_adc2bq_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    self->recovery_counter++;

    dtlog_info(TAG,
      "recovery #%" PRId32 " cooling down for %d ms before trying to recover",
      self->recovery_counter,
      self->config.recovery_cooldown_ms);
    dtruntime_sleep_milliseconds(self->config.recovery_cooldown_ms);

    dterr = dtadc_deactivate(self->config.adc_handle);

    if (dterr)
    {
        dtlog_error(TAG, "adc deactivate failed during recovery");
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
dtservice_adc2bq_get_status(dtservice_adc2bq_t* self DTSERVICE_GET_STATUS_ARGS)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(status);

    DTERR_C(dtlock_acquire(self->lock_metrics_access));
    is_locked = true;

    *status = self->status;

cleanup:
    if (is_locked)
        dtlock_release(self->lock_metrics_access);
    return dterr;
}

// --------------------------------------------------------------------------------------------
// return metrics

dterr_t*
dtservice_adc2bq_get_metrics(dtservice_adc2bq_t* self DTSERVICE_GET_METRICS_ARGS)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;

    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(kvp_list);

    DTERR_C(dtlock_acquire(self->lock_metrics_access));
    is_locked = true;

    my_metrics_t metrics_copy = self->metrics;

    is_locked = false;
    DTERR_C(dtlock_release(self->lock_metrics_access));

    char tmp[128];
    sprintf(tmp, "%" PRId32, metrics_copy.rx_byte_count);
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_RX_BYTE_COUNT, tmp));
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_RX_ERROR_MESSAGE, metrics_copy.rx_message));

    sprintf(tmp, "%" PRId32, metrics_copy.tx_byte_count);
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_TX_BYTE_COUNT, tmp));
    DTERR_C(dtkvp_list_set(kvp_list, DTSERVICE_METRIC_TX_ERROR_MESSAGE, metrics_copy.tx_message));

cleanup:
    if (is_locked)
        dtlock_release(self->lock_metrics_access);
    return dterr;
}

// --------------------------------------------------------------------------------------------
// Convert to string

dterr_t*
dtservice_adc2bq_to_string(dtservice_adc2bq_t* self, char* buffer, int32_t buffer_size)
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

    s = dtstr_concat_format(s,
      g,
      "dtservice_adc2bq packing scanlist with %d scans and %d channels into %d bytes from adc: ",
      self->config.scan_count,
      self->config.channel_count,
      self->scanlist_packed_length);

    char tmp[128];
    DTERR_C(dtadc_to_string(self->config.adc_handle, tmp, sizeof(tmp)));

    s = dtstr_concat_format(s, g, "%s", tmp);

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
// Stop, unregister and dispose of the dtservice_adc2bq instance resources
void
dtservice_adc2bq_dispose(dtservice_adc2bq_t* self)
{
    if (self == NULL)
        return;

    if (self->is_configured)
    {
        dtadc_scanlist_dispose(self->scanlist1);
        dtadc_scanlist_dispose(self->scanlist2);
        dtbuffer_dispose(self->scanlist_packed_buffer);
        dtframer_dispose(self->framer);
        dtsemaphore_dispose(self->flipped_semaphore);
    }

    dtlock_dispose(self->lock_metrics_access);
    dtlock_dispose(self->lock_scan_callback);

    memset(self, 0, sizeof(*self));
    dtheaper_free(self);
}

// --------------------------------------------------------------------------------------
// helpers
// --------------------------------------------------------------------------------------
// callback when new ADC scan is ready

static dterr_t*
dtservice_adc2bq__scan_callback(void* arg DTADC_SCAN_FN_ARGS)
{
    dterr_t* dterr = NULL;
    dtservice_adc2bq_t* self = (dtservice_adc2bq_t*)arg;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(scan);

    DTERR_C(dtlock_acquire(self->lock_scan_callback));
    is_locked = true;

    dtadc_scan_t* out_scan = self->scanlist_incoming->scans + self->rx_scan_index;

    // everything up to the channels pointer
    int32_t head_count = (uint8_t*)&scan->channels - (uint8_t*)scan;
    memcpy(out_scan, scan, head_count);

    // channel data
    int32_t byte_count = sizeof(DTADC_SCAN_CHANNEL_READING_T) * self->config.channel_count;
    memcpy(out_scan->channels, scan->channels, byte_count);

    DTERR_C(dtservice_adc2bq__bump_rx_metrics(self, head_count + byte_count, NULL));

    if (scan->sequence_number == 1)
    {
        dtlog_info(TAG, "first scan received, head_count=%d byte_count=%d", head_count, byte_count);
    }

    self->rx_scan_index++;

    if (self->rx_scan_index < self->config.scan_count)
        goto cleanup;

    DTERR_C(dtflipper_release_upper(self->scanlist_flipper));

    // flip the scanlist buffers so the happy loop can encode the full one
    dtflipper_flip(self->scanlist_flipper);

    // signal the happy loop that a new scanlist is ready to be encoded and sent
    DTERR_C(dtsemaphore_post(self->flipped_semaphore));

    // grab control of the upper for filling
    DTERR_C(dtflipper_control_upper(self->scanlist_flipper, (void**)&self->scanlist_incoming));

    self->rx_scan_index = 0;

cleanup:
    if (is_locked)
        dtlock_release(self->lock_scan_callback);
    return dterr;
}

// --------------------------------------------------------------------------------------
// helpers
// ------------------------------------------------------------------------------------

// --------------------------------------------------------------------------------------
// get a buffer from the free bq, or if there isn't one, reuse one from the full bq

static dterr_t*
dtservice_adc2bq__get_buffer(dtservice_adc2bq_t* self, dtbuffer_t** out_buffer)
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
dtservice_adc2bq__bump_rx_metrics(dtservice_adc2bq_t* self, int32_t bytes_received, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock_metrics_access));
    is_locked = true;

    dtservice_adc2bq__bump_error_metric(self, error, self->metrics.rx_message);

    if (!error)
    {
        DTCORE_HELPER_INC32(self->metrics.rx_call_count);
        DTCORE_HELPER_ADD32(self->metrics.rx_byte_count, bytes_received);
    }

cleanup:
    if (is_locked)
        dtlock_release(self->lock_metrics_access);
    return dterr;
}

// --------------------------------------------------------------------------------------
// bump tx metrics

static dterr_t*
dtservice_adc2bq__bump_tx_metrics(dtservice_adc2bq_t* self, int32_t bytes_sent, dterr_t* error)
{
    dterr_t* dterr = NULL;
    bool is_locked = false;
    DTERR_ASSERT_NOT_NULL(self);

    DTERR_C(dtlock_acquire(self->lock_metrics_access));
    is_locked = true;

    dtservice_adc2bq__bump_error_metric(self, error, self->metrics.tx_message);

    if (!error)
    {
        DTCORE_HELPER_INC32(self->metrics.tx_call_count);
        DTCORE_HELPER_ADD32(self->metrics.tx_byte_count, bytes_sent);
    }

cleanup:
    if (is_locked)
        dtlock_release(self->lock_metrics_access);
    return dterr;
}

// --------------------------------------------------------------------------------------
static void
dtservice_adc2bq__bump_error_metric(dtservice_adc2bq_t* self, dterr_t* error, char* metric_message)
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