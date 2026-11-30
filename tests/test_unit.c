#define _POSIX_C_SOURCE 200809L

#include "../src/cache_writer.h"
#include "../src/http_client.h"
#include "../src/json_util.h"
#include "../src/ra_consoles.h"
#include "../src/sha256.h"
#include "../src/sync_opts.h"

#include <rc_api_runtime.h>
#include <rc_error.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define ASSERT_TRUE(expr) do { \
	g_tests_run++; \
	if (!(expr)) { \
		fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr); \
		g_tests_failed++; \
		return; \
	} \
} while (0)

#define ASSERT_EQ_INT(expected, actual) do { \
	g_tests_run++; \
	long long _exp = (long long)(expected); \
	long long _act = (long long)(actual); \
	if (_exp != _act) { \
		fprintf(stderr, "FAIL [%s:%d]: expected %lld, got %lld (%s)\n", \
		        __FILE__, __LINE__, _exp, _act, #actual); \
		g_tests_failed++; \
		return; \
	} \
} while (0)

#define ASSERT_EQ_STR(expected, actual) do { \
	g_tests_run++; \
	const char* _exp = (expected); \
	const char* _act = (actual); \
	if (!_act || strcmp(_exp, _act) != 0) { \
		fprintf(stderr, "FAIL [%s:%d]: expected \"%s\", got \"%s\"\n", \
		        __FILE__, __LINE__, _exp, _act ? _act : "(null)"); \
		g_tests_failed++; \
		return; \
	} \
} while (0)

static void format_hex(const uint8_t* bytes, size_t len, char* out) {
	static const char hex[] = "0123456789abcdef";
	for (size_t i = 0; i < len; i++) {
		out[i * 2] = hex[bytes[i] >> 4];
		out[i * 2 + 1] = hex[bytes[i] & 0x0Fu];
	}
	out[len * 2] = '\0';
}

static bool write_raw_file(const char* path, const void* data, size_t len) {
	FILE* f = fopen(path, "wb");
	if (!f) {
		return false;
	}
	bool ok = (len == 0) || (fwrite(data, 1, len, f) == len);
	if (fclose(f) != 0) {
		ok = false;
	}
	return ok;
}

static bool read_file_str(const char* path, char* buf, size_t buf_size) {
	FILE* f = fopen(path, "rb");
	if (!f) {
		return false;
	}
	size_t n = fread(buf, 1, buf_size - 1, f);
	fclose(f);
	buf[n] = '\0';
	return true;
}

static bool file_exists(const char* path) {
	struct stat st;
	return stat(path, &st) == 0;
}

static void test_ra_extract_emu_tag(void) {
	char tag[64];

	ra_extract_emu_tag("Super Nintendo (SFC)", tag, sizeof(tag));
	ASSERT_EQ_STR("SFC", tag);

	ra_extract_emu_tag("Game Boy Advance (MGBA)", tag, sizeof(tag));
	ASSERT_EQ_STR("MGBA", tag);

	ra_extract_emu_tag("Mega Drive (EU) (MD)", tag, sizeof(tag));
	ASSERT_EQ_STR("MD", tag);

	ra_extract_emu_tag("GBA", tag, sizeof(tag));
	ASSERT_EQ_STR("GBA", tag);

	ra_extract_emu_tag("Empty ()", tag, sizeof(tag));
	ASSERT_EQ_STR("Empty ()", tag);

	ra_extract_emu_tag("", tag, sizeof(tag));
	ASSERT_EQ_STR("", tag);

	ra_extract_emu_tag(NULL, tag, sizeof(tag));
	ASSERT_EQ_STR("", tag);

	char small[4];
	ra_extract_emu_tag("Atari 2600 (A2600)", small, sizeof(small));
	ASSERT_EQ_STR("A26", small);
}

