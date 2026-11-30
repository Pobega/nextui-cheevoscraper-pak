#define _POSIX_C_SOURCE 200809L
#include "cache_writer.h"
#include "sha256.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CACHE_SHA256_SIZE SHA256_DIGEST_SIZE
#define CACHE_MAX_BODY_SIZE (8u * 1024u * 1024u)
#define INDEX_INITIAL_CAP 256
#define DIR_MODE 0755

bool cache_mkdirs(const char* path) {
	if (!path || !*path) {
		return false;
	}

	char buf[CACHE_MAX_PATH];
	int n = snprintf(buf, sizeof(buf), "%s", path);
	if (n < 0 || (size_t)n >= sizeof(buf)) {
		return false;
	}

	size_t len = (size_t)n;
	if (len > 1 && buf[len - 1] == '/') {
		buf[len - 1] = '\0';
	}

	for (char* p = buf + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(buf, DIR_MODE) != 0 && errno != EEXIST) {
				return false;
			}
			*p = '/';
		}
	}

	if (mkdir(buf, DIR_MODE) != 0 && errno != EEXIST) {
		return false;
	}
	return true;
}

void cache_login_path(const char* userdata_dir, char* out, size_t out_size) {
	snprintf(out, out_size, "%s/.ra/offline/cache/login.bin", userdata_dir);
}

void cache_achievementsets_path(const char* userdata_dir, const char* game_hash, char* out, size_t out_size) {
	snprintf(out, out_size, "%s/.ra/offline/cache/achievementsets_%s.bin", userdata_dir, game_hash);
}

void cache_startsession_path(const char* userdata_dir, const char* game_hash, char* out, size_t out_size) {
	snprintf(out, out_size, "%s/.ra/offline/cache/startsession_%s.bin", userdata_dir, game_hash);
}

void cache_badge_path(const char* userdata_dir, const char* badge_name, bool locked, char* out, size_t out_size) {
	snprintf(out, out_size, "%s/.ra/badges/%s%s.png",
	         userdata_dir, badge_name, locked ? "_lock" : "");
}

void cache_index_path(const char* userdata_dir, char* out, size_t out_size) {
	snprintf(out, out_size, "%s/.ra/offline/scraper_index.tsv", userdata_dir);
}

bool cache_write_file(const char* path, const char* body, size_t len) {
	if (!path || !body || len > CACHE_MAX_BODY_SIZE) {
		return false;
	}

	uint8_t digest[CACHE_SHA256_SIZE];
	sha256_digest(body, len, digest);

	char tmp_path[CACHE_MAX_PATH];
	int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
	if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
		return false;
	}

	FILE* f = fopen(tmp_path, "wb");
	if (!f) {
		return false;
	}

	uint32_t len32 = (uint32_t)len;
	bool ok = fwrite(&len32, sizeof(len32), 1, f) == 1 &&
	          (len == 0 || fwrite(body, 1, len, f) == len) &&
	          fwrite(digest, CACHE_SHA256_SIZE, 1, f) == 1;

	if (ok) {
		if (fflush(f) != 0) {
			ok = false;
		} else {
			fsync(fileno(f));
		}
	}
	if (fclose(f) != 0) {
		ok = false;
	}

	if (!ok || rename(tmp_path, path) != 0) {
		unlink(tmp_path);
		return false;
	}
	return true;
}

bool cache_read_file(const char* path, char** out_body, size_t* out_len) {
	FILE* f = fopen(path, "rb");
	if (!f) {
		return false;
	}

	uint32_t len32 = 0;
	if (fread(&len32, sizeof(len32), 1, f) != 1 || len32 > CACHE_MAX_BODY_SIZE) {
		fclose(f);
		return false;
	}

	char* body = malloc((size_t)len32 + 1);
	if (!body) {
		fclose(f);
		return false;
	}

	if (len32 > 0 && fread(body, 1, len32, f) != len32) {
		free(body);
		fclose(f);
		return false;
	}
	body[len32] = '\0';

	uint8_t stored[CACHE_SHA256_SIZE];
	if (fread(stored, CACHE_SHA256_SIZE, 1, f) != 1) {
		free(body);
		fclose(f);
		return false;
	}
	fclose(f);

	uint8_t computed[CACHE_SHA256_SIZE];
	sha256_digest(body, len32, computed);
	if (memcmp(stored, computed, CACHE_SHA256_SIZE) != 0) {
		free(body);
		return false;
	}

	if (out_body) {
		*out_body = body;
	} else {
		free(body);
	}
	if (out_len) {
		*out_len = (size_t)len32;
	}
	return true;
}

