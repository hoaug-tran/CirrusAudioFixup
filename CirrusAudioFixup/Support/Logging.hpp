// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "Support/BuildConfig.hpp"

#if defined(__APPLE__) && (defined(KERNEL) || defined(_KERNEL) || defined(__KERNEL__))
#include <IOKit/IOLib.h>
#ifndef IOMallocData
#define IOMallocData(size) IOMalloc(size)
#define IOFreeData(ptr, size) IOFree(ptr, size)
#endif
#else
#include <stdio.h>
#define IOLog(fmt, ...) printf(fmt, ##__VA_ARGS__)
#endif

// Set at startup from the build type and the -cirrusdbg boot argument.
extern bool gCirrusDebug;

#define CIRRUS_LOG_PREFIX "CirrusAudioFixup: "

/* Logs a message if verbose logging is on. Release builds turn it on with -cirrusdbg. */
#ifndef CIRRUS_LOG
#define CIRRUS_LOG(fmt, ...)                                                                                                               \
    do {                                                                                                                                   \
        if (gCirrusDebug) {                                                                                                                \
            IOLog(CIRRUS_LOG_PREFIX fmt "\n", ##__VA_ARGS__);                                                                              \
        }                                                                                                                                  \
    } while (0)
#endif

/* Logs an error. Always enabled. */
#ifndef CIRRUS_ERR
#define CIRRUS_ERR(fmt, ...) IOLog(CIRRUS_LOG_PREFIX "ERROR: " fmt "\n", ##__VA_ARGS__)
#endif