static void test_ra_get_console_id(void) {
	ASSERT_EQ_INT(RC_CONSOLE_SUPER_NINTENDO, ra_get_console_id("SFC"));
	ASSERT_EQ_INT(RC_CONSOLE_SUPER_NINTENDO, ra_get_console_id("SUPA"));
	ASSERT_EQ_INT(RC_CONSOLE_GAMEBOY_ADVANCE, ra_get_console_id("GBA"));
	ASSERT_EQ_INT(RC_CONSOLE_GAMEBOY_ADVANCE, ra_get_console_id("MGBA"));
	ASSERT_EQ_INT(RC_CONSOLE_GAMEBOY_ADVANCE, ra_get_console_id("armGBA"));
	ASSERT_EQ_INT(RC_CONSOLE_GAMEBOY_ADVANCE, ra_get_console_id("ARMGBA"));
	ASSERT_EQ_INT(RC_CONSOLE_NINTENDO_64, ra_get_console_id("N64"));
	ASSERT_EQ_INT(RC_CONSOLE_DREAMCAST, ra_get_console_id("DC"));
	ASSERT_EQ_INT(RC_CONSOLE_SATURN, ra_get_console_id("SATURN"));
	ASSERT_EQ_INT(RC_CONSOLE_PSP, ra_get_console_id("PSP"));
	ASSERT_EQ_INT(RC_CONSOLE_WONDERSWAN, ra_get_console_id("WSC"));
	ASSERT_EQ_INT(RC_CONSOLE_PICO, ra_get_console_id("PICO"));
	ASSERT_EQ_INT(RC_CONSOLE_NEO_GEO_CD, ra_get_console_id("NEOCD"));
	ASSERT_EQ_INT(RC_CONSOLE_ARCADE, ra_get_console_id("FBN"));
	ASSERT_EQ_INT(RC_CONSOLE_PLAYSTATION, ra_get_console_id("PS"));
	ASSERT_EQ_INT(RC_CONSOLE_PLAYSTATION, ra_get_console_id("PSX"));
	ASSERT_EQ_INT(RC_CONSOLE_SEGA_CD, ra_get_console_id("SEGACD"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id("PORTS"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id("PET"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id("PLUS4"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id("PRBOOM"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id("NONEXISTENT"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id(""));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id(NULL));

	ASSERT_EQ_INT(RC_CONSOLE_GAMEBOY_ADVANCE, ra_get_console_id_for_folder("Game Boy Advance (armGBA)"));
	ASSERT_EQ_INT(RC_CONSOLE_GAMEBOY_ADVANCE, ra_get_console_id_for_folder("Game Boy Advance (FutureCore)"));
	ASSERT_EQ_INT(RC_CONSOLE_PC_ENGINE_CD, ra_get_console_id_for_folder("PC Engine CD (PCE)"));
	ASSERT_EQ_INT(RC_CONSOLE_PC_ENGINE, ra_get_console_id_for_folder("PC Engine (PCE)"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id_for_folder("Ports (PORTS)"));
	ASSERT_EQ_INT(RC_CONSOLE_UNKNOWN, ra_get_console_id_for_folder("Doom (PRBOOM)"));

	ASSERT_EQ_STR("Unknown", ra_get_console_name(RC_CONSOLE_UNKNOWN));
	ASSERT_EQ_STR("Super Nintendo Entertainment System", ra_get_console_name(RC_CONSOLE_SUPER_NINTENDO));
}

static void test_cache_paths(void) {
	char buf[CACHE_MAX_PATH];

	cache_login_path("/userdata", buf, sizeof(buf));
	ASSERT_EQ_STR("/userdata/.ra/offline/cache/login.bin", buf);

	cache_achievementsets_path("/userdata", "deadbeef0123", buf, sizeof(buf));
	ASSERT_EQ_STR("/userdata/.ra/offline/cache/achievementsets_deadbeef0123.bin", buf);

	cache_startsession_path("/userdata", "deadbeef0123", buf, sizeof(buf));
	ASSERT_EQ_STR("/userdata/.ra/offline/cache/startsession_deadbeef0123.bin", buf);

	cache_badge_path("/userdata", "12345", false, buf, sizeof(buf));
	ASSERT_EQ_STR("/userdata/.ra/badges/12345.png", buf);

	cache_badge_path("/userdata", "12345", true, buf, sizeof(buf));
	ASSERT_EQ_STR("/userdata/.ra/badges/12345_lock.png", buf);

	cache_index_path("/userdata", buf, sizeof(buf));
	ASSERT_EQ_STR("/userdata/.ra/offline/scraper_index.tsv", buf);
}

static void test_sha256_nist_vectors(void) {
	uint8_t digest[SHA256_DIGEST_SIZE];
	char hex[SHA256_DIGEST_SIZE * 2 + 1];

	/* FIPS 180-4 empty input */
	sha256_digest("", 0, digest);
	format_hex(digest, SHA256_DIGEST_SIZE, hex);
	ASSERT_EQ_STR("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", hex);

	/* FIPS 180-4 "abc" */
	sha256_digest("abc", 3, digest);
	format_hex(digest, SHA256_DIGEST_SIZE, hex);
	ASSERT_EQ_STR("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", hex);

	/* FIPS 180-4 56-byte boundary (forces second padding block) */
	const char* b56 = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	sha256_digest(b56, strlen(b56), digest);
	format_hex(digest, SHA256_DIGEST_SIZE, hex);
	ASSERT_EQ_STR("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", hex);

	/* FIPS 180-4 multi-block 112-byte vector */
	const char* b112 =
		"abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
		"ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	sha256_digest(b112, strlen(b112), digest);
	format_hex(digest, SHA256_DIGEST_SIZE, hex);
	ASSERT_EQ_STR("cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1", hex);
}

static void test_cache_binary_format_and_corruption(void) {
	char tmp_dir[] = "/tmp/ra_bin_test_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	char cache_dir[CACHE_MAX_PATH];
	snprintf(cache_dir, sizeof(cache_dir), "%s/.ra/offline/cache", tmp_dir);
	ASSERT_TRUE(cache_mkdirs(cache_dir));

	const char* hash = "deadbeef0123456789abcdef01234567";
	char bin_path[CACHE_MAX_PATH];
	cache_achievementsets_path(tmp_dir, hash, bin_path, sizeof(bin_path));

	const char* payload = "{\"Success\":true,\"GameId\":228,\"Title\":\"Super Mario World\"}";
	size_t payload_len = strlen(payload);

	ASSERT_TRUE(cache_write_file(bin_path, payload, payload_len));
	ASSERT_TRUE(cache_verify_file(bin_path));
	ASSERT_TRUE(cache_has_valid_game(tmp_dir, hash));

	/* Inspect raw NextUI binary layout: [uint32_t body_len][body][32-byte SHA-256]. */
	struct stat st;
	ASSERT_EQ_INT(0, stat(bin_path, &st));
	ASSERT_EQ_INT((long long)(sizeof(uint32_t) + payload_len + SHA256_DIGEST_SIZE), (long long)st.st_size);

	uint8_t raw[256];
	FILE* f = fopen(bin_path, "rb");
	ASSERT_TRUE(f != NULL);
	ASSERT_EQ_INT((long long)st.st_size, (long long)fread(raw, 1, (size_t)st.st_size, f));
	fclose(f);

	uint32_t stored_len = 0;
	memcpy(&stored_len, raw, sizeof(stored_len));
	ASSERT_EQ_INT((long long)payload_len, (long long)stored_len);
	ASSERT_EQ_INT(0, memcmp(raw + sizeof(uint32_t), payload, payload_len));

	uint8_t expected_sha[SHA256_DIGEST_SIZE];
	sha256_digest(payload, payload_len, expected_sha);
	ASSERT_EQ_INT(0, memcmp(raw + sizeof(uint32_t) + payload_len, expected_sha, SHA256_DIGEST_SIZE));

	/* Round-trip read returns exact body and length. */
	char* read_body = NULL;
	size_t read_len = 0;
	ASSERT_TRUE(cache_read_file(bin_path, &read_body, &read_len));
	ASSERT_EQ_INT((long long)payload_len, (long long)read_len);
	ASSERT_EQ_STR(payload, read_body);
	free(read_body);

	/* Flip 1 bit in JSON body -> SHA-256 verification must reject. */
	raw[sizeof(uint32_t) + 5] ^= 0x01u;
	ASSERT_TRUE(write_raw_file(bin_path, raw, (size_t)st.st_size));
	ASSERT_TRUE(!cache_verify_file(bin_path));
	ASSERT_TRUE(!cache_has_valid_game(tmp_dir, hash));
	raw[sizeof(uint32_t) + 5] ^= 0x01u;

	/* Flip 1 bit in SHA-256 trailer -> verification must reject. */
	raw[st.st_size - 1] ^= 0x80u;
	ASSERT_TRUE(write_raw_file(bin_path, raw, (size_t)st.st_size));
	ASSERT_TRUE(!cache_verify_file(bin_path));
	raw[st.st_size - 1] ^= 0x80u;

	/* Truncated file -> verification must reject. */
	ASSERT_TRUE(write_raw_file(bin_path, raw, (size_t)st.st_size - 1));
	ASSERT_TRUE(!cache_verify_file(bin_path));

	/* Oversize length header (> 8 MiB) -> must fail safely without allocating. */
	uint32_t huge_len = 0xFFFFFFFFu;
	ASSERT_TRUE(write_raw_file(bin_path, &huge_len, sizeof(huge_len)));
	ASSERT_TRUE(!cache_verify_file(bin_path));

	unlink(bin_path);
	rmdir(cache_dir);
	char offline_dir[CACHE_MAX_PATH], ra_dir[CACHE_MAX_PATH];
	snprintf(offline_dir, sizeof(offline_dir), "%s/.ra/offline", tmp_dir);
	snprintf(ra_dir, sizeof(ra_dir), "%s/.ra", tmp_dir);
	rmdir(offline_dir);
	rmdir(ra_dir);
	rmdir(tmp_dir);
}

static void test_scraper_index_lifecycle(void) {
	char tmp_dir[] = "/tmp/ra_cache_test_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	char nested_dir[CACHE_MAX_PATH];
	snprintf(nested_dir, sizeof(nested_dir), "%s/.ra/offline", tmp_dir);
	ASSERT_TRUE(cache_mkdirs(nested_dir));

	char index_path[CACHE_MAX_PATH];
	cache_index_path(tmp_dir, index_path, sizeof(index_path));

	ScraperIndex idx;
	scraper_index_init(&idx);
	ASSERT_TRUE(!idx.dirty);
	ASSERT_TRUE(!scraper_index_load(&idx, index_path));

	const char* hash1 = "0123456789abcdef0123456789abcdef";
	const char* hash2 = "fedcba9876543210fedcba9876543210";
	const char* hash3 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

	ASSERT_TRUE(scraper_index_upsert(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1000, 524288, hash1));
	ASSERT_TRUE(scraper_index_upsert(&idx, "GBA/Metroid Fusion.gba", RC_CONSOLE_GAMEBOY_ADVANCE, 2000, 8388608, hash2));
	ASSERT_TRUE(idx.dirty);
	ASSERT_EQ_INT(2, idx.count);

	ASSERT_EQ_STR(hash1, scraper_index_lookup(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1000, 524288));
	ASSERT_TRUE(scraper_index_lookup(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1001, 524288) == NULL);
	ASSERT_TRUE(scraper_index_lookup(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1000, 524289) == NULL);
	ASSERT_TRUE(scraper_index_lookup(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_GAMEBOY_ADVANCE, 1000, 524288) == NULL);
	ASSERT_TRUE(scraper_index_lookup(&idx, "SFC/Missing.sfc", RC_CONSOLE_SUPER_NINTENDO, 1000, 524288) == NULL);

	/* Upsert existing path+console updates in place rather than duplicating. */
	ASSERT_TRUE(scraper_index_upsert(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1500, 524288, hash3));
	ASSERT_EQ_INT(2, idx.count);
	ASSERT_EQ_STR(hash3, scraper_index_lookup(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1500, 524288));
	ASSERT_TRUE(scraper_index_lookup(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1000, 524288) == NULL);

	ASSERT_TRUE(scraper_index_save(&idx, index_path));
	ASSERT_TRUE(!idx.dirty);
	ASSERT_TRUE(cache_file_exists_nonempty(index_path));
	scraper_index_free(&idx);

	ScraperIndex reloaded;
	scraper_index_init(&reloaded);
	ASSERT_TRUE(scraper_index_load(&reloaded, index_path));
	ASSERT_TRUE(!reloaded.dirty);
	ASSERT_EQ_INT(2, reloaded.count);
	ASSERT_EQ_STR(hash3, scraper_index_lookup(&reloaded, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1500, 524288));
	ASSERT_EQ_STR(hash2, scraper_index_lookup(&reloaded, "GBA/Metroid Fusion.gba", RC_CONSOLE_GAMEBOY_ADVANCE, 2000, 8388608));
	scraper_index_free(&reloaded);

	unlink(index_path);
	rmdir(nested_dir);
	char ra_dir[CACHE_MAX_PATH];
	snprintf(ra_dir, sizeof(ra_dir), "%s/.ra", tmp_dir);
	rmdir(ra_dir);
	rmdir(tmp_dir);
}

static void test_cache_format_size(void) {
	char buf[32];

	cache_format_size(0, buf, sizeof(buf));
	ASSERT_EQ_STR("0 KB", buf);

	cache_format_size(1, buf, sizeof(buf));
	ASSERT_EQ_STR("1 KB", buf);

	cache_format_size(102400, buf, sizeof(buf));
	ASSERT_EQ_STR("100 KB", buf);

	cache_format_size((1024ULL * 1024ULL) - 1024ULL, buf, sizeof(buf));
	ASSERT_EQ_STR("1023 KB", buf);

	cache_format_size(1024ULL * 1024ULL, buf, sizeof(buf));
	ASSERT_EQ_STR("1.0 MB", buf);

	cache_format_size(1572864ULL, buf, sizeof(buf));
	ASSERT_EQ_STR("1.5 MB", buf);

	cache_format_size(12ULL * 1024ULL * 1024ULL, buf, sizeof(buf));
	ASSERT_EQ_STR("12.0 MB", buf);

	cache_format_size(1024ULL * 1024ULL * 1024ULL, buf, sizeof(buf));
	ASSERT_EQ_STR("1.0 GB", buf);

	cache_format_size((uint64_t)(7.7 * 1024.0 * 1024.0 * 1024.0), buf, sizeof(buf));
	ASSERT_EQ_STR("7.7 GB", buf);
}

static bool write_dummy_file(const char* path, size_t size) {
	FILE* f = fopen(path, "wb");
	if (!f) {
		return false;
	}
	for (size_t i = 0; i < size; i++) {
		fputc('x', f);
	}
	fclose(f);
	return true;
}

static int classify_signed_cache_file(const char* path) {
	char* body = NULL;
	size_t body_len = 0;
	if (!cache_read_file(path, &body, &body_len)) {
		return -1;
	}

	rc_api_server_response_t srv = {
		.body = body,
		.body_length = body_len,
		.http_status_code = 200
	};
	rc_api_fetch_game_sets_response_t sets;
	int rc = rc_api_process_fetch_game_sets_server_response(&sets, &srv);
	int result = -1;
	if (rc == RC_OK && sets.response.succeeded) {
		result = (sets.id != 0) ? 1 : 0;
	}
	rc_api_destroy_fetch_game_sets_response(&sets);
	free(body);
	return result;
}

static void test_cache_collect_stats(void) {
	char tmp_dir[] = "/tmp/ra_stats_test_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	CacheStats empty_stats;
	cache_collect_stats(tmp_dir, classify_signed_cache_file, &empty_stats);
	ASSERT_EQ_INT(0, empty_stats.recognized_games);
	ASSERT_EQ_INT(0, empty_stats.unrecognized_games);
	ASSERT_EQ_INT(0, empty_stats.indexed_roms);
	ASSERT_EQ_INT(0, empty_stats.cached_badges);
	ASSERT_EQ_INT(0, empty_stats.total_bytes);

	char cache_dir[256];
	char badges_dir[256];
	snprintf(cache_dir, sizeof(cache_dir), "%s/.ra/offline/cache", tmp_dir);
	snprintf(badges_dir, sizeof(badges_dir), "%s/.ra/badges", tmp_dir);
	ASSERT_TRUE(cache_mkdirs(cache_dir));
	ASSERT_TRUE(cache_mkdirs(badges_dir));

	const char* rec_json =
		"{\"Success\":true,\"GameId\":228,\"Title\":\"SMW\","
		"\"ConsoleId\":3,\"ImageIconUrl\":\"/Images/1.png\",\"Sets\":[]}";
	const char* unrec_json =
		"{\"Success\":true,\"GameId\":0,\"Title\":\"\","
		"\"ConsoleId\":0,\"ImageIconUrl\":\"/Images/0.png\",\"Sets\":[]}";

	char f_rec1[512], f_rec2[512], f_unrec[512], f_corrupt[512];
	char f_login[512], f_badge1[512], f_badge2[512];
	char f_ignored[512];
	snprintf(f_rec1, sizeof(f_rec1), "%s/achievementsets_aaa.bin", cache_dir);
	snprintf(f_rec2, sizeof(f_rec2), "%s/achievementsets_bbb.bin", cache_dir);
	snprintf(f_unrec, sizeof(f_unrec), "%s/achievementsets_ccc.bin", cache_dir);
	snprintf(f_corrupt, sizeof(f_corrupt), "%s/achievementsets_ddd.bin", cache_dir);
	snprintf(f_login, sizeof(f_login), "%s/login.bin", cache_dir);
	snprintf(f_badge1, sizeof(f_badge1), "%s/100.png", badges_dir);
	snprintf(f_badge2, sizeof(f_badge2), "%s/100_lock.png", badges_dir);
	snprintf(f_ignored, sizeof(f_ignored), "%s/notes.txt", badges_dir);

	ASSERT_TRUE(cache_write_file(f_rec1, rec_json, strlen(rec_json)));
	ASSERT_TRUE(cache_write_file(f_rec2, rec_json, strlen(rec_json)));
	ASSERT_TRUE(cache_write_file(f_unrec, unrec_json, strlen(unrec_json)));
	ASSERT_TRUE(write_raw_file(f_corrupt, "corrupt", 7));
	ASSERT_TRUE(write_dummy_file(f_login, 200));
	ASSERT_TRUE(write_dummy_file(f_badge1, 500));
	ASSERT_TRUE(write_dummy_file(f_badge2, 600));
	ASSERT_TRUE(write_dummy_file(f_ignored, 999));

	char index_path[CACHE_MAX_PATH];
	cache_index_path(tmp_dir, index_path, sizeof(index_path));
	ScraperIndex idx;
	scraper_index_init(&idx);
	ASSERT_TRUE(scraper_index_upsert(&idx, "SFC/a.sfc", RC_CONSOLE_SUPER_NINTENDO, 10, 100, "0123456789abcdef0123456789abcdef"));
	ASSERT_TRUE(scraper_index_upsert(&idx, "SFC/b.sfc", RC_CONSOLE_SUPER_NINTENDO, 20, 200, "fedcba9876543210fedcba9876543210"));
	ASSERT_TRUE(scraper_index_upsert(&idx, "SFC/c.sfc", RC_CONSOLE_SUPER_NINTENDO, 30, 300, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
	ASSERT_TRUE(scraper_index_save(&idx, index_path));
	scraper_index_free(&idx);

	CacheStats stats;
	cache_collect_stats(tmp_dir, classify_signed_cache_file, &stats);
	ASSERT_EQ_INT(2, stats.recognized_games);
	ASSERT_EQ_INT(1, stats.unrecognized_games);
	ASSERT_EQ_INT(3, stats.indexed_roms);
	ASSERT_EQ_INT(2, stats.cached_badges);

	uint64_t framing = sizeof(uint32_t) + SHA256_DIGEST_SIZE;
	uint64_t expected_bytes = (strlen(rec_json) + framing) * 2 +
	                          (strlen(unrec_json) + framing) + 7 + 200 + 500 + 600;
	ASSERT_EQ_INT(expected_bytes, stats.total_bytes);
	ASSERT_TRUE(stats.disk_bytes >= stats.total_bytes);

	unlink(f_rec1);
	unlink(f_rec2);
	unlink(f_unrec);
	unlink(f_corrupt);
	unlink(f_login);
	unlink(f_badge1);
	unlink(f_badge2);
	unlink(f_ignored);
	unlink(index_path);
	rmdir(cache_dir);
	rmdir(badges_dir);
	char offline_dir[CACHE_MAX_PATH], ra_dir[CACHE_MAX_PATH];
	snprintf(offline_dir, sizeof(offline_dir), "%s/.ra/offline", tmp_dir);
	snprintf(ra_dir, sizeof(ra_dir), "%s/.ra", tmp_dir);
	rmdir(offline_dir);
	rmdir(ra_dir);
	rmdir(tmp_dir);
}

static void test_ra_is_disc_console(void) {
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_PLAYSTATION));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_PLAYSTATION_2));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_PSP));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_SEGA_CD));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_SATURN));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_DREAMCAST));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_PC_ENGINE_CD));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_NEO_GEO_CD));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_3DO));
	ASSERT_TRUE(ra_is_disc_console(RC_CONSOLE_GAMECUBE));

	ASSERT_TRUE(!ra_is_disc_console(RC_CONSOLE_SUPER_NINTENDO));
	ASSERT_TRUE(!ra_is_disc_console(RC_CONSOLE_GAMEBOY_ADVANCE));
	ASSERT_TRUE(!ra_is_disc_console(RC_CONSOLE_MEGA_DRIVE));
	ASSERT_TRUE(!ra_is_disc_console(RC_CONSOLE_ARCADE));
	ASSERT_TRUE(!ra_is_disc_console(RC_CONSOLE_UNKNOWN));
}

