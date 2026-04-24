/*
 * Copyright (c) 2026 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <memfault/core/custom_data_recording.h>

#include <nrf_edgeai/obsv/nrf_edgeai_obsv.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_encode.h>
#include <nrf_edgeai/obsv/nrf_edgeai_obsv_memfault.h>

LOG_MODULE_REGISTER(nrf_edgeai_obsv_mflt, CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_LOG_LEVEL);

/* External linkage for internal variables when CONFIG_ZTEST. */
#ifdef CONFIG_ZTEST
#define STATIC_EXCEPT_TEST
#else
#define STATIC_EXCEPT_TEST static
#endif

#define OBSV_CDR_REASON "edgeai_observability"

/* Callbacks for the Memfault SDK */
static bool has_cdr(sMemfaultCdrMetadata *metadata);
static bool read_data(uint32_t offset, void *data, size_t data_len);
static void mark_read(void);

/* Staged CDR bytes are written in nrf_edgeai_obsv_memfault_collect() (application
 * or system workqueue context) and read out later by the Memfault SDK through
 * has_cdr_cb(), read_data_cb() and mark_cdr_read_cb() (often another thread during
 * chunk upload). obsv_mflt_lock protects nrf_edgeai_obsv_mflt_staging struct.
 */
STATIC_EXCEPT_TEST K_MUTEX_DEFINE(obsv_mflt_lock);
STATIC_EXCEPT_TEST nrf_edgeai_obsv_mflt_staging_t nrf_edgeai_obsv_mflt_staging;

STATIC_EXCEPT_TEST const sMemfaultCdrSourceImpl obsv_cdr_source = {
	.has_cdr_cb = has_cdr,
	.read_data_cb = read_data,
	.mark_cdr_read_cb = mark_read,
};

static const char *mimetypes[] = {MEMFAULT_CDR_BINARY};

static bool has_cdr(sMemfaultCdrMetadata *metadata)
{
	k_mutex_lock(&obsv_mflt_lock, K_FOREVER);

	if (!nrf_edgeai_obsv_mflt_staging.ready) {
		k_mutex_unlock(&obsv_mflt_lock);
		LOG_DBG("has_cdr: nothing staged");
		return false;
	}

	*metadata = (sMemfaultCdrMetadata){
		.start_time.type = kMemfaultCurrentTimeType_Unknown,
		.mimetypes = mimetypes,
		.num_mimetypes = ARRAY_SIZE(mimetypes),
		.data_size_bytes = nrf_edgeai_obsv_mflt_staging.len,
		.duration_ms = nrf_edgeai_obsv_mflt_staging.staged_duration_ms,
		.collection_reason = OBSV_CDR_REASON,
	};

	LOG_DBG("has_cdr: %u bytes ready", nrf_edgeai_obsv_mflt_staging.len);

	k_mutex_unlock(&obsv_mflt_lock);
	return true;
}

static bool read_data(uint32_t offset, void *data, size_t data_len)
{
	k_mutex_lock(&obsv_mflt_lock, K_FOREVER);

	if (offset + data_len > nrf_edgeai_obsv_mflt_staging.len) {
		k_mutex_unlock(&obsv_mflt_lock);
		LOG_WRN("read_data out of range: off=%u len=%u staged=%u", offset,
			(unsigned int)data_len, nrf_edgeai_obsv_mflt_staging.len);
		return false;
	}

	memcpy(data, nrf_edgeai_obsv_mflt_staging.buf + offset, data_len);

	LOG_DBG("read_data: off=%u len=%u", offset, (unsigned int)data_len);

	k_mutex_unlock(&obsv_mflt_lock);
	return true;
}

static void mark_read(void)
{
	k_mutex_lock(&obsv_mflt_lock, K_FOREVER);
	nrf_edgeai_obsv_mflt_staging.ready = false;
	k_mutex_unlock(&obsv_mflt_lock);
	LOG_DBG("CDR drained by packetizer");
}

#if defined(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT)
static void auto_collect_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(auto_collect_work, auto_collect_work_handler);

static void auto_collect_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);

	(void)nrf_edgeai_obsv_memfault_collect();

	(void)k_work_reschedule(
		&auto_collect_work,
		K_SECONDS(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT_INTERVAL_SEC));
}
#endif

int nrf_edgeai_obsv_memfault_init(nrf_edgeai_obsv_ctx_t *p_ctx)
{
	if (p_ctx == NULL) {
		return -EINVAL;
	}

	k_mutex_lock(&obsv_mflt_lock, K_FOREVER);
	nrf_edgeai_obsv_mflt_staging.ctx = p_ctx;
	nrf_edgeai_obsv_mflt_staging.last_collect_ms = 0U;
	nrf_edgeai_obsv_mflt_staging.staged_duration_ms = 0U;
	k_mutex_unlock(&obsv_mflt_lock);

	memfault_cdr_register_source(&obsv_cdr_source);

#if defined(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT)
	(void)k_work_reschedule(
		&auto_collect_work,
		K_SECONDS(CONFIG_NRF_EDGEAI_OBSV_MEMFAULT_AUTO_COLLECT_INTERVAL_SEC));
#endif

	return 0;
}

int nrf_edgeai_obsv_memfault_collect(void)
{
	k_mutex_lock(&obsv_mflt_lock, K_FOREVER);

	if (nrf_edgeai_obsv_mflt_staging.ctx == NULL) {
		k_mutex_unlock(&obsv_mflt_lock);
		LOG_ERR("collect: not initialized");
		return -EINVAL;
	}

	size_t len = nrf_edgeai_obsv_encode(nrf_edgeai_obsv_mflt_staging.ctx,
					    nrf_edgeai_obsv_mflt_staging.buf,
					    sizeof(nrf_edgeai_obsv_mflt_staging.buf));

	if (len == 0 || len > UINT16_MAX) {
		k_mutex_unlock(&obsv_mflt_lock);
		LOG_ERR("collect: CBOR encode failed (len=%zu)", len);
		return -ENODATA;
	}

	const uint32_t now_ms = k_uptime_get_32();

	if (nrf_edgeai_obsv_mflt_staging.last_collect_ms != 0U) {
		nrf_edgeai_obsv_mflt_staging.staged_duration_ms =
			now_ms - nrf_edgeai_obsv_mflt_staging.last_collect_ms;
	} else {
		nrf_edgeai_obsv_mflt_staging.staged_duration_ms = 0U;
	}
	nrf_edgeai_obsv_mflt_staging.last_collect_ms = now_ms;

	nrf_edgeai_obsv_mflt_staging.len = (uint16_t)len;
	nrf_edgeai_obsv_mflt_staging.ready = true;

	LOG_INF("CDR staged: %u bytes", nrf_edgeai_obsv_mflt_staging.len);
	LOG_HEXDUMP_DBG(nrf_edgeai_obsv_mflt_staging.buf, nrf_edgeai_obsv_mflt_staging.len,
			"payload");

	k_mutex_unlock(&obsv_mflt_lock);
	return 0;
}
