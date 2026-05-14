#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <dtcore/dterr.h>
#include <dtcore/dtheaper.h>
#include <dtcore/dtlog.h>
#include <dtcore/dtunittest.h>

#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>
#include <dtmc_services/dtservice_registry.h>

#include <dtmc_services_tests.h>

#define TAG "test_dtmc_services_dtservice_registry"

// ------------------------------------------------------------------------
// Example: Small, readable "happy path" showing basic registry and retrieval.
static dterr_t*
test_dtmc_services_dtservice_registry_example_basic(void)
{
    dterr_t* dterr = NULL;
    dtservice_handle handle1 = (dtservice_handle)(size_t)0x01;
    dtservice_handle handle2 = (dtservice_handle)(size_t)0x02;
    dtservice_registry_t* registry = NULL;
    dtservice_handle retrieved_handle = NULL;
    dtservice_registry_config_t retrieved_config = { 0 };

    DTERR_C(dtservice_registry_create(&registry));
    DTERR_C(dtservice_registry_add(registry, handle1, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));
    DTERR_C(dtservice_registry_add(registry, handle2, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_BACKGROUND_LOW }));

    DTERR_C(dtservice_registry_get(registry, 0, &retrieved_handle, &retrieved_config));
    DTUNITTEST_ASSERT_TRUE(retrieved_handle == handle1);
    DTUNITTEST_ASSERT_TRUE(retrieved_config.priority == DTTASKER_PRIORITY_NORMAL_MEDIUM);

    DTERR_C(dtservice_registry_get(registry, 1, &retrieved_handle, &retrieved_config));
    DTUNITTEST_ASSERT_TRUE(retrieved_handle == handle2);
    DTUNITTEST_ASSERT_TRUE(retrieved_config.priority == DTTASKER_PRIORITY_BACKGROUND_LOW);

cleanup:
    dtservice_registry_dispose(registry);
    return dterr;
}

// ------------------------------------------------------------------------
// Newly created registry should return NULL handle for any lookup.
static dterr_t*
test_dtmc_services_dtservice_registry_get_from_empty_returns_null(void)
{
    dterr_t* dterr = NULL;
    dtservice_registry_t* registry = NULL;
    dtservice_handle retrieved_handle = (dtservice_handle)(size_t)0x1234;
    dtservice_registry_config_t retrieved_config = { 0 };

    DTERR_C(dtservice_registry_create(&registry));

    DTERR_C(dtservice_registry_get(registry, 0, &retrieved_handle, &retrieved_config));
    DTUNITTEST_ASSERT_TRUE(retrieved_handle == NULL);

    DTERR_C(dtservice_registry_get(registry, 99, &retrieved_handle, &retrieved_config));
    DTUNITTEST_ASSERT_TRUE(retrieved_handle == NULL);

cleanup:
    dtservice_registry_dispose(registry);
    return dterr;
}

// ------------------------------------------------------------------------
// Negative and one-past-end indexes should safely return NULL.
static dterr_t*
test_dtmc_services_dtservice_registry_get_invalid_indexes_return_null(void)
{
    dterr_t* dterr = NULL;
    dtservice_registry_t* registry = NULL;
    dtservice_handle handle1 = (dtservice_handle)(size_t)0x11;
    dtservice_handle handle2 = (dtservice_handle)(size_t)0x22;
    dtservice_handle retrieved_handle = (dtservice_handle)(size_t)0x9999;
    dtservice_registry_config_t retrieved_config = { 0 };

    DTERR_C(dtservice_registry_create(&registry));
    DTERR_C(dtservice_registry_add(registry, handle1, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));
    DTERR_C(dtservice_registry_add(registry, handle2, &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));

    DTERR_C(dtservice_registry_get(registry, -1, &retrieved_handle, &retrieved_config));
    DTUNITTEST_ASSERT_TRUE(retrieved_handle == NULL);

    DTERR_C(dtservice_registry_get(registry, 2, &retrieved_handle, &retrieved_config));
    DTUNITTEST_ASSERT_TRUE(retrieved_handle == NULL);

    DTERR_C(dtservice_registry_get(registry, 1000, &retrieved_handle, &retrieved_config));
    DTUNITTEST_ASSERT_TRUE(retrieved_handle == NULL);

cleanup:
    dtservice_registry_dispose(registry);
    return dterr;
}

// ------------------------------------------------------------------------
// Adding more than initial capacity should grow the registry.
static dterr_t*
test_dtmc_services_dtservice_registry_add_grows_capacity(void)
{
    dterr_t* dterr = NULL;
    dtservice_registry_t* registry = NULL;
    int32_t i = 0;
    int32_t add_count = DTSERVICE_REGISTRY_GROWTH + 5;

    DTERR_C(dtservice_registry_create(&registry));
    DTUNITTEST_ASSERT_TRUE(registry->count == 0);
    DTUNITTEST_ASSERT_TRUE(registry->capacity == DTSERVICE_REGISTRY_INITIAL_CAPACITY);

    for (i = 0; i < add_count; i++)
    {
        DTERR_C(dtservice_registry_add(registry, (dtservice_handle)(size_t)(i + 1), &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_NORMAL_MEDIUM }));
    }

    DTUNITTEST_ASSERT_TRUE(registry->count == add_count);
    DTUNITTEST_ASSERT_TRUE(registry->capacity == DTSERVICE_REGISTRY_INITIAL_CAPACITY + DTSERVICE_REGISTRY_GROWTH);

cleanup:
    dtservice_registry_dispose(registry);
    return dterr;
}

// ------------------------------------------------------------------------
// All entries should survive a growth and preserve insertion order.
static dterr_t*
test_dtmc_services_dtservice_registry_growth_preserves_order(void)
{
    dterr_t* dterr = NULL;
    dtservice_registry_t* registry = NULL;
    dtservice_handle retrieved_handle = NULL;
    dtservice_registry_config_t retrieved_config = { 0 };
    int32_t i = 0;
    int32_t add_count = 2 * DTSERVICE_REGISTRY_GROWTH + 5;

    DTERR_C(dtservice_registry_create(&registry));

    for (i = 0; i < add_count; i++)
    {
        DTERR_C(dtservice_registry_add(registry,
          (dtservice_handle)(size_t)(0x100 + i),
          &(dtservice_registry_config_t){ .priority = DTTASKER_PRIORITY_BACKGROUND_LOWEST + i % 5 }));
    }

    DTUNITTEST_ASSERT_TRUE(registry->count == add_count);
    DTUNITTEST_ASSERT_TRUE(registry->capacity == DTSERVICE_REGISTRY_INITIAL_CAPACITY + 2 * DTSERVICE_REGISTRY_GROWTH);

    for (i = 0; i < add_count; i++)
    {
        DTERR_C(dtservice_registry_get(registry, i, &retrieved_handle, &retrieved_config));
        DTUNITTEST_ASSERT_TRUE(retrieved_handle == (dtservice_handle)(size_t)(0x100 + i));
        DTUNITTEST_ASSERT_TRUE(retrieved_config.priority == DTTASKER_PRIORITY_BACKGROUND_LOWEST + i % 5);
    }

cleanup:
    dtservice_registry_dispose(registry);
    return dterr;
}

// ------------------------------------------------------------------------
void
test_dtmc_services_dtservice_registry(DTUNITTEST_SUITE_ARGS)
{
    // Examples first.
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_registry_example_basic);

    // Additional coverage.
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_registry_get_from_empty_returns_null);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_registry_get_invalid_indexes_return_null);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_registry_add_grows_capacity);
    DTUNITTEST_RUN_TEST(test_dtmc_services_dtservice_registry_growth_preserves_order);
}
