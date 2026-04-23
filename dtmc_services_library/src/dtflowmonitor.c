#include <stdbool.h>
#include <stdint.h>

#include <dtcore/dterr.h>
#include <dtcore/dtkvp.h>
#include <dtcore/dtlog.h>
#include <dtcore/dtparse.h>
#include <dtcore/dtstr.h>

#include <dtmc_base/dtruntime.h>

#include <dtmc_services/dtflowmonitor.h>
#include <dtmc_services/dtservice.h>

#define TAG "dtflowmonitor"

// -----------------------------------------------------------------------------
dterr_t*
dtflowmonitor_init(dtflowmonitor_t* self)
{
    dterr_t* dterr = NULL;
    DTERR_ASSERT_NOT_NULL(self);

    memset(self, 0, sizeof(*self));

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
static dterr_t*
svc__get_metric_int32(dtkvp_list_t* kvp_list, const char* key, int32_t* out_value)
{
    dterr_t* dterr = NULL;
    const char* value = NULL;
    DTERR_C(dtkvp_list_get(kvp_list, key, &value));

    if (value != NULL)
        dtparse_int32(value, out_value);
    else
        *out_value = -1;

cleanup:
    return dterr;
}

// --------------------------------------------------------------------------------------
static dterr_t*
svc__get_metric_string(dtkvp_list_t* kvp_list, const char* key, const char** out_value)
{
    dterr_t* dterr = NULL;
    const char* value = NULL;
    DTERR_C(dtkvp_list_get(kvp_list, key, &value));

    if (value != NULL)
        *out_value = value;
    else
        *out_value = "-";

cleanup:
    return dterr;
}

// -----------------------------------------------------------------------------
dterr_t*
dtflowmonitor_concat_rxtx(dtflowmonitor_t* self,
  dtservice_handle service_handle,
  dtruntime_milliseconds_t now,
  char* in_str,
  const char* separator,
  char** out_str)
{
    dterr_t* dterr = NULL;
    dtkvp_list_t kvp_list = { 0 };
    DTERR_ASSERT_NOT_NULL(self);
    DTERR_ASSERT_NOT_NULL(service_handle);
    DTERR_ASSERT_NOT_NULL(out_str);

    int32_t this_rx_byte_count = 0;
    int32_t this_tx_byte_count = 0;

    DTERR_C(dtkvp_list_init(&kvp_list));

    DTERR_C(dtservice_get_metrics(service_handle, &kvp_list));

    DTERR_C(svc__get_metric_int32(&kvp_list, DTSERVICE_METRIC_RX_BYTE_COUNT, &this_rx_byte_count));

    DTERR_C(svc__get_metric_int32(&kvp_list, DTSERVICE_METRIC_TX_BYTE_COUNT, &this_tx_byte_count));
    int32_t diff_rx_byte_count = this_rx_byte_count - self->last_rx_byte_count;
    int32_t diff_tx_byte_count = this_tx_byte_count - self->last_tx_byte_count;

    self->last_rx_byte_count = this_rx_byte_count;
    self->last_tx_byte_count = this_tx_byte_count;

    const char* rx_error_message = NULL;
    const char* tx_error_message = NULL;
    svc__get_metric_string(&kvp_list, DTSERVICE_METRIC_RX_ERROR_MESSAGE, &rx_error_message);
    svc__get_metric_string(&kvp_list, DTSERVICE_METRIC_TX_ERROR_MESSAGE, &tx_error_message);

#define MAXI 48
#define MAXS "48"
    char rx_error_message_trunc[MAXI];
    char tx_error_message_trunc[MAXI];
    strncpy(rx_error_message_trunc, rx_error_message, MAXI - 1);
    rx_error_message_trunc[MAXI - 1] = '\0';
    strncpy(tx_error_message_trunc, tx_error_message, MAXI - 1);
    tx_error_message_trunc[MAXI - 1] = '\0';
    if (strlen(rx_error_message) > MAXI)
        strcpy(&rx_error_message_trunc[MAXI - 4], "...");
    if (strlen(tx_error_message) > MAXI)
        strcpy(&tx_error_message_trunc[MAXI - 4], "...");

    *out_str = dtstr_concat_format(in_str,
      separator,
      "%s: %5" PRId32 " -> %5" PRId32 " | %-" MAXS "s | %-" MAXS "s",
      self->name,
      diff_rx_byte_count,
      diff_tx_byte_count,
      rx_error_message_trunc,
      tx_error_message_trunc);
cleanup:
    dtkvp_list_dispose(&kvp_list);
    return dterr;
}

// -----------------------------------------------------------------------------
void
dtflowmonitor_dispose(dtflowmonitor_t* self)
{
    if (self == NULL)
        return;

    memset(self, 0, sizeof(*self));
}
