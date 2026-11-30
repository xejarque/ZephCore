/*
 * SPDX-License-Identifier: MIT
 * See MtKeyFile.h.
 */

#include "MtKeyFile.h"
#include "ZephyrFsUtil.h"

#include <zephyr/fs/fs.h>
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zephcore_mtkeys, CONFIG_ZEPHCORE_DATASTORE_LOG_LEVEL);

static constexpr size_t MTKEY_REC_SZ = 36;  /* node u32 LE + X25519 key */

bool mtkeys_scan(const char *path, uint32_t node, uint8_t key[32], uint32_t *count)
{
	struct fs_file_t file;
	uint8_t rec[MTKEY_REC_SZ];
	uint32_t n = 0;
	bool found = false;

	*count = 0;
	if (!zephcore_fs_exists(path)) {
		return false;
	}
	fs_file_t_init(&file);
	if (fs_open(&file, path, FS_O_READ) < 0) {
		return false;
	}
	while (fs_read(&file, rec, MTKEY_REC_SZ) == (ssize_t)MTKEY_REC_SZ) {
		uint32_t rn;

		memcpy(&rn, rec, 4);
		n++;
		if (rn == node && !found) {
			memcpy(key, rec + 4, 32);
			found = true;
		}
	}
	fs_close(&file);
	*count = n;
	return found;
}

bool mtkeys_append(const char *path, uint32_t node, const uint8_t key[32])
{
	uint8_t rec[MTKEY_REC_SZ];
	struct fs_file_t file;

	memcpy(rec, &node, 4);
	memcpy(rec + 4, key, 32);
	fs_file_t_init(&file);
	if (fs_open(&file, path, FS_O_CREATE | FS_O_WRITE | FS_O_APPEND) < 0) {
		LOG_ERR("putMtKey: fs_open(%s) failed", path);
		return false;
	}
	bool ok = fs_write(&file, rec, MTKEY_REC_SZ) == (ssize_t)MTKEY_REC_SZ;

	ok = (fs_sync(&file) >= 0) && ok;
	fs_close(&file);
	return ok;
}

struct MtKeysRewrite {
	const char *src;
	MtKeyKeep keep;
	void *ctx;
	uint32_t kept;
};

bool mtkeys_rewrite(const char *path, MtKeyKeep keep, void *ctx, uint32_t *kept)
{
	MtKeysRewrite rw = {path, keep, ctx, 0};
	auto writer = [](struct fs_file_t *dst, void *arg) -> bool {
		MtKeysRewrite *r = static_cast<MtKeysRewrite *>(arg);
		struct fs_file_t src;
		uint8_t rec[MTKEY_REC_SZ];

		fs_file_t_init(&src);
		if (fs_open(&src, r->src, FS_O_READ) < 0) {
			LOG_ERR("rewriteMtKeys: fs_open(%s) failed", r->src);
			return false;
		}
		bool ok = true;

		for (;;) {
			ssize_t n = fs_read(&src, rec, MTKEY_REC_SZ);

			/* A read error or a partial record means the keys after it were
			 * not copied: refuse the rewrite instead of truncating the file. */
			if (n == 0) {
				break;
			}
			if (n != (ssize_t)MTKEY_REC_SZ) {
				LOG_ERR("rewriteMtKeys: read of %s failed: %d", r->src, (int)n);
				ok = false;
				break;
			}
			uint32_t rn;

			memcpy(&rn, rec, 4);
			if (!r->keep(rn, r->ctx)) {
				continue;
			}
			ok = fs_write(dst, rec, MTKEY_REC_SZ) == (ssize_t)MTKEY_REC_SZ;
			r->kept += ok ? 1 : 0;
			if (!ok) {
				break;
			}
		}
		fs_close(&src);
		return ok;
	};

	if (!zephcore_fs_exists(path)) {
		*kept = 0;
		return true;
	}
	bool ok = zephcore_fs_atomic_write(path, writer, &rw, "rewriteMtKeys");

	*kept = rw.kept;
	return ok;
}