bool cache_verify_file(const char* path) {
	return cache_read_file(path, NULL, NULL);
}

bool cache_file_exists_nonempty(const char* path) {
	struct stat st;
	return stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
}

bool cache_has_valid_game(const char* userdata_dir, const char* game_hash) {
	if (!userdata_dir || !game_hash || !*game_hash) {
		return false;
	}
	char ach_path[CACHE_MAX_PATH];
	cache_achievementsets_path(userdata_dir, game_hash, ach_path, sizeof(ach_path));
	return cache_verify_file(ach_path);
}

void scraper_index_init(ScraperIndex* idx) {
	memset(idx, 0, sizeof(*idx));
}

void scraper_index_free(ScraperIndex* idx) {
	for (size_t i = 0; i < idx->count; i++) {
		free(idx->entries[i].rel_path);
	}
	free(idx->entries);
	memset(idx, 0, sizeof(*idx));
}

static bool scraper_index_push(ScraperIndex* idx, const char* rel_path,
                               int console_id, time_t mtime, int64_t size, const char* hash) {
	if (idx->count == idx->capacity) {
		size_t new_cap = idx->capacity ? idx->capacity * 2 : INDEX_INITIAL_CAP;
		ScraperIndexEntry* grown = realloc(idx->entries, new_cap * sizeof(*grown));
		if (!grown) {
			return false;
		}
		idx->entries = grown;
		idx->capacity = new_cap;
	}

	char* path_copy = strdup(rel_path);
	if (!path_copy) {
		return false;
	}

	ScraperIndexEntry* e = &idx->entries[idx->count++];
	e->mtime = mtime;
	e->size = size;
	e->console_id = console_id;
	snprintf(e->hash, sizeof(e->hash), "%s", hash);
	e->rel_path = path_copy;
	return true;
}

bool scraper_index_load(ScraperIndex* idx, const char* path) {
	FILE* f = fopen(path, "r");
	if (!f) {
		return false;
	}

	char line[2048];
	while (fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
			line[--len] = '\0';
		}
		if (len == 0) {
			continue;
		}

		char* p1 = strchr(line, '\t');
		char* p2 = p1 ? strchr(p1 + 1, '\t') : NULL;
		char* p3 = p2 ? strchr(p2 + 1, '\t') : NULL;
		char* p4 = p3 ? strchr(p3 + 1, '\t') : NULL;
		if (!p1 || !p2 || !p3 || !p4) {
			continue;
		}

		*p1 = '\0';
		*p2 = '\0';
		*p3 = '\0';
		*p4 = '\0';

		long long mtime_ll = strtoll(line, NULL, 10);
		long long size_ll = strtoll(p1 + 1, NULL, 10);
		int console_id = (int)strtol(p2 + 1, NULL, 10);
		const char* hash = p3 + 1;
		const char* rel_path = p4 + 1;

		if (!*hash || !*rel_path) {
			continue;
		}
		scraper_index_push(idx, rel_path, console_id, (time_t)mtime_ll, (int64_t)size_ll, hash);
	}

	fclose(f);
	idx->dirty = false;
	return true;
}

bool scraper_index_save(ScraperIndex* idx, const char* path) {
	if (!idx->dirty) {
		return true;
	}

	char tmp_path[CACHE_MAX_PATH];
	int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
	if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
		return false;
	}

	FILE* f = fopen(tmp_path, "w");
	if (!f) {
		return false;
	}

	for (size_t i = 0; i < idx->count; i++) {
		const ScraperIndexEntry* e = &idx->entries[i];
		if (fprintf(f, "%lld\t%lld\t%d\t%s\t%s\n",
		            (long long)e->mtime, (long long)e->size,
		            e->console_id, e->hash, e->rel_path) < 0) {
			fclose(f);
			unlink(tmp_path);
			return false;
		}
	}

	fflush(f);
	fsync(fileno(f));
	fclose(f);

	if (rename(tmp_path, path) != 0) {
		unlink(tmp_path);
		return false;
	}
	idx->dirty = false;
	return true;
}

const char* scraper_index_lookup(const ScraperIndex* idx, const char* rel_path,
                                 int console_id, time_t mtime, int64_t size) {
	for (size_t i = 0; i < idx->count; i++) {
		const ScraperIndexEntry* e = &idx->entries[i];
		if (e->console_id == console_id &&
		    e->mtime == mtime &&
		    e->size == size &&
		    strcmp(e->rel_path, rel_path) == 0) {
			return e->hash;
		}
	}
	return NULL;
}

