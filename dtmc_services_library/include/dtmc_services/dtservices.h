/*
 * dtservices -- Supervisor that runs a registry of services, each in its own thread.
 *
 * Launches each registered service in a dedicated thread where the happy_loop/recover
 * cycle repeats until the loop exits cleanly. Exposes a poll-based shutdown protocol:
 * the owner sleeps, calls dtservices_poll to test completion, then calls stop, join,
 * and dispose in sequence. Diagnostic helpers format per-service state strings and
 * flow-monitor output for logging.
 *
 * cdox v1.0.2
 */
#pragma once

#include <stdbool.h>

#include <dtcore/dterr.h>

#include <dtmc_base/dttasker.h>

#include <dtmc_services/dtservice_registry.h>

struct dtservices_t;
typedef struct dtservices_t dtservices_t;

extern dterr_t*
dtservices_create(dtservices_t** self_ptr, dtservice_registry_t* registry);

extern dterr_t*
dtservices_start(dtservices_t* self);

extern dterr_t*
dtservices_stop(dtservices_t* self);

extern dterr_t*
dtservices_poll(dtservices_t* self, bool* should_stop);

extern dterr_t*
dtservices_join(dtservices_t* self, dttimeout_millis_t timeout_millis, bool* was_any_timeout);

extern dterr_t*
dtservices_concat_format(dtservices_t* self, char** out_str);

extern dterr_t*
dtservices_flowmonitor(dtservices_t* self, char** out_str);

extern void
dtservices_dispose(dtservices_t* self);