static void test_parse_badge_mode(void) {
	BadgeMode mode = BADGE_MODE_NONE;

	ASSERT_TRUE(parse_badge_mode("all", &mode));
	ASSERT_EQ_INT(BADGE_MODE_ALL, mode);

	ASSERT_TRUE(parse_badge_mode("unlocked", &mode));
	ASSERT_EQ_INT(BADGE_MODE_UNLOCKED, mode);

	ASSERT_TRUE(parse_badge_mode("none", &mode));
	ASSERT_EQ_INT(BADGE_MODE_NONE, mode);

	ASSERT_TRUE(!parse_badge_mode("invalid", &mode));
	ASSERT_TRUE(!parse_badge_mode("", &mode));
	ASSERT_TRUE(!parse_badge_mode(NULL, &mode));
	ASSERT_TRUE(!parse_badge_mode("all", NULL));
}

static void test_ra_format_display_name(void) {
	char buf[64];

	ra_format_display_name("Super Mario World (USA).sfc", buf, sizeof(buf), 24);
	ASSERT_EQ_STR("Super Mario World", buf);

	ra_format_display_name("Capcom Play System 2/Super Street Fighter II (USA) (Rev 1).zip", buf, sizeof(buf), 24);
	ASSERT_EQ_STR("Super Street Fighter II", buf);

	ra_format_display_name("Mario/Super Mario World Very Long Subtitle (USA) [!].zip", buf, sizeof(buf), 24);
	ASSERT_EQ_STR("Super Mario World Ver...", buf);

	ra_format_display_name("Short.gb", buf, sizeof(buf), 24);
	ASSERT_EQ_STR("Short", buf);

	ra_format_display_name("(Demo).gb", buf, sizeof(buf), 24);
	ASSERT_EQ_STR("(Demo)", buf);

	ra_format_display_name("", buf, sizeof(buf), 24);
	ASSERT_EQ_STR("", buf);
}

