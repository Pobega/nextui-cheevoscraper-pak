#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HTTP_DEFAULT_DELAY_MS 250

typedef struct {
	int delay_ms;
	int64_t last_request_ms;
} HttpClient;

typedef struct {
	int status_code;
	char* body;
	size_t body_len;
} HttpResponse;

void http_client_init(HttpClient* client, int delay_ms);
void http_response_free(HttpResponse* resp);

/**
 * Perform an HTTP POST with application/x-www-form-urlencoded body via curl.
 * Enforces rate-limit delay and exponential backoff on HTTP 429.
 * Returns true if curl executed and a valid HTTP status was parsed.
 */
bool http_post_form(HttpClient* client, const char* url, const char* post_data, HttpResponse* out_resp);

/**
 * Download a URL directly to dest_path atomically via curl.
 * Enforces rate-limit delay and exponential backoff on HTTP 429.
 * Returns HTTP status code (200 on success), or -1 on local/exec error.
 */
int http_download_file(HttpClient* client, const char* url, const char* dest_path);

typedef struct {
	const char* url;
	const char* dest_path;
} HttpDownloadItem;

/**
 * Escape a string for inclusion inside a double-quoted curl --config value.
 * Rejects NULL pointers and CR/LF characters (which could inject new directives).
 */
bool http_append_escaped_cfg_str(char** buf, size_t* len, size_t* cap, const char* s);

/**
 * Parse one line of curl --write-out "%{urlnum}\t%{http_code}\t%{exitcode}\n".
 * Returns true if all three fields are valid integers.
 */
bool http_parse_batch_result_line(const char* line, size_t* out_index,
                                  int* out_http_code, int* out_exit_code);

/**
 * Download multiple URLs in parallel via curl --parallel --config -.
 * Does not apply the API rate-limit delay (intended for static CDN assets).
 * Unlinks stale .tmp files beforehand, verifies per-transfer HTTP 200 and
 * curl exitcode == 0 before promoting <dest_path>.tmp, and retries HTTP 429
 * items with exponential backoff.
 * Returns the number of successfully downloaded files.
 */
size_t http_download_batch(const HttpDownloadItem* items, size_t count,
                           int max_parallel, size_t* out_errors);

#endif
