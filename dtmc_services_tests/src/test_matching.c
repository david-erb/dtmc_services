#include <stdio.h>
#include <string.h>

#include <dtcore/dterr.h>
#include <dtcore/dtheaper.h>
#include <dtcore/dtledger.h>
#include <dtcore/dtlog.h>
#include <dtcore/dtunittest.h>

#include <dtmc_services_tests.h>

#define TAG "test_dtmc_services_matching"

// -------------------------------------------------------------------------------
void
test_dtmc_services_matching(DTUNITTEST_SUITE_ARGS)
{
    dtledger_t* ledgers[10] = { 0 };
    {
        int i = 0;
        ledgers[i++] = dtheaper_ledger;
        ledgers[i++] = dterr_ledger;
    }

    unittest_control->ledgers = ledgers;

    DTUNITTEST_RUN_SUITE(test_dtmc_services_dtservice_registry);
    DTUNITTEST_RUN_SUITE(test_dtmc_services_dtservice);
    DTUNITTEST_RUN_SUITE(test_dtmc_services_dtservices);
    DTUNITTEST_RUN_SUITE(test_dtmc_services_dtservice_adc2bq);

    unittest_control->test_setup = NULL;
    unittest_control->test_teardown = NULL;
}
