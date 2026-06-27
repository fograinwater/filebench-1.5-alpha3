/*
 * cvar-hotcold.c
 *
 * Custom variable for SpinFS hot/cold file index selection.
 *
 * Hot files are the first hotpct percent of file numbers. Each generated
 * value selects a hot file with 90% probability and a cold file with 10%
 * probability. Hot files are selected uniformly at random; cold files are
 * selected sequentially and wrap at the end.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cvar.h"
#include "cvar_trace.h"
#include "cvar_tokens.h"
#include "cvar-hotcold.h"

static char usage[USAGE_LEN + 1] = {0};

static uint64_t rand_bounded(mt_state *state, uint64_t limit);
static uint64_t parse_u64(const char *s, uint64_t defval);

void *cvar_alloc_handle(const char *cvar_parameters,
		void *(*cvar_malloc)(size_t size), void (*cvar_free)(void *cvar_ptr))
{
	cvar_token_t *list_head = NULL;
	cvar_token_t *t;
	handle_t handle;
	handle_t *state = NULL;
	uint64_t hotpct_scaled;
	int ret;

	memset(&handle, 0, sizeof(handle));
	handle.entries = HC_ENTRIES_DEFAULT;

	ret = tokenize(cvar_parameters, DEFAULT_PARAMETER_DELIMITER,
	    DEFAULT_KEY_VALUE_DELIMITER, &list_head);
	if (ret)
		goto out;

	t = find_token(list_head, HC_ENTRIES);
	if (t && t->value) {
		t->used = 1;
		handle.entries = parse_u64(t->value, HC_ENTRIES_DEFAULT);
	}

	t = find_token(list_head, HC_HOTPCT);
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
		hotpct_scaled = (uint64_t)(HC_HOTPCT_DEFAULT * 1000000.0);
	}

	t = find_token(list_head, HC_SEED);
	if (t && t->value)
		t->used = 1;

	if (unused_tokens(list_head)) {
		t = unused_tokens(list_head);
		cvar_log_error("Unsupported parameter %s", t->key);
		goto out;
	}

	if (handle.entries == 0) {
		cvar_log_error("entries must be greater than 0");
		goto out;
	}

	handle.hot_count =
	    (handle.entries * hotpct_scaled + 99999999ULL) / 100000000ULL;
	if (hotpct_scaled > 0 && handle.hot_count == 0)
		handle.hot_count = 1;
	if (handle.hot_count > handle.entries)
		handle.hot_count = handle.entries;

	handle.cold_count = handle.entries - handle.hot_count;

	state = (handle_t *)cvar_malloc(sizeof(handle_t));
	if (!state) {
		cvar_log_error("Out of memory");
		goto out;
	}
	*state = handle;

	t = find_token(list_head, HC_SEED);
	if (t && t->value)
		mts_seed32(&state->state, (uint32_t)parse_u64(t->value, 1));
	else
		mts_goodseed(&state->state);

out:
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
	uint64_t index;

	if (!h || !value)
		return -1;

	if (h->hot_count > 0 && (h->cold_count == 0 ||
	    rand_bounded(&h->state, 10) < 9)) {
		index = rand_bounded(&h->state, h->hot_count);
	} else {
		index = h->hot_count + h->cold_next;
		h->cold_next++;
		if (h->cold_next >= h->cold_count)
			h->cold_next = 0;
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
	    "\t%s\t\t%llu\n", HC_ENTRIES,
	    (unsigned long long)HC_ENTRIES_DEFAULT);
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "\t%s\t\t%.1f\n", HC_HOTPCT, HC_HOTPCT_DEFAULT);
	offset += snprintf(usage + offset, USAGE_LEN - offset,
	    "Example: entries:1024;hotpct:10\n");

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
