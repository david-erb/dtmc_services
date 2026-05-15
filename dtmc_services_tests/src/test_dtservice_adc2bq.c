#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <dtcore/dtbuffer.h>
#include <dtcore/dterr.h>
#include <dtcore/dtunittest.h>
#include <dtcore/dttimeout.h>

#include <dtmc_base/dtadc.h>
#include <dtmc_base/dtbufferqueue.h>
#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_adc2bq.h>

#include <dtmc_services_tests.h>

#include "test_adc_impl.h"

#define TEST_SCAN_COUNT    4
#define TEST_CHANNEL_COUNT 2
#define TEST_BUFFER_SIZE   256
#define TEST_BQ_CAPACITY   8
#define TEST_POLL_MS       10

// --------------------------------------------------------------------------------------

static dterr_t*
test_stop_always(void* ctx, bool* should_stop)
{
    (void)ctx;
    *should_stop = true;
    return NULL;
}

// Wrapper so dtservice_adc2bq_happy_loop can be used as a dttasker entry point.
static dterr_t*
test_happy_loop_entry(void* arg, dttasker_handle tasker_handle)
{
    dtservice_adc2bq_t* service = (dtservice_adc2bq_t*)arg;
    dterr_t* err                = dttasker_ready(tasker_handle);
    if (err != NULL)
        return err;
    return dtservice_adc2bq_happy_loop(service);
}

// --------------------------------------------------------------------------------------
// Drain a queue and dispose every buffer found in it.

static void
test_drain_bq(dtbufferqueue_handle bq)
{
    if (bq == NULL)
        return;
    for (;;)
    {
        dtbuffer_t* b       = NULL;
        bool        timeout = false;
        dterr_t*    err     = dtbufferqueue_get(bq, &b, DTTIMEOUT_NOWAIT, &timeout);
        dterr_dispose(err);
        if (timeout)
            break;
        dtbuffer_dispose(b);
    }
}

// --------------------------------------------------------------------------------------
// configure: happy path succeeds; double configure returns an error.

static dterr_t*
test_dtmc_services_dtservice_adc2bq_configure(void)
{
    dterr_t*              dterr    = NULL;
    test_dtmc_services_adc_t* test_adc = NULL;
    dtbufferqueue_handle  free_bq  = NULL;
    dtbufferqueue_handle  full_bq  = NULL;
    dtservice_adc2bq_t*   service  = NULL;
    char                  str_buf[128];

    DTERR_C(test_dtmc_services_adc_create(&test_adc, TEST_CHANNEL_COUNT, 0));
    DTERR_C(dtbufferqueue_create(&free_bq, TEST_BQ_CAPACITY, false));
    DTERR_C(dtbufferqueue_create(&full_bq, TEST_BQ_CAPACITY, false));
    DTERR_C(dtservice_adc2bq_create(&service));

    dtservice_adc2bq_config_t cfg = {
        .adc_handle              = (dtadc_handle)test_adc,
        .allocated_buffer_length = TEST_BUFFER_SIZE,
        .free_bq                 = free_bq,
        .full_bq                 = full_bq,
        .scan_count              = TEST_SCAN_COUNT,
        .channel_count           = TEST_CHANNEL_COUNT,
        .poll_timeout_ms         = TEST_POLL_MS,
        .framer_topic            = "test",
    };
    DTERR_C(dtservice_adc2bq_configure(service, &cfg));

    // to_string works after configure
    DTERR_C(dtservice_to_string((dtservice_handle)service, str_buf, sizeof(str_buf)));
    DTUNITTEST_ASSERT_TRUE(str_buf[0] != '\0');

    // a second configure on the same instance must fail
    dterr_t* err2 = dtservice_adc2bq_configure(service, &cfg);
    DTUNITTEST_ASSERT_NOT_NULL(err2);
    dterr_dispose(err2);

cleanup:
    dtservice_adc2bq_dispose(service);
    dtbufferqueue_dispose(free_bq);
    dtbufferqueue_dispose(full_bq);
    test_dtmc_services_adc_dispose(test_adc);
    return dterr;
}

