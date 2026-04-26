/*
 * dtmc_services -- Library flavor and version identification macros.
 *
 * Provides DTMC_SERVICES_VERSION string constants that identify the library build at runtime.
 * Used by dtruntime and diagnostic routines to report the active library variant in environment tables and
 * log output.
 *
 * This file is processed by tooling in the automated build system.
 * It's important to maintain the structure and formatting of the version macros for compatibility with version parsing scripts.
 *
 * cdox v1.0.2.1
 */

#pragma once

// @dtack-version-file DTMC_SERVICES

#define DTMC_SERVICES_VERSION_MAJOR 1
#define DTMC_SERVICES_VERSION_MINOR 0
#define DTMC_SERVICES_VERSION_PATCH 3

#define DTMC_SERVICES_VERSION_STR_(x) #x
#define DTMC_SERVICES_VERSION_STR(x) DTMC_SERVICES_VERSION_STR_(x)
#define DTMC_SERVICES_VERSION                                                                                                      \
    DTMC_SERVICES_VERSION_STR(DTMC_SERVICES_VERSION_MAJOR)                                                                             \
    "." DTMC_SERVICES_VERSION_STR(DTMC_SERVICES_VERSION_MINOR) "." DTMC_SERVICES_VERSION_STR(DTMC_SERVICES_VERSION_PATCH)