static void test_ra_is_safe_badge_name(void) {
	ASSERT_TRUE(ra_is_safe_badge_name("00234"));
	ASSERT_TRUE(ra_is_safe_badge_name("12345_lock"));
	ASSERT_TRUE(ra_is_safe_badge_name("badge-99"));

	ASSERT_TRUE(!ra_is_safe_badge_name(NULL));
	ASSERT_TRUE(!ra_is_safe_badge_name(""));
	ASSERT_TRUE(!ra_is_safe_badge_name("../outside"));
	ASSERT_TRUE(!ra_is_safe_badge_name("a/b"));
	ASSERT_TRUE(!ra_is_safe_badge_name("a\\b"));
	ASSERT_TRUE(!ra_is_safe_badge_name("123\nurl = evil"));
	ASSERT_TRUE(!ra_is_safe_badge_name("123\r456"));
	ASSERT_TRUE(!ra_is_safe_badge_name("badge.png"));
}

static void test_http_cfg_escaping(void) {
	char* buf = NULL;
	size_t len = 0;
	size_t cap = 0;

	ASSERT_TRUE(http_append_escaped_cfg_str(&buf, &len, &cap, "https://example.com/a\"b\\c"));
	ASSERT_EQ_STR("https://example.com/a\\\"b\\\\c", buf);

	ASSERT_TRUE(!http_append_escaped_cfg_str(&buf, &len, &cap, "bad\nline"));
	ASSERT_TRUE(!http_append_escaped_cfg_str(&buf, &len, &cap, "bad\rline"));
	ASSERT_TRUE(!http_append_escaped_cfg_str(&buf, &len, &cap, NULL));
	free(buf);
}