// --------------------------------------------------------------------------------------
// happy_loop: test ADC fires one complete batch of scans synchronously
// from inside dtadc_activate; the service encodes them into a framed
// buffer and puts it on full_bq; then the stop poll fn stops the loop.

static dterr_t*
test_dtmc_services_dtservice_adc2bq_produces_frame(void)
{
    dterr_t*             dterr    = NULL;
    test_dtmc_services_adc_t* test_adc = NULL;
    dtservice_adc2bq_t*  service  = NULL;
    dtbufferqueue_handle free_bq  = NULL;
    dtbufferqueue_handle full_bq  = NULL;
    dttasker_handle      task     = NULL;
    dtbuffer_t*          buf      = NULL;

    // ADC fires exactly one complete batch: TEST_SCAN_COUNT scans
    DTERR_C(test_dtmc_services_adc_create(&test_adc, TEST_CHANNEL_COUNT, TEST_SCAN_COUNT));
    test_adc->channel_values[0] = 1000;
    test_adc->channel_values[1] = 2000;

    DTERR_C(dtbufferqueue_create(&free_bq, TEST_BQ_CAPACITY, false));
    DTERR_C(dtbufferqueue_create(&full_bq, TEST_BQ_CAPACITY, false));

    for (int32_t i = 0; i < TEST_BQ_CAPACITY; i++)
    {
        dtbuffer_t* b  = NULL;
        bool        wt = false;
        DTERR_C(dtbuffer_create(&b, TEST_BUFFER_SIZE));
        DTERR_C(dtbufferqueue_put(free_bq, b, DTTIMEOUT_NOWAIT, &wt));
    }

    DTERR_C(dtservice_adc2bq_create(&service));

    dtservice_adc2bq_config_t cfg = {
        .adc_handle              = (dtadc_handle)test_adc,
        .allocated_buffer_length = TEST_BUFFER_SIZE,
        .free_bq                 = free_bq,
        .full_bq                 = full_bq,
        .scan_count              = TEST_SCAN_COUNT,
        .channel_count           = TEST_CHANNEL_COUNT,
        .poll_timeout_ms         = TEST_POLL_MS,
        .framer_topic            = "adc",
    };
    DTERR_C(dtservice_adc2bq_configure(service, &cfg));
    DTERR_C(dtservice_set_stop_poll((dtservice_handle)service, test_stop_always, NULL));

    dttasker_config_t task_cfg = {
        .name                   = "adc2bq_test",
        .tasker_entry_point_fn  = test_happy_loop_entry,
        .tasker_entry_point_arg = service,
        .stack_size             = 8192,
        .priority               = DTTASKER_PRIORITY_NORMAL_MEDIUM,
    };
    DTERR_C(dttasker_create(&task, &task_cfg));
    DTERR_C(dttasker_start(task));

    bool was_timeout = false;
    DTERR_C(dttasker_join(task, 1000, &was_timeout));
    DTUNITTEST_ASSERT_TRUE(!was_timeout);

    DTUNITTEST_ASSERT_INT(test_adc->activate_call_count, ==, 1);

    bool was_timeout2 = false;
    DTERR_C(dtbufferqueue_get(full_bq, &buf, DTTIMEOUT_NOWAIT, &was_timeout2));
    DTUNITTEST_ASSERT_TRUE(!was_timeout2);
    DTUNITTEST_ASSERT_NOT_NULL(buf);
    DTUNITTEST_ASSERT_TRUE(buf->length > 0);

cleanup:
    dtbuffer_dispose(buf);
    test_drain_bq(free_bq);
    test_drain_bq(full_bq);
    dttasker_dispose(task);
    dtservice_adc2bq_dispose(service);
    dtbufferqueue_dispose(free_bq);
    dtbufferqueue_dispose(full_bq);
    test_dtmc_services_adc_dispose(test_adc);
    return dterr;
}

// --------------------------------------------------------------------------------------
void
test_dtmc_services_dtservice_adc2bq(DTUNITTEST_SUITE_ARGS)
{
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_adc2bq_configure);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_adc2bq_produces_frame);
}
