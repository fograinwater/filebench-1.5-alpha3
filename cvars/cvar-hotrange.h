/*
 * cvar-hotrange.h
 *
 * Custom variable for SpinFS hot-range access selection.
 */

#ifndef _CVAR_HOTRANGE_H
#define _CVAR_HOTRANGE_H

#include <stdint.h>
#include "mtwist/mtwist.h"

#define HR_ENTRIES		"entries"
#define HR_HOTPCT		"hotpct"
#define HR_MINRANGE		"minrange"
#define HR_MAXRANGE		"maxrange"
#define HR_SEED			"seed"

#define HR_ENTRIES_DEFAULT	1000ULL
#define HR_HOTPCT_DEFAULT	10.0
#define HR_MINRANGE_DEFAULT	1024ULL
#define HR_MAXRANGE_DEFAULT	8192ULL
#define HR_SEED_DEFAULT		1ULL

#define VERSION			"0.1.0"
#define USAGE_LEN		2048

typedef struct handle {
	mt_state state;
	uint64_t entries;
	uint64_t hot_count;
	uint64_t cold_count;
	uint64_t range_count;
	uint64_t cold_next;
	uint64_t cold_candidate;
	uint64_t current_range;
	uint64_t current_offset;
	uint64_t data[];
} handle_t;

#endif /* _CVAR_HOTRANGE_H */