static void test_http_parse_batch_result_line(void) {
	size_t idx = 99;
	int http_code = -1;
	int exit_code = -1;

	ASSERT_TRUE(http_parse_batch_result_line("0\t200\t0", &idx, &http_code, &exit_code));
	ASSERT_EQ_INT(0, (int)idx);
	ASSERT_EQ_INT(200, http_code);
	ASSERT_EQ_INT(0, exit_code);

	ASSERT_TRUE(http_parse_batch_result_line("5\t200\t18\r", &idx, &http_code, &exit_code));
	ASSERT_EQ_INT(5, (int)idx);
	ASSERT_EQ_INT(200, http_code);
	ASSERT_EQ_INT(18, exit_code);

	ASSERT_TRUE(http_parse_batch_result_line("12\t429\t22", &idx, &http_code, &exit_code));
	ASSERT_EQ_INT(12, (int)idx);
	ASSERT_EQ_INT(429, http_code);
	ASSERT_EQ_INT(22, exit_code);

	ASSERT_TRUE(!http_parse_batch_result_line("", &idx, &http_code, &exit_code));
	ASSERT_TRUE(!http_parse_batch_result_line("bad\tline", &idx, &http_code, &exit_code));
	ASSERT_TRUE(!http_parse_batch_result_line("0\t200\t0\textra", &idx, &http_code, &exit_code));
	ASSERT_TRUE(!http_parse_batch_result_line(NULL, &idx, &http_code, &exit_code));
}

static bool install_fake_curl(const char* bin_dir, const char* script_body,
                              char* saved_path, size_t saved_size) {
	const char* cur = getenv("PATH");
	snprintf(saved_path, saved_size, "%s", cur ? cur : "");

	if (!cache_mkdirs(bin_dir)) {
		return false;
	}
	char curl_path[CACHE_MAX_PATH];
	snprintf(curl_path, sizeof(curl_path), "%s/curl", bin_dir);
	if (!write_raw_file(curl_path, script_body, strlen(script_body))) {
		return false;
	}
	if (chmod(curl_path, 0755) != 0) {
		return false;
	}

	char new_path[4096];
	snprintf(new_path, sizeof(new_path), "%s:%s", bin_dir, saved_path);
	return setenv("PATH", new_path, 1) == 0;
}

static void restore_path_env(const char* saved_path) {
	setenv("PATH", saved_path, 1);
}

static void test_http_download_batch_mixed_and_stale_tmp(void) {
	char tmp_dir[] = "/tmp/ra_http_batch_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	char bin_dir[CACHE_MAX_PATH];
	snprintf(bin_dir, sizeof(bin_dir), "%s/bin", tmp_dir);

	const char* fake_curl =
		"#!/bin/sh\n"
		"idx=0\n"
		"rc=0\n"
		"cur_url=''\n"
		"while IFS= read -r line; do\n"
		"  case \"$line\" in\n"
		"    url\\ =\\ *)\n"
		"      cur_url=$(printf '%s' \"$line\" | sed 's/^url = \"//; s/\"$//')\n"
		"      ;;\n"
		"    output\\ =\\ *)\n"
		"      out=$(printf '%s' \"$line\" | sed 's/^output = \"//; s/\"$//')\n"
		"      case \"$cur_url\" in\n"
		"        */ok.png)\n"
		"          printf 'PNG_OK' > \"$out\"\n"
		"          printf '%d\\t200\\t0\\n' \"$idx\"\n"
		"          ;;\n"
		"        */partial.png)\n"
		"          printf 'HALF' > \"$out\"\n"
		"          printf '%d\\t200\\t18\\n' \"$idx\"\n"
		"          rc=18\n"
		"          ;;\n"
		"        */empty.png)\n"
		"          : > \"$out\"\n"
		"          printf '%d\\t200\\t0\\n' \"$idx\"\n"
		"          ;;\n"
		"        */missing.png)\n"
		"          printf '%d\\t404\\t22\\n' \"$idx\"\n"
		"          rc=22\n"
		"          ;;\n"
		"      esac\n"
		"      idx=$((idx + 1))\n"
		"      ;;\n"
		"  esac\n"
		"done\n"
		"exit $rc\n";

	char saved_path[4096];
	ASSERT_TRUE(install_fake_curl(bin_dir, fake_curl, saved_path, sizeof(saved_path)));

	char p_ok[CACHE_MAX_PATH], p_partial[CACHE_MAX_PATH], p_empty[CACHE_MAX_PATH];
	char p_missing[CACHE_MAX_PATH], p_inject[CACHE_MAX_PATH], p_stale_tmp[CACHE_MAX_PATH];
	snprintf(p_ok, sizeof(p_ok), "%s/ok.png", tmp_dir);
	snprintf(p_partial, sizeof(p_partial), "%s/partial.png", tmp_dir);
	snprintf(p_empty, sizeof(p_empty), "%s/empty.png", tmp_dir);
	snprintf(p_missing, sizeof(p_missing), "%s/missing.png", tmp_dir);
	snprintf(p_inject, sizeof(p_inject), "%s/inject.png", tmp_dir);
	snprintf(p_stale_tmp, sizeof(p_stale_tmp), "%s/missing.png.tmp", tmp_dir);

	/* Pre-seed a stale .tmp file for a URL that will 404. */
	ASSERT_TRUE(write_raw_file(p_stale_tmp, "STALE_GARBAGE", 13));

	HttpDownloadItem items[5] = {
		{ "https://example.com/ok.png", p_ok },
		{ "https://example.com/partial.png", p_partial },
		{ "https://example.com/empty.png", p_empty },
		{ "https://example.com/missing.png", p_missing },
		{ "https://example.com/bad\noutput = /tmp/evil", p_inject },
	};

	size_t errors = 0;
	size_t ok_count = http_download_batch(items, 5, 4, &errors);
	restore_path_env(saved_path);

	ASSERT_EQ_INT(1, (int)ok_count);
	ASSERT_EQ_INT(4, (int)errors);

	char body[64];
	ASSERT_TRUE(read_file_str(p_ok, body, sizeof(body)));
	ASSERT_EQ_STR("PNG_OK", body);

	char tmp_check[CACHE_MAX_PATH + 16];
	snprintf(tmp_check, sizeof(tmp_check), "%s.tmp", p_ok);
	ASSERT_TRUE(!file_exists(tmp_check));

	ASSERT_TRUE(!file_exists(p_partial));
	snprintf(tmp_check, sizeof(tmp_check), "%s.tmp", p_partial);
	ASSERT_TRUE(!file_exists(tmp_check));

	ASSERT_TRUE(!file_exists(p_empty));
	snprintf(tmp_check, sizeof(tmp_check), "%s.tmp", p_empty);
	ASSERT_TRUE(!file_exists(tmp_check));

	ASSERT_TRUE(!file_exists(p_missing));
	ASSERT_TRUE(!file_exists(p_stale_tmp));
	ASSERT_TRUE(!file_exists(p_inject));

	unlink(p_ok);
	char curl_path[CACHE_MAX_PATH + 16];
	snprintf(curl_path, sizeof(curl_path), "%s/curl", bin_dir);
	unlink(curl_path);
	rmdir(bin_dir);
	rmdir(tmp_dir);
}

