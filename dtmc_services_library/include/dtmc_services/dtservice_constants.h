/*
 * dtservice_constants -- Integer model-number assignments for all service types.
 *
 * Auto-generated from YAML. Maps each service variant (iox2bq, bq2iox, adc2bq, bq2cb,
 * bq2adc, bq2framed_iox, httpd) to a unique integer constant in the 31000 range,
 * consumed by the dtservice vtable registry to route dispatch calls to the correct
 * implementation.
 *
 * cdox v1.0.2
 */
// Auto-generated from YAML
#pragma once

#define DTSERVICE_CONSTANTS_SERVICE_MODEL_NUMBER_START 31000

#define DTSERVICE_CONSTANTS_SERVICE_MODEL_IOX2BQ 31001
#define DTSERVICE_CONSTANTS_SERVICE_MODEL_BQ2IOX 31002
#define DTSERVICE_CONSTANTS_SERVICE_MODEL_ADC2BQ 31003
#define DTSERVICE_CONSTANTS_SERVICE_MODEL_BQ2CB 31004
#define DTSERVICE_CONSTANTS_SERVICE_MODEL_BQ2ADC 31005
#define DTSERVICE_CONSTANTS_SERVICE_MODEL_BQ2FRAMED_IOX 31006
#define DTSERVICE_CONSTANTS_SERVICE_MODEL_HTTPD 31007
