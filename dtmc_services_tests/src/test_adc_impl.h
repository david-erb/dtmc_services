#pragma once

#include <stdint.h>

#include <dtcore/dterr.h>

#include <dtmc_base/dtadc.h>

#define TEST_ADC_MODEL_NUMBER 22101

#define TEST_ADC_MAX_CHANNELS 8

typedef struct test_dtmc_services_adc_t
{
    DTADC_COMMON_MEMBERS

    int32_t channel_count;
    int32_t scans_to_fire;
    int32_t channel_values[TEST_ADC_MAX_CHANNELS];

    int32_t activate_call_count;
    int32_t deactivate_call_count;
} test_dtmc_services_adc_t;

extern dterr_t*
test_dtmc_services_adc_create(
  test_dtmc_services_adc_t** self_ptr, int32_t channel_count, int32_t scans_to_fire);

extern void
test_dtmc_services_adc_dispose(test_dtmc_services_adc_t* self);