static void test_http_download_batch_429_retry(void) {
	char tmp_dir[] = "/tmp/ra_http_429_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	char bin_dir[CACHE_MAX_PATH];
	char counter_file[CACHE_MAX_PATH];
	snprintf(bin_dir, sizeof(bin_dir), "%s/bin", tmp_dir);
	snprintf(counter_file, sizeof(counter_file), "%s/calls.txt", tmp_dir);

	char fake_curl[2048];
	snprintf(fake_curl, sizeof(fake_curl),
		"#!/bin/sh\n"
		"cfile='%s'\n"
		"n=0\n"
		"if [ -f \"$cfile\" ]; then n=$(cat \"$cfile\"); fi\n"
		"n=$((n + 1))\n"
		"printf '%%d' \"$n\" > \"$cfile\"\n"
		"idx=0\n"
		"rc=0\n"
		"while IFS= read -r line; do\n"
		"  case \"$line\" in\n"
		"    output\\ =\\ *)\n"
		"      out=$(printf '%%s' \"$line\" | sed 's/^output = \"//; s/\"$//')\n"
		"      if [ \"$n\" -eq 1 ]; then\n"
		"        printf '%%d\\t429\\t22\\n' \"$idx\"\n"
		"        rc=22\n"
		"      else\n"
		"        printf 'RETRY_OK' > \"$out\"\n"
		"        printf '%%d\\t200\\t0\\n' \"$idx\"\n"
		"      fi\n"
		"      idx=$((idx + 1))\n"
		"      ;;\n"
		"  esac\n"
		"done\n"
		"exit $rc\n",
		counter_file);

	char saved_path[4096];
	ASSERT_TRUE(install_fake_curl(bin_dir, fake_curl, saved_path, sizeof(saved_path)));

	char dest[CACHE_MAX_PATH];
	snprintf(dest, sizeof(dest), "%s/badge_429.png", tmp_dir);
	HttpDownloadItem item = { "https://example.com/badge_429.png", dest };

	size_t errors = 0;
	size_t ok_count = http_download_batch(&item, 1, 2, &errors);
	restore_path_env(saved_path);

	ASSERT_EQ_INT(1, (int)ok_count);
	ASSERT_EQ_INT(0, (int)errors);

	char body[64];
	ASSERT_TRUE(read_file_str(dest, body, sizeof(body)));
	ASSERT_EQ_STR("RETRY_OK", body);

	char calls[16];
	ASSERT_TRUE(read_file_str(counter_file, calls, sizeof(calls)));
	ASSERT_EQ_STR("2", calls);

	unlink(dest);
	unlink(counter_file);
	char curl_path[CACHE_MAX_PATH + 16];
	snprintf(curl_path, sizeof(curl_path), "%s/curl", bin_dir);
	unlink(curl_path);
	rmdir(bin_dir);
	rmdir(tmp_dir);
}

static void test_json_parse_string_utf8_and_escapes(void) {
	/* Raw UTF-8 bytes must pass through unchanged (no double-encoding). */
	const char* raw_utf8 = "\"Pok\xC3\xA9mon Emerald (USA).gba\"";
	const char* p = raw_utf8;
	char* out = NULL;
	ASSERT_TRUE(json_parse_string(&p, &out));
	ASSERT_EQ_STR("Pok\xC3\xA9mon Emerald (USA).gba", out);
	ASSERT_EQ_INT('\0', *p);
	free(out);

	/* \uXXXX escape decodes to UTF-8. */
	const char* esc_u = "\"Pok\\u00e9mon\"";
	p = esc_u;
	out = NULL;
	ASSERT_TRUE(json_parse_string(&p, &out));
	ASSERT_EQ_STR("Pok\xC3\xA9mon", out);
	free(out);

	/* UTF-16 surrogate pair decodes to 4-byte UTF-8 (U+1F3AE video game emoji). */
	const char* surr = "\"\\uD83C\\uDFAE\"";
	p = surr;
	out = NULL;
	ASSERT_TRUE(json_parse_string(&p, &out));
	ASSERT_EQ_STR("\xF0\x9F\x8E\xAE", out);
	free(out);

	/* Standard JSON escapes. */
	const char* esc = "\"a\\\"b\\\\c\\nd\"";
	p = esc;
	out = NULL;
	ASSERT_TRUE(json_parse_string(&p, &out));
	ASSERT_EQ_STR("a\"b\\c\nd", out);
	free(out);

	/* Malformed strings must fail cleanly. */
	const char* bad1 = "\"unterminated";
	p = bad1;
	ASSERT_TRUE(!json_parse_string(&p, &out));

	const char* bad2 = "\"\\z\"";
	p = bad2;
	ASSERT_TRUE(!json_parse_string(&p, &out));

	const char* bad3 = "\"\\u12\"";
	p = bad3;
	ASSERT_TRUE(!json_parse_string(&p, &out));

	const char* bad4 = "123";
	p = bad4;
	ASSERT_TRUE(!json_parse_string(&p, &out));
}

typedef struct {
	char names[8][128];
	long selected[8];
	size_t count;
} ParsedItems;

static void record_parsed_item(const char* name, long selected, void* ctx) {
	ParsedItems* items = (ParsedItems*)ctx;
	if (items->count < 8) {
		snprintf(items->names[items->count], sizeof(items->names[0]), "%s", name);
		items->selected[items->count] = selected;
		items->count++;
	}
}