bool scraper_index_upsert(ScraperIndex* idx, const char* rel_path,
                          int console_id, time_t mtime, int64_t size, const char* hash) {
	for (size_t i = 0; i < idx->count; i++) {
		ScraperIndexEntry* e = &idx->entries[i];
		if (e->console_id == console_id && strcmp(e->rel_path, rel_path) == 0) {
			e->mtime = mtime;
			e->size = size;
			snprintf(e->hash, sizeof(e->hash), "%s", hash);
			idx->dirty = true;
			return true;
		}
	}
	if (!scraper_index_push(idx, rel_path, console_id, mtime, size, hash)) {
		return false;
	}
	idx->dirty = true;
	return true;
}

static bool str_ends_with(const char* name, const char* suffix) {
	size_t nlen = strlen(name);
	size_t slen = strlen(suffix);
	return nlen > slen && strcmp(name + nlen - slen, suffix) == 0;
}

#define STAT_BLOCK_UNIT_BYTES 512ULL

static uint64_t file_disk_bytes(const struct stat* st) {
	if (st->st_blocks > 0) {
		return (uint64_t)st->st_blocks * STAT_BLOCK_UNIT_BYTES;
	}
	return (st->st_size > 0) ? (uint64_t)st->st_size : 0;
}

void cache_format_size(uint64_t bytes, char* out, size_t out_size) {
	if (!out || out_size == 0) {
		return;
	}
	const uint64_t one_mib = 1024ULL * 1024ULL;
	const uint64_t one_gib = 1024ULL * one_mib;
	if (bytes < one_mib) {
		uint64_t kb = (bytes + 512ULL) / 1024ULL;
		if (bytes > 0 && kb == 0) {
			kb = 1;
		}
		snprintf(out, out_size, "%llu KB", (unsigned long long)kb);
	} else if (bytes < one_gib) {
		double mb = (double)bytes / (double)one_mib;
		snprintf(out, out_size, "%.1f MB", mb);
	} else {
		double gb = (double)bytes / (double)one_gib;
		snprintf(out, out_size, "%.1f GB", gb);
	}
}

static void scan_cache_bin_dir(const char* cache_dir, CacheClassifyGameFn classify_game, CacheStats* out) {
	DIR* dir = opendir(cache_dir);
	if (!dir) {
		return;
	}

	struct dirent* ent;
	while ((ent = readdir(dir)) != NULL) {
		if (ent->d_name[0] == '.' || !str_ends_with(ent->d_name, ".bin")) {
			continue;
		}

		char full_path[CACHE_MAX_PATH];
		if (snprintf(full_path, sizeof(full_path), "%s/%s", cache_dir, ent->d_name) >= (int)sizeof(full_path)) {
			continue;
		}

		struct stat st;
		if (stat(full_path, &st) != 0 || !S_ISREG(st.st_mode)) {
			continue;
		}

		out->total_bytes += (uint64_t)st.st_size;
		out->disk_bytes += file_disk_bytes(&st);

		if (strncmp(ent->d_name, "achievementsets_", 16) == 0) {
			int cls = classify_game ? classify_game(full_path) : 1;
			if (cls > 0) {
				out->recognized_games++;
			} else if (cls == 0) {
				out->unrecognized_games++;
			}
		}
	}

	closedir(dir);
}

#define BADGE_STAT_SAMPLE_LIMIT 64

static void scan_badges_dir(const char* badges_dir, CacheStats* out) {
	DIR* dir = opendir(badges_dir);
	if (!dir) {
		return;
	}

	/*
	 * Calling stat() on tens of thousands of files in a flat exFAT directory
	 * triggers O(N^2) lookups. Count all PNGs via readdir() and sample at most
	 * BADGE_STAT_SAMPLE_LIMIT files to estimate total badge size when large.
	 */
	size_t sampled = 0;
	uint64_t sampled_bytes = 0;
	uint64_t sampled_disk_bytes = 0;
	struct dirent* ent;
	while ((ent = readdir(dir)) != NULL) {
		if (ent->d_name[0] == '.' || !str_ends_with(ent->d_name, ".png")) {
			continue;
		}

		out->cached_badges++;
		if (sampled < BADGE_STAT_SAMPLE_LIMIT) {
			char full_path[CACHE_MAX_PATH];
			if (snprintf(full_path, sizeof(full_path), "%s/%s", badges_dir, ent->d_name) < (int)sizeof(full_path)) {
				struct stat st;
				if (stat(full_path, &st) == 0 && S_ISREG(st.st_mode)) {
					sampled_bytes += (uint64_t)st.st_size;
					sampled_disk_bytes += file_disk_bytes(&st);
					sampled++;
				}
			}
		}
	}

	closedir(dir);

	if (sampled > 0) {
		if (out->cached_badges <= sampled) {
			out->total_bytes += sampled_bytes;
			out->disk_bytes += sampled_disk_bytes;
		} else {
			out->total_bytes += (sampled_bytes * (uint64_t)out->cached_badges) / (uint64_t)sampled;
			out->disk_bytes += (sampled_disk_bytes * (uint64_t)out->cached_badges) / (uint64_t)sampled;
		}
	}
}

