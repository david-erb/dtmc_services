#include <stdint.h>

#include <dtcore/dterr.h>
#include <dtcore/dtlog.h>
#include <dtcore/dtstr.h>
#include <dtcore/dtunittest.h>

#include <dtmc_base/dtruntime.h>
#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_registry.h>
#include <dtmc_services/dtservices.h>

#include <dtmc_services_tests.h>

#include "test_service_impl.h"

#define TAG "test_dtmc_services_dtservices"

// -----------------------------------------------------------------------
static dterr_t*
services_run_until_stopped(dtservices_t* services)
{
    dterr_t* dterr = NULL;
    bool should_stop = false;
    while (!should_stop)
    {
        // short sleep to give the service thread(s) a chance to run and call stop_poll_fn if they're looping until stopped
        dtruntime_sleep_milliseconds(100);
        DTERR_C(dtservices_poll(services, &should_stop));
    }
    DTERR_C(dtservices_stop(services));
    bool was_any_timeout = false;
    DTERR_C(dtservices_join(services, 5000, &was_any_timeout));
cleanup:
    return dterr;
}

// -----------------------------------------------------------------------
// Example: one service with no failures runs to completion.
static dterr_t*
test_dtmc_services_dtservices_example_basic(void)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* svc = NULL;
    dtservice_registry_t* registry = NULL;
    dtservices_t* services = NULL;

    DTERR_C(test_dtmc_services_service_create(&svc, 0));

    DTERR_C(dtservice_registry_create(&registry));
    DTERR_C(dtservice_registry_add(
      registry, (dtservice_handle)svc, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));

    DTERR_C(dtservices_create(&services, registry));
    DTERR_C(dtservices_start(services));
    DTERR_C(services_run_until_stopped(services));

    DTUNITTEST_ASSERT_TRUE(svc->happy_loop_call_count == 1);
    DTUNITTEST_ASSERT_TRUE(svc->recover_call_count == 0);

cleanup:
    dtservices_dispose(services);
    dtservice_registry_dispose(registry);
    test_dtmc_services_service_dispose(svc);
    return dterr;
}

// -----------------------------------------------------------------------
// Three services with different fail counts all run their full cycles.
// After monitoring, every service should show happy_loop == fail_count + 1
// and recover == fail_count regardless of which thread the monitor joined first.
static dterr_t*
test_dtmc_services_dtservices_multiple_with_recovery(void)
{
    dterr_t* dterr = NULL;
    int32_t const svc_count = 3;
    int32_t const fail_counts[3] = { 0, 2, 1 };
    test_dtmc_services_service_t* svc[3] = { NULL };
    dtservice_registry_t* registry = NULL;
    dtservices_t* services = NULL;

    DTERR_C(dtservice_registry_create(&registry));

    for (int32_t i = 0; i < svc_count; i++)
    {
        DTERR_C(test_dtmc_services_service_create(&svc[i], fail_counts[i]));
        DTERR_C(dtservice_registry_add(
          registry, (dtservice_handle)svc[i], &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));
    }

    DTERR_C(dtservices_create(&services, registry));
    DTERR_C(dtservices_start(services));
    DTERR_C(services_run_until_stopped(services));

    for (int32_t i = 0; i < svc_count; i++)
    {
        DTUNITTEST_ASSERT_TRUE(svc[i]->happy_loop_call_count == fail_counts[i] + 1);
        DTUNITTEST_ASSERT_TRUE(svc[i]->recover_call_count == fail_counts[i]);
    }

cleanup:
    dtservices_dispose(services);
    dtservice_registry_dispose(registry);
    for (int32_t i = 0; i < svc_count; i++)
        test_dtmc_services_service_dispose(svc[i]);
    return dterr;
}

// -----------------------------------------------------------------------
// concat_format on a single service emits index, service description, and state.
static dterr_t*
test_dtmc_services_dtservices_concat_format_single(void)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* svc = NULL;
    dtservice_registry_t* registry = NULL;
    dtservices_t* services = NULL;
    char* out = NULL;

    DTERR_C(test_dtmc_services_service_create(&svc, 0));

    DTERR_C(dtservice_registry_create(&registry));
    DTERR_C(dtservice_registry_add(
      registry, (dtservice_handle)svc, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));

    DTERR_C(dtservices_create(&services, registry));
    DTERR_C(dtservices_start(services));
    DTERR_C(services_run_until_stopped(services));

    DTERR_C(dtservices_concat_format(services, &out));

    DTUNITTEST_ASSERT_NOT_NULL(out);
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "[0]");
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "test_service(fail_count=0)");
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "state=active");