static void test_parse_minui_list_json_utf8_checklist(void) {
	char tmp_dir[] = "/tmp/ra_json_test_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	char json_path[CACHE_MAX_PATH];
	snprintf(json_path, sizeof(json_path), "%s/games.json", tmp_dir);

	const char* json_body =
		"{\n"
		"  \"items\": [\n"
		"    {\"name\": \"Pok\xC3\xA9mon Emerald (USA).gba\", \"selected\": true, \"extra\": [1, 2, null]},\n"
		"    {\"name\": \"Castlevania: \\\"Aria\\\" of Sorrow.gba\", \"selected\": 0},\n"
		"    {\"name\": \"Metroid \\u0026 Zero Mission.gba\", \"selected\": 1}\n"
		"  ]\n"
		"}\n";
	ASSERT_TRUE(write_raw_file(json_path, json_body, strlen(json_body)));

	ParsedItems parsed;
	memset(&parsed, 0, sizeof(parsed));
	ASSERT_TRUE(parse_minui_list_json(json_path, "items", record_parsed_item, &parsed));
	ASSERT_EQ_INT(3, (int)parsed.count);
	ASSERT_EQ_STR("Pok\xC3\xA9mon Emerald (USA).gba", parsed.names[0]);
	ASSERT_EQ_INT(1, parsed.selected[0]);
	ASSERT_EQ_STR("Castlevania: \"Aria\" of Sorrow.gba", parsed.names[1]);
	ASSERT_EQ_INT(0, parsed.selected[1]);
	ASSERT_EQ_STR("Metroid & Zero Mission.gba", parsed.names[2]);
	ASSERT_EQ_INT(1, parsed.selected[2]);

	/* Malformed JSON must return false. */
	const char* bad_json = "{\"items\": [{\"name\": \"broken\"";
	ASSERT_TRUE(write_raw_file(json_path, bad_json, strlen(bad_json)));
	memset(&parsed, 0, sizeof(parsed));
	ASSERT_TRUE(!parse_minui_list_json(json_path, "items", record_parsed_item, &parsed));

	unlink(json_path);
	rmdir(tmp_dir);
}

typedef struct {
	size_t calls;
	size_t last_done;
	size_t last_total;
	bool monotonic;
} ClearProgressRec;

static void record_clear_progress(size_t done, size_t total, void* ctx) {
	ClearProgressRec* rec = (ClearProgressRec*)ctx;
	if (done < rec->last_done || done > total) {
		rec->monotonic = false;
	}
	rec->calls++;
	rec->last_done = done;
	rec->last_total = total;
}

static void test_cache_clear_badges(void) {
	char tmp_dir[] = "/tmp/ra_clear_badges_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	char badges_dir[256];
	snprintf(badges_dir, sizeof(badges_dir), "%s/.ra/badges", tmp_dir);
	ASSERT_TRUE(cache_mkdirs(badges_dir));

	char b1[512], b1_lock[512], b2[512], b2_lock_tmp[512], b3_tmp[512], notes[512];
	snprintf(b1, sizeof(b1), "%s/100.png", badges_dir);
	snprintf(b1_lock, sizeof(b1_lock), "%s/100_lock.png", badges_dir);
	snprintf(b2, sizeof(b2), "%s/200.png", badges_dir);
	snprintf(b2_lock_tmp, sizeof(b2_lock_tmp), "%s/200_lock.png.tmp", badges_dir);
	snprintf(b3_tmp, sizeof(b3_tmp), "%s/300.png.tmp", badges_dir);
	snprintf(notes, sizeof(notes), "%s/keep.txt", badges_dir);

	ASSERT_TRUE(write_raw_file(b1, "png", 3));
	ASSERT_TRUE(write_raw_file(b1_lock, "png", 3));
	ASSERT_TRUE(write_raw_file(b2, "png", 3));
	ASSERT_TRUE(write_raw_file(b2_lock_tmp, "tmp", 3));
	ASSERT_TRUE(write_raw_file(b3_tmp, "tmp", 3));
	ASSERT_TRUE(write_raw_file(notes, "txt", 3));

	/* Locked-only clear deletes *_lock.png and *_lock.png.tmp with progress callbacks. */
	ClearProgressRec rec = { .calls = 0, .last_done = 0, .last_total = 0, .monotonic = true };
	ASSERT_EQ_INT(2, (int)cache_clear_badges_ex(tmp_dir, true, record_clear_progress, &rec));
	ASSERT_EQ_INT(2, (int)rec.calls);
	ASSERT_EQ_INT(2, (int)rec.last_done);
	ASSERT_EQ_INT(2, (int)rec.last_total);
	ASSERT_TRUE(rec.monotonic);
	ASSERT_TRUE(file_exists(b1));
	ASSERT_TRUE(file_exists(b2));
	ASSERT_TRUE(file_exists(b3_tmp));
	ASSERT_TRUE(!file_exists(b1_lock));
	ASSERT_TRUE(!file_exists(b2_lock_tmp));
	ASSERT_TRUE(file_exists(notes));

	/* Full clear deletes remaining .png and .png.tmp files without touching non-badge files. */
	rec = (ClearProgressRec){ .calls = 0, .last_done = 0, .last_total = 0, .monotonic = true };
	ASSERT_EQ_INT(3, (int)cache_clear_badges_ex(tmp_dir, false, record_clear_progress, &rec));
	ASSERT_EQ_INT(3, (int)rec.calls);
	ASSERT_EQ_INT(3, (int)rec.last_done);
	ASSERT_EQ_INT(3, (int)rec.last_total);
	ASSERT_TRUE(rec.monotonic);
	ASSERT_TRUE(!file_exists(b1));
	ASSERT_TRUE(!file_exists(b2));
	ASSERT_TRUE(!file_exists(b3_tmp));
	ASSERT_TRUE(file_exists(notes));

	/* Clearing again is a safe no-op returning 0. */
	ASSERT_EQ_INT(0, (int)cache_clear_badges(tmp_dir, false));

	unlink(notes);
	rmdir(badges_dir);
	char ra_dir[256];
	snprintf(ra_dir, sizeof(ra_dir), "%s/.ra", tmp_dir);
	rmdir(ra_dir);
	rmdir(tmp_dir);
}

static int g_inspect_calls = 0;

static CacheGameStatus inspect_signed_game_sets(const char* path) {
	g_inspect_calls++;
	char* body = NULL;
	size_t body_len = 0;
	if (!cache_read_file(path, &body, &body_len)) {
		return CACHE_GAME_MISSING_FILE;
	}

	rc_api_server_response_t srv = {
		.body = body,
		.body_length = body_len,
		.http_status_code = 200
	};
	rc_api_fetch_game_sets_response_t sets;
	int rc = rc_api_process_fetch_game_sets_server_response(&sets, &srv);
	free(body);

	CacheGameStatus status = CACHE_GAME_MISSING_FILE;
	if (rc == RC_OK && sets.response.succeeded) {
		if (sets.id == 0) {
			status = CACHE_GAME_UNRECOGNIZED;
		} else {
			bool has_ach = false;
			for (uint32_t s = 0; s < sets.num_sets; s++) {
				if (sets.sets[s].num_achievements > 0) {
					has_ach = true;
					break;
				}
			}
			status = has_ach ? CACHE_GAME_HAS_ACHIEVEMENTS : CACHE_GAME_NO_ACHIEVEMENTS;
		}
	}
	rc_api_destroy_fetch_game_sets_response(&sets);
	return status;
}