void cache_collect_stats(const char* userdata_dir, CacheClassifyGameFn classify_game, CacheStats* out) {
	if (!out) {
		return;
	}
	memset(out, 0, sizeof(*out));
	if (!userdata_dir || !*userdata_dir) {
		return;
	}

	char cache_dir[CACHE_MAX_PATH];
	if (snprintf(cache_dir, sizeof(cache_dir), "%s/.ra/offline/cache", userdata_dir) < (int)sizeof(cache_dir)) {
		scan_cache_bin_dir(cache_dir, classify_game, out);
	}

	char badges_dir[CACHE_MAX_PATH];
	if (snprintf(badges_dir, sizeof(badges_dir), "%s/.ra/badges", userdata_dir) < (int)sizeof(badges_dir)) {
		scan_badges_dir(badges_dir, out);
	}

	char index_path[CACHE_MAX_PATH];
	cache_index_path(userdata_dir, index_path, sizeof(index_path));
	ScraperIndex idx;
	scraper_index_init(&idx);
	if (scraper_index_load(&idx, index_path)) {
		out->indexed_roms = idx.count;
	}
	scraper_index_free(&idx);
}

#define BADGE_CLEAR_INITIAL_CAP 256

static bool is_clearable_badge_file(const char* name, bool locked_only) {
	if (locked_only) {
		return str_ends_with(name, "_lock.png") || str_ends_with(name, "_lock.png.tmp");
	}
	return str_ends_with(name, ".png") || str_ends_with(name, ".png.tmp");
}

size_t cache_clear_badges_ex(const char* userdata_dir, bool locked_only,
                             CacheProgressFn on_progress, void* ctx) {
	if (!userdata_dir || !*userdata_dir) {
		return 0;
	}

	char badges_dir[CACHE_MAX_PATH];
	if (snprintf(badges_dir, sizeof(badges_dir), "%s/.ra/badges", userdata_dir) >= (int)sizeof(badges_dir)) {
		return 0;
	}

	DIR* dir = opendir(badges_dir);
	if (!dir) {
		return 0;
	}

	char** names = NULL;
	size_t count = 0;
	size_t cap = 0;

	struct dirent* ent;
	while ((ent = readdir(dir)) != NULL) {
		if (ent->d_name[0] == '.' || !is_clearable_badge_file(ent->d_name, locked_only)) {
			continue;
		}
		if (count == cap) {
			size_t next_cap = cap ? (cap * 2) : BADGE_CLEAR_INITIAL_CAP;
			char** grown = (char**)realloc(names, next_cap * sizeof(char*));
			if (!grown) {
				break;
			}
			names = grown;
			cap = next_cap;
		}
		char* copy = strdup(ent->d_name);
		if (!copy) {
			break;
		}
		names[count++] = copy;
	}
	closedir(dir);

	size_t removed = 0;
	int dir_fd = open(badges_dir, O_RDONLY | O_DIRECTORY);
	if (dir_fd >= 0) {
		for (size_t i = 0; i < count; i++) {
			if (unlinkat(dir_fd, names[i], 0) == 0) {
				removed++;
			}
			if (on_progress) {
				on_progress(i + 1, count, ctx);
			}
		}
		close(dir_fd);
	}

	for (size_t i = 0; i < count; i++) {
		free(names[i]);
	}
	free(names);
	return removed;
}

size_t cache_clear_badges(const char* userdata_dir, bool locked_only) {
	return cache_clear_badges_ex(userdata_dir, locked_only, NULL, NULL);
}

typedef struct {
	char hash[CACHE_HASH_LEN];
	CacheGameStatus status;
} HashStatusEntry;

typedef struct {
	HashStatusEntry* items;
	size_t count;
	size_t capacity;
} HashStatusCache;

