/*
 * dtservice_registry -- Growable list of service handles with per-entry task configuration.
 *
 * Maintains a heap-allocated array of service handle and task-config pairs that expands
 * in fixed increments as entries are added. Provides indexed retrieval and bulk disposal,
 * forming the input to the dtservices supervisor that assigns each entry its own thread
 * with the recorded stack size, priority, and core affinity.
 *
 * cdox v1.0.2
 */
#pragma once

#include <stdint.h>

#include <dtcore/dterr.h>

#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice.h>

#define DTSERVICE_REGISTRY_INITIAL_CAPACITY 10
#define DTSERVICE_REGISTRY_GROWTH 10

typedef struct dtservice_registry_config_t
{
    int32_t stack_size;           // stack size for the task
    dttasker_priority_t priority; // priority of the task
    int32_t core;                 // core affinity for the task
} dtservice_registry_config_t;

typedef struct dtservice_registry_entry_t
{
    dtservice_handle handle;
    dtservice_registry_config_t config;
} dtservice_registry_entry_t;

typedef struct dtservice_registry_t
{
    dtservice_registry_entry_t* entries;
    int32_t count;
    int32_t capacity;
} dtservice_registry_t;

extern dterr_t*
dtservice_registry_create(dtservice_registry_t** self_ptr);

extern dterr_t*
dtservice_registry_add(dtservice_registry_t* self, dtservice_handle handle, dtservice_registry_config_t* config);

extern dterr_t*
dtservice_registry_get(dtservice_registry_t* self,
  int32_t index,
  dtservice_handle* handle,
  dtservice_registry_config_t* config);

extern void
dtservice_registry_dispose(dtservice_registry_t* self);
