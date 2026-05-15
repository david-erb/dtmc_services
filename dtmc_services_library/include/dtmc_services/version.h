/*
 * version -- Library version identification macros for dtmc_services.
 *
 * Defines DTMC_SERVICES_VERSION_MAJOR, MINOR, and PATCH as integer constants
 * and composes them into a dot-separated version string via
 * preprocessor stringification. The dtack-version-file annotation marks this
 * file for automated version-bump tooling.
 *
 * cdox v1.0.2
 */

#pragma once

// @dtack-version-file DTMC_SERVICES

#define DTMC_SERVICES_VERSION_MAJOR 1
#define DTMC_SERVICES_VERSION_MINOR 1
#define DTMC_SERVICES_VERSION_PATCH 2

#define DTMC_SERVICES_VERSION_STR_(x) #x
#define DTMC_SERVICES_VERSION_STR(x) DTMC_SERVICES_VERSION_STR_(x)
#define DTMC_SERVICES_VERSION                                                                                                  \
    DTMC_SERVICES_VERSION_STR(DTMC_SERVICES_VERSION_MAJOR)                                                                     \
    "." DTMC_SERVICES_VERSION_STR(DTMC_SERVICES_VERSION_MINOR) "." DTMC_SERVICES_VERSION_STR(DTMC_SERVICES_VERSION_PATCH)