static void test_cache_collect_missing(void) {
	char tmp_dir[] = "/tmp/ra_missing_test_XXXXXX";
	ASSERT_TRUE(mkdtemp(tmp_dir) != NULL);

	char cache_dir[256];
	snprintf(cache_dir, sizeof(cache_dir), "%s/.ra/offline/cache", tmp_dir);
	ASSERT_TRUE(cache_mkdirs(cache_dir));

	const char* h_has_ach = "11111111111111111111111111111111";
	const char* h_no_set  = "22222222222222222222222222222222";
	const char* h_unrec   = "33333333333333333333333333333333";
	const char* h_missing = "44444444444444444444444444444444";

	const char* json_has_ach =
		"{\"Success\":true,\"GameId\":228,\"Title\":\"SMW\",\"ConsoleId\":3,"
		"\"ImageIconUrl\":\"/Images/1.png\",\"Sets\":[{\"AchievementSetId\":1,"
		"\"GameId\":228,\"Title\":\"SMW\",\"Type\":\"core\",\"ImageIconUrl\":\"/Images/1.png\","
		"\"Achievements\":[{\"ID\":10,\"Title\":\"Start\",\"Description\":\"Play\","
		"\"Points\":5,\"MemAddr\":\"0=0\",\"BadgeName\":\"00001\",\"Flags\":3,"
		"\"Author\":\"dev\",\"Created\":1,\"Modified\":1}],\"Leaderboards\":[]}]}";
	const char* json_no_set =
		"{\"Success\":true,\"GameId\":999,\"Title\":\"Empty Game\",\"ConsoleId\":3,"
		"\"ImageIconUrl\":\"/Images/1.png\",\"Sets\":[]}";
	const char* json_unrec =
		"{\"Success\":true,\"GameId\":0,\"Title\":\"\",\"ConsoleId\":0,"
		"\"ImageIconUrl\":\"/Images/0.png\",\"Sets\":[]}";

	char p_has[512], p_noset[512], p_unrec[512];
	cache_achievementsets_path(tmp_dir, h_has_ach, p_has, sizeof(p_has));
	cache_achievementsets_path(tmp_dir, h_no_set, p_noset, sizeof(p_noset));
	cache_achievementsets_path(tmp_dir, h_unrec, p_unrec, sizeof(p_unrec));

	ASSERT_TRUE(cache_write_file(p_has, json_has_ach, strlen(json_has_ach)));
	ASSERT_TRUE(cache_write_file(p_noset, json_no_set, strlen(json_no_set)));
	ASSERT_TRUE(cache_write_file(p_unrec, json_unrec, strlen(json_unrec)));

	char index_path[CACHE_MAX_PATH];
	cache_index_path(tmp_dir, index_path, sizeof(index_path));
	ScraperIndex idx;
	scraper_index_init(&idx);
	ASSERT_TRUE(scraper_index_upsert(&idx, "SFC/Super Mario World.sfc", RC_CONSOLE_SUPER_NINTENDO, 1, 10, h_has_ach));
	ASSERT_TRUE(scraper_index_upsert(&idx, "PS/Torneko.chd", RC_CONSOLE_PLAYSTATION, 2, 20, h_no_set));
	ASSERT_TRUE(scraper_index_upsert(&idx, "GBA/Hack B.gba", RC_CONSOLE_GAMEBOY_ADVANCE, 3, 30, h_unrec));
	/* Duplicate hash tests deduplicated file inspection. */
	ASSERT_TRUE(scraper_index_upsert(&idx, "GBA/Hack A.gba", RC_CONSOLE_GAMEBOY_ADVANCE, 4, 30, h_unrec));
	ASSERT_TRUE(scraper_index_upsert(&idx, "GBA/Unsynced.gba", RC_CONSOLE_GAMEBOY_ADVANCE, 5, 40, h_missing));
	ASSERT_TRUE(scraper_index_save(&idx, index_path));
	scraper_index_free(&idx);

	g_inspect_calls = 0;
	MissingGameList missing;
	ASSERT_TRUE(cache_collect_missing(tmp_dir, inspect_signed_game_sets, &missing));

	/* 4 unique hashes inspected (not 5). */
	ASSERT_EQ_INT(4, g_inspect_calls);
	/* 4 missing ROMs (SMW excluded), sorted by system then filename. */
	ASSERT_EQ_INT(4, (int)missing.count);
	ASSERT_EQ_STR("GBA", missing.items[0].system_folder);
	ASSERT_EQ_STR("Hack A.gba", missing.items[0].filename);
	ASSERT_EQ_INT(CACHE_GAME_UNRECOGNIZED, missing.items[0].status);

	ASSERT_EQ_STR("GBA", missing.items[1].system_folder);
	ASSERT_EQ_STR("Hack B.gba", missing.items[1].filename);
	ASSERT_EQ_INT(CACHE_GAME_UNRECOGNIZED, missing.items[1].status);

	ASSERT_EQ_STR("GBA", missing.items[2].system_folder);
	ASSERT_EQ_STR("Unsynced.gba", missing.items[2].filename);
	ASSERT_EQ_INT(CACHE_GAME_MISSING_FILE, missing.items[2].status);

	ASSERT_EQ_STR("PS", missing.items[3].system_folder);
	ASSERT_EQ_STR("Torneko.chd", missing.items[3].filename);
	ASSERT_EQ_INT(CACHE_GAME_NO_ACHIEVEMENTS, missing.items[3].status);

	missing_game_list_free(&missing);
	unlink(p_has);
	unlink(p_noset);
	unlink(p_unrec);
	unlink(index_path);
	rmdir(cache_dir);
	char offline_dir[256], ra_dir[256];
	snprintf(offline_dir, sizeof(offline_dir), "%s/.ra/offline", tmp_dir);
	snprintf(ra_dir, sizeof(ra_dir), "%s/.ra", tmp_dir);
	rmdir(offline_dir);
	rmdir(ra_dir);
	rmdir(tmp_dir);
}

int main(void) {
	test_ra_extract_emu_tag();
	test_ra_get_console_id();
	test_cache_paths();
	test_sha256_nist_vectors();
	test_cache_binary_format_and_corruption();
	test_scraper_index_lifecycle();
	test_cache_format_size();
	test_cache_collect_stats();
	test_cache_clear_badges();
	test_cache_collect_missing();
	test_ra_is_disc_console();
	test_parse_badge_mode();
	test_ra_format_display_name();
	test_ra_is_safe_badge_name();
	test_http_cfg_escaping();
	test_http_parse_batch_result_line();
	test_http_download_batch_mixed_and_stale_tmp();
	test_http_download_batch_429_retry();
	test_json_parse_string_utf8_and_escapes();
	test_parse_minui_list_json_utf8_checklist();

	if (g_tests_failed > 0) {
		fprintf(stderr, "%d/%d assertions failed\n", g_tests_failed, g_tests_run);
		return 1;
	}
	printf("All %d unit test assertions passed.\n", g_tests_run);
	return 0;
}
