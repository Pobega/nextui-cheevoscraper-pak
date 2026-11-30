#ifndef CACHE_WRITER_H
#define CACHE_WRITER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define CACHE_HASH_LEN 33
#define CACHE_MAX_PATH 1024

typedef struct {
	time_t mtime;
	int64_t size;
	int console_id;
	char hash[CACHE_HASH_LEN];
	char* rel_path;
} ScraperIndexEntry;

typedef struct {
	ScraperIndexEntry* entries;
	size_t count;
	size_t capacity;
	bool dirty;
} ScraperIndex;

/** Ensure directory and all parent directories exist. */
bool cache_mkdirs(const char* path);

/** Build paths under <shared_userdata>/.ra/... */
void cache_login_path(const char* userdata_dir, char* out, size_t out_size);
void cache_achievementsets_path(const char* userdata_dir, const char* game_hash, char* out, size_t out_size);
void cache_startsession_path(const char* userdata_dir, const char* game_hash, char* out, size_t out_size);
void cache_badge_path(const char* userdata_dir, const char* badge_name, bool locked, char* out, size_t out_size);
void cache_index_path(const char* userdata_dir, char* out, size_t out_size);

/**
 * Write NextUI binary cache file: [uint32_t body_len][body][32-byte SHA-256].
 * Writes via temporary file and renames atomically on success.
 */
bool cache_write_file(const char* path, const char* body, size_t len);

/**
 * Read and SHA-256 verify a NextUI binary cache file.
 * On success, allocates NUL-terminated *out_body (caller frees) and sets *out_len.
 */
bool cache_read_file(const char* path, char** out_body, size_t* out_len);

/** Verify an existing binary cache file's SHA-256 without retaining its body. */
bool cache_verify_file(const char* path);

/** Check whether a non-empty file exists on disk (used for badges). */
bool cache_file_exists_nonempty(const char* path);

/** Check whether a valid achievementsets cache file exists for the given game hash. */
bool cache_has_valid_game(const char* userdata_dir, const char* game_hash);

void scraper_index_init(ScraperIndex* idx);
void scraper_index_free(ScraperIndex* idx);
bool scraper_index_load(ScraperIndex* idx, const char* path);
bool scraper_index_save(ScraperIndex* idx, const char* path);

/**
 * Look up an entry by relative path and console ID. Returns NULL if missing or
 * if mtime/size do not match.
 */
const char* scraper_index_lookup(const ScraperIndex* idx, const char* rel_path,
                                 int console_id, time_t mtime, int64_t size);

/** Insert or update an entry in the scraper index and mark dirty. */
bool scraper_index_upsert(ScraperIndex* idx, const char* rel_path,
                          int console_id, time_t mtime, int64_t size, const char* hash);

typedef struct {
	size_t recognized_games;
	size_t unrecognized_games;
	size_t indexed_roms;
	size_t cached_badges;
	uint64_t total_bytes;
	uint64_t disk_bytes;
} CacheStats;

/**
 * Callback returning >0 for recognized game cache files, 0 for unrecognized
 * (id == 0), and <0 for invalid/unreadable files.
 */
typedef int (*CacheClassifyGameFn)(const char* path);

/** Format a byte count as "<N> KB" (< 1 MiB), "<X.X> MB" (< 1 GiB), or "<X.X> GB". */
void cache_format_size(uint64_t bytes, char* out, size_t out_size);

/** Collect cache counts and total size under <userdata_dir>/.ra. */
void cache_collect_stats(const char* userdata_dir, CacheClassifyGameFn classify_game, CacheStats* out);

typedef enum {
	CACHE_GAME_MISSING_FILE = 0,
	CACHE_GAME_UNRECOGNIZED = 1,
	CACHE_GAME_NO_ACHIEVEMENTS = 2,
	CACHE_GAME_HAS_ACHIEVEMENTS = 3,
} CacheGameStatus;

typedef CacheGameStatus (*CacheInspectGameFn)(const char* bin_path);

typedef struct {
	char* system_folder;
	char* filename;
	char hash[CACHE_HASH_LEN];
	CacheGameStatus status;
} MissingGameEntry;

typedef struct {
	MissingGameEntry* items;
	size_t count;
	size_t capacity;
} MissingGameList;

/**
 * Scan scraper_index.tsv and collect all indexed ROMs that do not have
 * achievements (unrecognized hash, recognized game with 0 achievements,
 * or not yet cached), sorted by system folder then filename.
 */
bool cache_collect_missing(const char* userdata_dir, CacheInspectGameFn inspect_fn, MissingGameList* out);

void missing_game_list_free(MissingGameList* list);

typedef void (*CacheProgressFn)(size_t done, size_t total, void* ctx);

/**
 * Delete cached badge PNGs (and stray .png.tmp files) under <userdata_dir>/.ra/badges
 * in forward order, optionally reporting progress via on_progress.
 * When locked_only is true, deletes only *_lock.png and *_lock.png.tmp files.
 * Returns the number of files deleted.
 */
size_t cache_clear_badges_ex(const char* userdata_dir, bool locked_only,
                             CacheProgressFn on_progress, void* ctx);

size_t cache_clear_badges(const char* userdata_dir, bool locked_only);

#endif
