/*
 * cvar-hotcold.h
 *
 * Custom variable for SpinFS hot/cold access selection.
 */

#ifndef _CVAR_HOTCOLD_H
#define _CVAR_HOTCOLD_H

#include <stdint.h>
#include "mtwist/mtwist.h"

#define HC_ENTRIES		"entries"
#define HC_HOTPCT		"hotpct"
#define HC_SEED			"seed"

#define HC_ENTRIES_DEFAULT	1000ULL
#define HC_HOTPCT_DEFAULT	10.0

#define VERSION			"0.2.0"
#define USAGE_LEN		2048

typedef struct handle {
	mt_state state;
	uint64_t entries;
	uint64_t hot_count;
	uint64_t cold_count;
	uint64_t cold_next;
} handle_t;

#endif /* _CVAR_HOTCOLD_H */
