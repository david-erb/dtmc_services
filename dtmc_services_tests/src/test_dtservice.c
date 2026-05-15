#include <stdint.h>

#include <dtcore/dterr.h>
#include <dtcore/dtunittest.h>

#include <dtmc_services/dtservice.h>

#include <dtmc_services_tests.h>

#include "test_service_impl.h"

// -----------------------------------------------------------------------
static void
test_service__run_happy_loop_cycle(dtservice_handle handle)
{
    for (;;)
    {
        dterr_t* dterr = dtservice_happy_loop(handle);
        if (dterr == NULL)
            break;
        dterr_dispose(dterr);
        dterr = NULL;
        dterr = dtservice_recover(handle);
        if (dterr != NULL)
        {
            dterr_dispose(dterr);
            break;
        }
    }
}

// -----------------------------------------------------------------------
// Example: single successful happy_loop via the facade.
static dterr_t*
test_dtmc_services_dtservice_example_basic(void)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* svc = NULL;

    DTERR_C(test_dtmc_services_service_create(&svc, 0));

    DTERR_C(dtservice_happy_loop((dtservice_handle)svc));

    DTUNITTEST_ASSERT_TRUE(svc->happy_loop_call_count == 1);
    DTUNITTEST_ASSERT_TRUE(svc->recover_call_count == 0);

cleanup:
    test_dtmc_services_service_dispose(svc);
    return dterr;
}

// -----------------------------------------------------------------------
// happy_loop/recover cycle: service fails N times then succeeds.
static dterr_t*
test_dtmc_services_dtservice_happy_loop_recover_cycle(void)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* svc = NULL;
    int32_t fail_count = 3;

    DTERR_C(test_dtmc_services_service_create(&svc, fail_count));

    test_service__run_happy_loop_cycle((dtservice_handle)svc);

    DTUNITTEST_ASSERT_TRUE(svc->happy_loop_call_count == fail_count + 1);
    DTUNITTEST_ASSERT_TRUE(svc->recover_call_count == fail_count);

cleanup:
    test_dtmc_services_service_dispose(svc);
    return dterr;
}

// -----------------------------------------------------------------------
// get_status and to_string dispatch correctly through the facade.
static dterr_t*
test_dtmc_services_dtservice_get_status_and_to_string(void)
{
    dterr_t* dterr = NULL;
    test_dtmc_services_service_t* svc = NULL;
    dtservice_status_t status = { 0 };
    char buf[64] = { 0 };

    DTERR_C(test_dtmc_services_service_create(&svc, 0));

    DTERR_C(dtservice_get_status((dtservice_handle)svc, &status));
    DTUNITTEST_ASSERT_TRUE(status.state == DTSERVICE_STATE_ACTIVE);
    DTUNITTEST_ASSERT_TRUE(svc->get_status_call_count == 1);

    DTERR_C(dtservice_to_string((dtservice_handle)svc, buf, sizeof(buf)));
    DTUNITTEST_ASSERT_TRUE(svc->to_string_call_count == 1);
    DTUNITTEST_ASSERT_TRUE(buf[0] != '\0');

cleanup:
    test_dtmc_services_service_dispose(svc);
    return dterr;
}

// -----------------------------------------------------------------------
void
test_dtmc_services_dtservice(DTUNITTEST_SUITE_ARGS)
{
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_example_basic);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_happy_loop_recover_cycle);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_get_status_and_to_string);
}
