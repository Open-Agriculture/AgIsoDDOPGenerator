/*
 * @file c_export_header_test.c
 *
 * @brief Compiles an exported DDOP header as strict C99
 * @author Sujan Dumaru
 *
 * @copyright 2026 The Open-Agriculture developers
 */

/* Nothing uses the pool on purpose: including the header must not warn about it */
#include "example_ddop.h"
