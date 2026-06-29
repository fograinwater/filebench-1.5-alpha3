/*
 * cvar-hotrange.c
 *
 * Custom variable for SpinFS hot-range file index selection.
 *
 * Hot files are selected as non-overlapping ranges in the whole file-number
 * space. Each generated value selects hot data with 90% probability and cold
 * data with 10% probability. Hot accesses walk sequentially inside a chosen
 * hot range; cold accesses walk all non-hot files sequentially and wrap.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cvar.h"
#include "cvar_trace.h"
#include "cvar_tokens.h"
#include "cvar-hotrange.h"

static char usage[USAGE_LEN + 1] = {0};

static uint64_t rand_bounded(mt_state *state, uint64_t limit);
static uint64_t parse_u64(const char *s, uint64_t defval);
static uint64_t lcg_next(uint64_t *state);
static int build_ranges(uint64_t *starts, uint64_t *lens, uint64_t entries,
    uint64_t hot_count, uint64_t minrange, uint64_t maxrange, uint64_t seed,
    uint64_t *range_count);
static int is_hot(uint64_t index, uint64_t *starts, uint64_t *lens,
    uint64_t range_count);
static uint64_t next_cold_index(handle_t *h, uint64_t *starts,
    uint64_t *lens);

void *cvar_alloc_handle(const char *cvar_parameters,
		void *(*cvar_malloc)(size_t size), void (*cvar_free)(void *cvar_ptr))
{
	cvar_token_t *list_head = NULL;
	cvar_token_t *t;
	handle_t params;
	handle_t *state = NULL;
	uint64_t hotpct_scaled;
	uint64_t minrange = HR_MINRANGE_DEFAULT;
	uint64_t maxrange = HR_MAXRANGE_DEFAULT;
	uint64_t seed = HR_SEED_DEFAULT;
	uint64_t *starts = NULL;
	uint64_t *lens = NULL;
	uint64_t range_capacity;
	uint64_t range_count = 0;
	uint64_t cold_count;
	uint64_t i;
	size_t alloc_size;
	int ret;

	memset(&params, 0, sizeof(params));
	params.entries = HR_ENTRIES_DEFAULT;

	ret = tokenize(cvar_parameters, DEFAULT_PARAMETER_DELIMITER,
	    DEFAULT_KEY_VALUE_DELIMITER, &list_head);
	if (ret)
		goto out;

	t = find_token(list_head, HR_ENTRIES);
	if (t && t->value) {
		t->used = 1;
		params.entries = parse_u64(t->value, HR_ENTRIES_DEFAULT);
	}

	t = find_token(list_head, HR_HOTPCT);
	if (t && t->value) {
		double hotpct;

		t->used = 1;
		hotpct = atof(t->value);
		if (hotpct < 0.0 || hotpct > 100.0) {
			cvar_log_error("hotpct must be in [0, 100]");
			goto out;
		}
		hotpct_scaled = (uint64_t)(hotpct * 1000000.0);
	} else {
		hotpct_scaled = (uint64_t)(HR_HOTPCT_DEFAULT * 1000000.0);
	}

	t = find_token(list_head, HR_MINRANGE);
	if (t && t->value) {
		t->used = 1;
		minrange = parse_u64(t->value, HR_MINRANGE_DEFAULT);
	}

	t = find_token(list_head, HR_MAXRANGE);
	if (t && t->value) {
		t->used = 1;
		maxrange = parse_u64(t->value, HR_MAXRANGE_DEFAULT);
	}

	t = find_token(list_head, HR_SEED);
	if (t && t->value) {
		t->used = 1;
		seed = parse_u64(t->value, HR_SEED_DEFAULT);
	}

	if (unused_tokens(list_head)) {
		t = unused_tokens(list_head);
		cvar_log_error("Unsupported parameter %s", t->key);
		goto out;
	}

	if (params.entries == 0) {
		cvar_log_error("entries must be greater than 0");
		goto out;
	}

	if (minrange == 0)
		minrange = 1;
	if (maxrange < minrange)
		maxrange = minrange;
	if (minrange > params.entries)
		minrange = params.entries;
	if (maxrange > params.entries)
		maxrange = params.entries;

	params.hot_count =
	    (params.entries * hotpct_scaled + 99999999ULL) / 100000000ULL;
	if (hotpct_scaled > 0 && params.hot_count == 0)
		params.hot_count = 1;
	if (params.hot_count > params.entries)
		params.hot_count = params.entries;

	if (params.hot_count > 0 && params.hot_count < minrange) {
		cvar_log_error("hot files (%llu) smaller than minrange (%llu)",
		    (unsigned long long)params.hot_count,
		    (unsigned long long)minrange);
		goto out;
	}

	range_capacity = params.hot_count ? ((params.hot_count + minrange - 1) /
	    minrange) : 0;
	if (range_capacity == 0)
		range_capacity = 1;

	starts = malloc(sizeof(uint64_t) * range_capacity);
	lens = malloc(sizeof(uint64_t) * range_capacity);
	if (!starts || !lens) {
		cvar_log_error("Out of memory");
		goto out;
	}

	if (build_ranges(starts, lens, params.entries, params.hot_count,
	    minrange, maxrange, seed, &range_count))
		goto out;

	cold_count = params.entries - params.hot_count;
	alloc_size = sizeof(handle_t) + sizeof(uint64_t) * (range_count * 2);

	state = (handle_t *)cvar_malloc(alloc_size);
	if (!state) {
		cvar_log_error("Out of memory");
		goto out;
	}

	*state = params;
	state->range_count = range_count;
	state->cold_count = cold_count;

	for (i = 0; i < range_count; i++) {
		state->data[i] = starts[i];
		state->data[range_count + i] = lens[i];
	}

	mts_seed32(&state->state, (uint32_t)seed);
	if (state->range_count > 0)
		state->current_range = rand_bounded(&state->state,
		    state->range_count);

out:
	if (starts)
		free(starts);
	if (lens)
		free(lens);
	free_tokens(list_head);
	return state;
}

int cvar_revalidate_handle(void *cvar_handle)
{
	handle_t *h = (handle_t *)cvar_handle;

	mts_mark_initialized(&h->state);
	return 0;
}

int cvar_next_value(void *cvar_handle, double *value)
{
	handle_t *h = (handle_t *)cvar_handle;
	uint64_t *starts;
	uint64_t *lens;
	uint64_t index;

	if (!h || !value)
		return -1;

	starts = h->data;
	lens = h->data + h->range_count;

	if (h->hot_count > 0 && (h->cold_count == 0 ||
	    rand_bounded(&h->state, 10) < 9)) {
		if (h->current_offset >= lens[h->current_range]) {
			h->current_range = rand_bounded(&h->state, h->range_count);
			h->current_offset = 0;
		}

		index = starts[h->current_range] + h->current_offset;
		h->current_offset++;
	} else {
		index = next_cold_index(h, starts, lens);
	}

	*value = (double)index;
	return 0;
}

void cvar_free_handle(void *handle, void (*cvar_free)(void *ptr))
{
	cvar_free(handle);
}

const char *cvar_usage()
{
	int offset = 0;

	if (usage[0])
		return usage;

	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\tparameter\tdefault\n");
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\t---------\t-------\n");
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\t%s\t\t%llu\n", HR_ENTRIES,
	    (unsigned long long)HR_ENTRIES_DEFAULT);
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\t%s\t\t%.1f\n", HR_HOTPCT, HR_HOTPCT_DEFAULT);
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\t%s\t\t%llu\n", HR_MINRANGE,
	    (unsigned long long)HR_MINRANGE_DEFAULT);
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\t%s\t\t%llu\n", HR_MAXRANGE,
	    (unsigned long long)HR_MAXRANGE_DEFAULT);
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\t%s\t\t%llu\n", HR_SEED,
	    (unsigned long long)HR_SEED_DEFAULT);
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "Example: entries:1048576;hotpct:3.6;minrange:1024;"
	    "maxrange:8192;seed:1\n");

	return usage;
}

const char *cvar_version()
{
	return VERSION;
}

static uint64_t rand_bounded(mt_state *state, uint64_t limit)
{
	uint64_t r;

	if (limit <= 1)
		return 0;

	r = mts_llrand(state);
	return r % limit;
}

static uint64_t parse_u64(const char *s, uint64_t defval)
{
	char *end = NULL;
	unsigned long long v;

	if (!s || !*s)
		return defval;

	v = strtoull(s, &end, 10);
	if (end == s)
		return defval;

	return (uint64_t)v;
}

static uint64_t lcg_next(uint64_t *state)
{
	*state = (*state * 6364136223846793005ULL) + 1442695040888963407ULL;
	return (*state >> 32) ^ *state;
}

static int build_ranges(uint64_t *starts, uint64_t *lens, uint64_t entries,
    uint64_t hot_count, uint64_t minrange, uint64_t maxrange, uint64_t seed,
    uint64_t *range_count)
{
	uint64_t remaining = hot_count;
	uint64_t cursor = 0;
	uint64_t ranges = 0;

	while (remaining > 0) {
		uint64_t len;
		uint64_t gap;
		uint64_t room;
		uint64_t max_this;

		if (remaining <= maxrange) {
			len = remaining;
		} else {
			max_this = maxrange;
			if (remaining - max_this < minrange)
				max_this = remaining - minrange;
			len = minrange + (lcg_next(&seed) %
			    (max_this - minrange + 1));
		}

		room = entries - cursor;
		if (room < remaining) {
			cvar_log_error("Could not place hot ranges");
			return -1;
		}

		gap = lcg_next(&seed) % (room - remaining + 1);
		cursor += gap;

		starts[ranges] = cursor;
		lens[ranges] = len;
		cursor += len;
		remaining -= len;
		ranges++;
	}

	*range_count = ranges;
	return 0;
}

static int is_hot(uint64_t index, uint64_t *starts, uint64_t *lens,
    uint64_t range_count)
{
	uint64_t i;

	for (i = 0; i < range_count; i++) {
		if (index >= starts[i] && index < starts[i] + lens[i])
			return 1;
	}

	return 0;
}

static uint64_t next_cold_index(handle_t *h, uint64_t *starts,
    uint64_t *lens)
{
	uint64_t scanned = 0;

	while (scanned < h->entries) {
		uint64_t index = h->cold_candidate;

		h->cold_candidate++;
		if (h->cold_candidate >= h->entries)
			h->cold_candidate = 0;

		if (!is_hot(index, starts, lens, h->range_count)) {
			h->cold_next++;
			if (h->cold_next >= h->cold_count)
				h->cold_next = 0;
			return index;
		}

		scanned++;
	}

	return 0;
}