cleanup:
    dtstr_dispose(out);
    dtservices_dispose(services);
    dtservice_registry_dispose(registry);
    test_dtmc_services_service_dispose(svc);
    return dterr;
}

// -----------------------------------------------------------------------
// concat_format on multiple services emits an indexed line for each.
static dterr_t*
test_dtmc_services_dtservices_concat_format_multiple(void)
{
    dterr_t* dterr = NULL;
    int32_t const svc_count = 3;
    test_dtmc_services_service_t* svc[3] = { NULL };
    dtservice_registry_t* registry = NULL;
    dtservices_t* services = NULL;
    char* out = NULL;

    DTERR_C(dtservice_registry_create(&registry));
    for (int32_t i = 0; i < svc_count; i++)
    {
        DTERR_C(test_dtmc_services_service_create(&svc[i], 0));
        DTERR_C(dtservice_registry_add(
          registry, (dtservice_handle)svc[i], &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));
    }

    DTERR_C(dtservices_create(&services, registry));
    DTERR_C(dtservices_start(services));
    DTERR_C(services_run_until_stopped(services));

    DTERR_C(dtservices_concat_format(services, &out));

    DTUNITTEST_ASSERT_NOT_NULL(out);
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "[0]");
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "[1]");
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "[2]");

cleanup:
    dtstr_dispose(out);
    dtservices_dispose(services);
    dtservice_registry_dispose(registry);
    for (int32_t i = 0; i < svc_count; i++)
        test_dtmc_services_service_dispose(svc[i]);
    return dterr;
}

// -----------------------------------------------------------------------
// concat_format includes the error message when get_status reports one.
static dterr_t*
test_dtmc_services_dtservices_concat_format_with_error(void)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* svc = NULL;
    dtservice_registry_t* registry = NULL;
    dtservices_t* services = NULL;
    char* out = NULL;

    DTERR_C(test_dtmc_services_service_create(&svc, 0));

    DTERR_C(dtservice_registry_create(&registry));
    DTERR_C(dtservice_registry_add(
      registry, (dtservice_handle)svc, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));

    DTERR_C(dtservices_create(&services, registry));
    DTERR_C(dtservices_start(services));
    DTERR_C(services_run_until_stopped(services));

    svc->configured_state = DTSERVICE_STATE_ERROR;
    svc->configured_status_dterr = dterr_new(DTERR_FAIL, DTERR_LOC, NULL, "simulated status error");

    DTERR_C(dtservices_concat_format(services, &out));

    DTUNITTEST_ASSERT_NOT_NULL(out);
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "state=error");
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "error:");
    DTUNITTEST_ASSERT_HAS_SUBSTRING(out, "simulated status error");

cleanup:
    dtstr_dispose(out);
    dtservices_dispose(services);
    dtservice_registry_dispose(registry);
    test_dtmc_services_service_dispose(svc);
    return dterr;
}

// -----------------------------------------------------------------------
// dtservices_stop causes a looping service to exit via the stop_poll path.
// The service loops indefinitely until its stop_poll_fn returns should_stop=true.
// dtservices_stop sets the flag; monitor completes once the service exits cleanly.
static dterr_t*
test_dtmc_services_dtservices_stop_poll(void)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* svc = NULL;
    dtservice_registry_t* registry = NULL;
    dtservices_t* services = NULL;

    DTERR_C(test_dtmc_services_service_create(&svc, 0));
    svc->loops_until_stopped = true;

    DTERR_C(dtservice_registry_create(&registry));
    DTERR_C(dtservice_registry_add(
      registry, (dtservice_handle)svc, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));

    DTERR_C(dtservices_create(&services, registry));
    DTERR_C(dtservices_start(services));
    DTERR_C(dtservices_stop(services));
    DTERR_C(services_run_until_stopped(services));

    DTUNITTEST_ASSERT_TRUE(svc->set_stop_poll_call_count == 1);
    DTUNITTEST_ASSERT_TRUE(svc->stop_poll_call_count > 0);
    DTUNITTEST_ASSERT_TRUE(svc->happy_loop_call_count == 1);
    DTUNITTEST_ASSERT_TRUE(svc->recover_call_count == 0);

cleanup:
    dtservices_dispose(services);
    dtservice_registry_dispose(registry);
    test_dtmc_services_service_dispose(svc);
    return dterr;
}

// -----------------------------------------------------------------------
void
test_dtmc_services_dtservices(DTUNITTEST_SUITE_ARGS)
{
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservices_example_basic);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservices_multiple_with_recovery);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservices_concat_format_single);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservices_concat_format_multiple);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservices_concat_format_with_error);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservices_stop_poll);
}