static bool hash_status_find(const HashStatusCache* cache, const char* hash, CacheGameStatus* out) {
	for (size_t i = 0; i < cache->count; i++) {
		if (strcmp(cache->items[i].hash, hash) == 0) {
			*out = cache->items[i].status;
			return true;
		}
	}
	return false;
}

static void hash_status_put(HashStatusCache* cache, const char* hash, CacheGameStatus status) {
	if (cache->count == cache->capacity) {
		size_t next_cap = cache->capacity ? (cache->capacity * 2) : INDEX_INITIAL_CAP;
		HashStatusEntry* grown = (HashStatusEntry*)realloc(cache->items, next_cap * sizeof(HashStatusEntry));
		if (!grown) {
			return;
		}
		cache->items = grown;
		cache->capacity = next_cap;
	}
	snprintf(cache->items[cache->count].hash, sizeof(cache->items[0].hash), "%s", hash);
	cache->items[cache->count].status = status;
	cache->count++;
}

static bool missing_list_push(MissingGameList* list, const char* rel_path,
                              const char* hash, CacheGameStatus status) {
	if (list->count == list->capacity) {
		size_t next_cap = list->capacity ? (list->capacity * 2) : INDEX_INITIAL_CAP;
		MissingGameEntry* grown = (MissingGameEntry*)realloc(list->items, next_cap * sizeof(MissingGameEntry));
		if (!grown) {
			return false;
		}
		list->items = grown;
		list->capacity = next_cap;
	}

	const char* slash = strchr(rel_path, '/');
	char* sys_copy = NULL;
	char* file_copy = NULL;
	if (slash) {
		size_t sys_len = (size_t)(slash - rel_path);
		sys_copy = (char*)malloc(sys_len + 1);
		if (sys_copy) {
			memcpy(sys_copy, rel_path, sys_len);
			sys_copy[sys_len] = '\0';
		}
		file_copy = strdup(slash + 1);
	} else {
		sys_copy = strdup("(Root)");
		file_copy = strdup(rel_path);
	}

	if (!sys_copy || !file_copy) {
		free(sys_copy);
		free(file_copy);
		return false;
	}

	MissingGameEntry* e = &list->items[list->count++];
	e->system_folder = sys_copy;
	e->filename = file_copy;
	snprintf(e->hash, sizeof(e->hash), "%s", hash);
	e->status = status;
	return true;
}

static int compare_missing_entries(const void* a, const void* b) {
	const MissingGameEntry* ea = (const MissingGameEntry*)a;
	const MissingGameEntry* eb = (const MissingGameEntry*)b;
	int cmp = strcmp(ea->system_folder, eb->system_folder);
	if (cmp != 0) {
		return cmp;
	}
	return strcmp(ea->filename, eb->filename);
}

void missing_game_list_free(MissingGameList* list) {
	if (!list) {
		return;
	}
	for (size_t i = 0; i < list->count; i++) {
		free(list->items[i].system_folder);
		free(list->items[i].filename);
	}
	free(list->items);
	memset(list, 0, sizeof(*list));
}

bool cache_collect_missing(const char* userdata_dir, CacheInspectGameFn inspect_fn, MissingGameList* out) {
	if (!userdata_dir || !*userdata_dir || !inspect_fn || !out) {
		return false;
	}
	memset(out, 0, sizeof(*out));

	char index_path[CACHE_MAX_PATH];
	cache_index_path(userdata_dir, index_path, sizeof(index_path));

	ScraperIndex idx;
	scraper_index_init(&idx);
	if (!scraper_index_load(&idx, index_path)) {
		scraper_index_free(&idx);
		return true;
	}

	HashStatusCache seen = {0};
	for (size_t i = 0; i < idx.count; i++) {
		const ScraperIndexEntry* entry = &idx.entries[i];
		CacheGameStatus status = CACHE_GAME_MISSING_FILE;
		if (!hash_status_find(&seen, entry->hash, &status)) {
			char ach_path[CACHE_MAX_PATH];
			cache_achievementsets_path(userdata_dir, entry->hash, ach_path, sizeof(ach_path));
			status = inspect_fn(ach_path);
			hash_status_put(&seen, entry->hash, status);
		}
		if (status != CACHE_GAME_HAS_ACHIEVEMENTS) {
			if (!missing_list_push(out, entry->rel_path, entry->hash, status)) {
				free(seen.items);
				scraper_index_free(&idx);
				missing_game_list_free(out);
				return false;
			}
		}
	}

	free(seen.items);
	scraper_index_free(&idx);

	if (out->count > 1) {
		qsort(out->items, out->count, sizeof(MissingGameEntry), compare_missing_entries);
	}
	return true;
}
