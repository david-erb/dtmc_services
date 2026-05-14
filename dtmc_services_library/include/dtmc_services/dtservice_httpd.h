/*
 * dtservice_httpd -- Service that runs an HTTP server under the dtservice lifecycle.
 *
 * Wraps a dthttpd instance in the happy_loop/recover pattern so the HTTP server
 * participates in supervised multi-service execution. On error, a configurable cooldown
 * elapses before the server is stopped, joined with a bounded timeout, and restarted.
 * An associated dtrpc_registry wires POST endpoints at configure time.
 *
 * cdox v1.0.2
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <dtcore/dterr.h>
#include <dtcore/dtrpc_registry.h>

#include <dtmc_base/dthttpd.h>
#include <dtmc_base/dttasker.h>

// forward declare the svc's privates
typedef struct dtservice_httpd_t dtservice_httpd_t;

// how the svc can be configured
typedef struct dtservice_httpd_config_t
{
    dthttpd_handle httpserver_handle;
    dtrpc_registry_t* rpc_registry;

    // how long to wait before attempting recovery after an error
    int32_t recovery_cooldown_ms;

    // how long to wait for the httpd to stop/join during recovery before giving up and returning an error
    int32_t recovery_join_timeout_ms;

} dtservice_httpd_config_t;

extern dterr_t*
dtservice_httpd_create(dtservice_httpd_t** self);
extern dterr_t*
dtservice_httpd_init(dtservice_httpd_t* self);
extern dterr_t*
dtservice_httpd_configure(dtservice_httpd_t* self, dtservice_httpd_config_t* config);
extern dterr_t*
dtservice_httpd_happy_loop(dtservice_httpd_t* self);
extern dterr_t*
dtservice_httpd_recover(dtservice_httpd_t* self);
extern void
dtservice_httpd_dispose(dtservice_httpd_t* self);

// -----------------------------------------------------------------------------
// Interface plumbing (dtservice facade implementation).

DTSERVICE_DECLARE_API(dtservice_httpd);
