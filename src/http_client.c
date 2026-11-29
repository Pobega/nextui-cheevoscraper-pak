#define _POSIX_C_SOURCE 200809L
#include "http_client.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define HTTP_CONNECT_TIMEOUT_ARG "15"
#define HTTP_MAX_TIME_ARG "30"
#define HTTP_USER_AGENT "NextUI-RA-Cache/0.1"
#define HTTP_MAX_RETRIES 4
#ifndef HTTP_INITIAL_BACKOFF_MS
#define HTTP_INITIAL_BACKOFF_MS 2000
#endif
#define HTTP_READ_CHUNK 4096
#define HTTP_MAX_RESPONSE_BYTES (16u * 1024u * 1024u)
#define HTTP_STATUS_TOO_MANY_REQUESTS 429
#define HTTP_STATUS_OK 200
#define MS_PER_SEC 1000LL
#define NS_PER_MS 1000000LL

static int64_t monotonic_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * MS_PER_SEC + (int64_t)(ts.tv_nsec / NS_PER_MS);
}

static void sleep_ms(int ms) {
	if (ms <= 0) {
		return;
	}
	struct timespec req = {
		.tv_sec = ms / MS_PER_SEC,
		.tv_nsec = (long)(ms % MS_PER_SEC) * NS_PER_MS,
	};
	while (nanosleep(&req, &req) == -1 && errno == EINTR) {
	}
}

static void enforce_rate_limit(HttpClient* client) {
	if (client->delay_ms <= 0 || client->last_request_ms == 0) {
		return;
	}
	int64_t elapsed = monotonic_ms() - client->last_request_ms;
	if (elapsed < client->delay_ms) {
		sleep_ms((int)(client->delay_ms - elapsed));
	}
}

static bool write_all(int fd, const char* data, size_t len) {
	size_t off = 0;
	while (off < len) {
		ssize_t n = write(fd, data + off, len - off);
		if (n < 0) {
			if (errno == EINTR) {
				continue;
			}
			return false;
		}
		off += (size_t)n;
	}
	return true;
}

static bool read_all_fd(int fd, char** out_buf, size_t* out_len) {
	size_t cap = HTTP_READ_CHUNK;
	size_t len = 0;
	char* buf = malloc(cap);
	if (!buf) {
		return false;
	}

	for (;;) {
		if (len + HTTP_READ_CHUNK + 1 > cap) {
			if (cap >= HTTP_MAX_RESPONSE_BYTES) {
				free(buf);
				return false;
			}
			size_t new_cap = cap * 2;
			if (new_cap > HTTP_MAX_RESPONSE_BYTES + 1) {
				new_cap = HTTP_MAX_RESPONSE_BYTES + 1;
			}
			char* grown = realloc(buf, new_cap);
			if (!grown) {
				free(buf);
				return false;
			}
			buf = grown;
			cap = new_cap;
		}

		ssize_t n = read(fd, buf + len, cap - len - 1);
		if (n < 0) {
			if (errno == EINTR) {
				continue;
			}
			free(buf);
			return false;
		}
		if (n == 0) {
			break;
		}
		len += (size_t)n;
	}

	buf[len] = '\0';
	*out_buf = buf;
	*out_len = len;
	return true;
}

#define HTTP_TMP_PATH_MAX 1040

static bool exec_curl(char* const argv[], const char* stdin_data, bool allow_nonzero_exit,
                      char** out_stdout, size_t* out_len) {
	int stdin_pipe[2] = { -1, -1 };
	int stdout_pipe[2] = { -1, -1 };

	*out_stdout = NULL;
	*out_len = 0;

	if (stdin_data && pipe(stdin_pipe) != 0) {
		return false;
	}
	if (pipe(stdout_pipe) != 0) {
		if (stdin_data) {
			close(stdin_pipe[0]);
			close(stdin_pipe[1]);
		}
		return false;
	}

	pid_t pid = fork();
	if (pid < 0) {
		if (stdin_data) {
			close(stdin_pipe[0]);
			close(stdin_pipe[1]);
		}
		close(stdout_pipe[0]);
		close(stdout_pipe[1]);
		return false;
	}

	if (pid == 0) {
		if (stdin_data) {
			dup2(stdin_pipe[0], STDIN_FILENO);
			close(stdin_pipe[0]);
			close(stdin_pipe[1]);
		}
		dup2(stdout_pipe[1], STDOUT_FILENO);
		close(stdout_pipe[0]);
		close(stdout_pipe[1]);
		execvp("curl", argv);
		_exit(127);
	}

	bool write_ok = true;
	if (stdin_data) {
		close(stdin_pipe[0]);
		size_t slen = strlen(stdin_data);
		write_ok = write_all(stdin_pipe[1], stdin_data, slen);
		close(stdin_pipe[1]);
	}
	close(stdout_pipe[1]);

	bool read_ok = read_all_fd(stdout_pipe[0], out_stdout, out_len);
	close(stdout_pipe[0]);

	int status = 0;
	while (waitpid(pid, &status, 0) == -1 && errno == EINTR) {
	}

	if (!write_ok || !read_ok || !WIFEXITED(status)) {
		free(*out_stdout);
		*out_stdout = NULL;
		*out_len = 0;
		return false;
	}
	if (!allow_nonzero_exit && WEXITSTATUS(status) != 0) {
		free(*out_stdout);
		*out_stdout = NULL;
		*out_len = 0;
		return false;
	}
	return true;
}

void http_client_init(HttpClient* client, int delay_ms) {
	signal(SIGPIPE, SIG_IGN);
	client->delay_ms = delay_ms >= 0 ? delay_ms : HTTP_DEFAULT_DELAY_MS;
	client->last_request_ms = 0;
}

void http_response_free(HttpResponse* resp) {
	if (!resp) {
		return;
	}
	free(resp->body);
	resp->body = NULL;
	resp->body_len = 0;
	resp->status_code = 0;
}

static bool curl_needs_insecure(void) {
	static const char* const ca_paths[] = {
		"/etc/ssl/certs/ca-certificates.crt",
		"/etc/pki/tls/certs/ca-bundle.crt",
		"/etc/ssl/ca-bundle.pem",
		"/etc/ssl/cert.pem",
	};
	for (size_t i = 0; i < sizeof(ca_paths) / sizeof(ca_paths[0]); i++) {
		if (access(ca_paths[i], R_OK) == 0) {
			return false;
		}
	}
	return true;
}

static bool post_once(HttpClient* client, const char* url, const char* post_data, HttpResponse* out_resp) {
	enforce_rate_limit(client);

	char* argv[24];
	int argc = 0;
	argv[argc++] = "curl";
	argv[argc++] = "--silent";
	argv[argc++] = "--show-error";
	argv[argc++] = "--location";
	if (curl_needs_insecure()) {
		argv[argc++] = "--insecure";
	}
	argv[argc++] = "--connect-timeout";
	argv[argc++] = HTTP_CONNECT_TIMEOUT_ARG;
	argv[argc++] = "--max-time";
	argv[argc++] = HTTP_MAX_TIME_ARG;
	argv[argc++] = "-A";
	argv[argc++] = HTTP_USER_AGENT;
	argv[argc++] = "-H";
	argv[argc++] = "Content-Type: application/x-www-form-urlencoded";
	argv[argc++] = "--data-binary";
	argv[argc++] = "@-";
	argv[argc++] = "--write-out";
	argv[argc++] = "\n%{http_code}";
	argv[argc++] = (char*)url;
	argv[argc] = NULL;

	char* raw = NULL;
	size_t raw_len = 0;
	bool ok = exec_curl(argv, post_data ? post_data : "", false, &raw, &raw_len);
	client->last_request_ms = monotonic_ms();
	if (!ok || !raw) {
		return false;
	}

	char* last_nl = strrchr(raw, '\n');
	if (!last_nl) {
		free(raw);
		return false;
	}

	*last_nl = '\0';
	int code = (int)strtol(last_nl + 1, NULL, 10);
	out_resp->status_code = code;
	out_resp->body = raw;
	out_resp->body_len = (size_t)(last_nl - raw);
	return code > 0;
}

bool http_post_form(HttpClient* client, const char* url, const char* post_data, HttpResponse* out_resp) {
	memset(out_resp, 0, sizeof(*out_resp));
	int backoff_ms = HTTP_INITIAL_BACKOFF_MS;

	for (int attempt = 0; attempt <= HTTP_MAX_RETRIES; attempt++) {
		if (!post_once(client, url, post_data, out_resp)) {
			return false;
		}
		if (out_resp->status_code != HTTP_STATUS_TOO_MANY_REQUESTS) {
			return true;
		}
		if (attempt < HTTP_MAX_RETRIES) {
			fprintf(stderr, "HTTP 429 rate limited, backing off %d ms...\n", backoff_ms);
			http_response_free(out_resp);
			sleep_ms(backoff_ms);
			backoff_ms *= 2;
		}
	}
	return true;
}

static int download_once(HttpClient* client, const char* url, const char* tmp_path) {
	enforce_rate_limit(client);

	char* argv[24];
	int argc = 0;
	argv[argc++] = "curl";
	argv[argc++] = "--silent";
	argv[argc++] = "--show-error";
	argv[argc++] = "--location";
	if (curl_needs_insecure()) {
		argv[argc++] = "--insecure";
	}
	argv[argc++] = "--connect-timeout";
	argv[argc++] = HTTP_CONNECT_TIMEOUT_ARG;
	argv[argc++] = "--max-time";
	argv[argc++] = HTTP_MAX_TIME_ARG;
	argv[argc++] = "-A";
	argv[argc++] = HTTP_USER_AGENT;
	argv[argc++] = "--write-out";
	argv[argc++] = "%{http_code}";
	argv[argc++] = "-o";
	argv[argc++] = (char*)tmp_path;
	argv[argc++] = (char*)url;
	argv[argc] = NULL;

	char* out = NULL;
	size_t out_len = 0;
	bool ok = exec_curl(argv, NULL, false, &out, &out_len);
	client->last_request_ms = monotonic_ms();
	if (!ok || !out) {
		unlink(tmp_path);
		return -1;
	}

	int code = (int)strtol(out, NULL, 10);
	free(out);
	return code > 0 ? code : -1;
}

int http_download_file(HttpClient* client, const char* url, const char* dest_path) {
	if (!url || !dest_path) {
		return -1;
	}
	char tmp_path[HTTP_TMP_PATH_MAX];
	int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", dest_path);
	if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
		return -1;
	}
	unlink(tmp_path);

	int backoff_ms = HTTP_INITIAL_BACKOFF_MS;
	int code = -1;

	for (int attempt = 0; attempt <= HTTP_MAX_RETRIES; attempt++) {
		code = download_once(client, url, tmp_path);
		if (code != HTTP_STATUS_TOO_MANY_REQUESTS) {
			break;
		}
		unlink(tmp_path);
		if (attempt < HTTP_MAX_RETRIES) {
			fprintf(stderr, "HTTP 429 rate limited on download, backing off %d ms...\n", backoff_ms);
			sleep_ms(backoff_ms);
			backoff_ms *= 2;
		}
	}

	if (code == HTTP_STATUS_OK) {
		struct stat st;
		if (stat(tmp_path, &st) == 0 && st.st_size > 0 && rename(tmp_path, dest_path) == 0) {
			return code;
		}
	}

	unlink(tmp_path);
	return code;
}

static bool append_raw_str(char** buf, size_t* len, size_t* cap, const char* s) {
	if (!s) {
		return false;
	}
	size_t slen = strlen(s);
	if (*len + slen + 1 > *cap) {
		size_t next_cap = (*cap == 0) ? 4096 : (*cap * 2);
		while (next_cap < *len + slen + 1) {
			next_cap *= 2;
		}
		char* grown = (char*)realloc(*buf, next_cap);
		if (!grown) {
			return false;
		}
		*buf = grown;
		*cap = next_cap;
	}
	memcpy(*buf + *len, s, slen);
	*len += slen;
	(*buf)[*len] = '\0';
	return true;
}

bool http_append_escaped_cfg_str(char** buf, size_t* len, size_t* cap, const char* s) {
	if (!s) {
		return false;
	}
	for (const char* p = s; *p; p++) {
		char c = *p;
		if (c == '\n' || c == '\r') {
			return false;
		}
		size_t need = (c == '\\' || c == '"') ? 2 : 1;
		if (*len + need + 1 > *cap) {
			size_t next_cap = (*cap == 0) ? 4096 : (*cap * 2);
			while (next_cap < *len + need + 1) {
				next_cap *= 2;
			}
			char* grown = (char*)realloc(*buf, next_cap);
			if (!grown) {
				return false;
			}
			*buf = grown;
			*cap = next_cap;
		}
		if (c == '\\' || c == '"') {
			(*buf)[(*len)++] = '\\';
		}
		(*buf)[(*len)++] = c;
		(*buf)[*len] = '\0';
	}
	return true;
}

bool http_parse_batch_result_line(const char* line, size_t* out_index,
                                  int* out_http_code, int* out_exit_code) {
	if (!line || !*line || !out_index || !out_http_code || !out_exit_code) {
		return false;
	}
	char* end1 = NULL;
	unsigned long idx = strtoul(line, &end1, 10);
	if (end1 == line || *end1 != '\t') {
		return false;
	}
	char* end2 = NULL;
	long http_code = strtol(end1 + 1, &end2, 10);
	if (end2 == end1 + 1 || *end2 != '\t') {
		return false;
	}
	char* end3 = NULL;
	long exit_code = strtol(end2 + 1, &end3, 10);
	if (end3 == end2 + 1 || (*end3 != '\0' && *end3 != '\r' && *end3 != '\n')) {
		return false;
	}
	*out_index = (size_t)idx;
	*out_http_code = (int)http_code;
	*out_exit_code = (int)exit_code;
	return true;
}

static size_t download_batch_once(const HttpDownloadItem* items, size_t count,
                                  int max_parallel, size_t* retry_indices,
                                  size_t* out_retry_count, size_t* out_errors) {
	*out_retry_count = 0;

	char* cfg = NULL;
	size_t cfg_len = 0;
	size_t cfg_cap = 0;

	size_t* valid_map = (size_t*)malloc(count * sizeof(size_t));
	int* item_http = (int*)malloc(count * sizeof(int));
	int* item_exit = (int*)malloc(count * sizeof(int));
	if (!valid_map || !item_http || !item_exit) {
		free(valid_map);
		free(item_http);
		free(item_exit);
		*out_errors += count;
		return 0;
	}

	size_t valid_count = 0;
	for (size_t i = 0; i < count; i++) {
		item_http[i] = -1;
		item_exit[i] = -1;
		if (!items[i].url || !items[i].dest_path) {
			(*out_errors)++;
			continue;
		}
		char tmp_path[HTTP_TMP_PATH_MAX];
		int n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", items[i].dest_path);
		if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
			(*out_errors)++;
			continue;
		}
		unlink(tmp_path);

		size_t saved_len = cfg_len;
		bool appended = append_raw_str(&cfg, &cfg_len, &cfg_cap, "url = \"") &&
		                http_append_escaped_cfg_str(&cfg, &cfg_len, &cfg_cap, items[i].url) &&
		                append_raw_str(&cfg, &cfg_len, &cfg_cap, "\"\noutput = \"") &&
		                http_append_escaped_cfg_str(&cfg, &cfg_len, &cfg_cap, tmp_path) &&
		                append_raw_str(&cfg, &cfg_len, &cfg_cap, "\"\n");
		if (!appended) {
			cfg_len = saved_len;
			if (cfg) {
				cfg[cfg_len] = '\0';
			}
			(*out_errors)++;
			continue;
		}
		valid_map[valid_count++] = i;
	}

	if (valid_count == 0 || !cfg) {
		free(cfg);
		free(valid_map);
		free(item_http);
		free(item_exit);
		return 0;
	}

	char max_par_buf[16];
	snprintf(max_par_buf, sizeof(max_par_buf), "%d", max_parallel);

	char* argv[24];
	int argc = 0;
	argv[argc++] = "curl";
	argv[argc++] = "--silent";
	argv[argc++] = "--show-error";
	argv[argc++] = "--fail";
	argv[argc++] = "--location";
	if (curl_needs_insecure()) {
		argv[argc++] = "--insecure";
	}
	argv[argc++] = "--parallel";
	argv[argc++] = "--parallel-immediate";
	argv[argc++] = "--parallel-max";
	argv[argc++] = max_par_buf;
	argv[argc++] = "--connect-timeout";
	argv[argc++] = HTTP_CONNECT_TIMEOUT_ARG;
	argv[argc++] = "--max-time";
	argv[argc++] = HTTP_MAX_TIME_ARG;
	argv[argc++] = "-A";
	argv[argc++] = HTTP_USER_AGENT;
	argv[argc++] = "--write-out";
	argv[argc++] = "%{urlnum}\t%{http_code}\t%{exitcode}\n";
	argv[argc++] = "--config";
	argv[argc++] = "-";
	argv[argc] = NULL;

	char* out = NULL;
	size_t out_len = 0;
	bool exec_ok = exec_curl(argv, cfg, true, &out, &out_len);
	free(cfg);

	if (exec_ok && out) {
		char* line = out;
		while (line && *line) {
			char* nl = strchr(line, '\n');
			if (nl) {
				*nl = '\0';
			}
			size_t urlnum = 0;
			int hcode = -1;
			int ecode = -1;
			if (http_parse_batch_result_line(line, &urlnum, &hcode, &ecode) &&
			    urlnum < valid_count) {
				size_t orig_idx = valid_map[urlnum];
				item_http[orig_idx] = hcode;
				item_exit[orig_idx] = ecode;
			}
			line = nl ? (nl + 1) : NULL;
		}
	}
	free(out);

	size_t ok_count = 0;
	for (size_t v = 0; v < valid_count; v++) {
		size_t i = valid_map[v];
		char tmp_path[HTTP_TMP_PATH_MAX];
		snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", items[i].dest_path);

		struct stat st;
		if (item_http[i] == HTTP_STATUS_OK && item_exit[i] == 0 &&
		    stat(tmp_path, &st) == 0 && st.st_size > 0 &&
		    rename(tmp_path, items[i].dest_path) == 0) {
			ok_count++;
		} else {
			unlink(tmp_path);
			if (item_http[i] == HTTP_STATUS_TOO_MANY_REQUESTS) {
				retry_indices[(*out_retry_count)++] = i;
			} else {
				(*out_errors)++;
			}
		}
	}

	free(valid_map);
	free(item_http);
	free(item_exit);
	return ok_count;
}

size_t http_download_batch(const HttpDownloadItem* items, size_t count,
                           int max_parallel, size_t* out_errors) {
	if (!items || count == 0) {
		return 0;
	}
	if (max_parallel < 1) {
		max_parallel = 1;
	}

	size_t total_ok = 0;
	size_t local_errors = 0;
	int backoff_ms = HTTP_INITIAL_BACKOFF_MS;

	HttpDownloadItem* cur_items = (HttpDownloadItem*)malloc(count * sizeof(HttpDownloadItem));
	size_t* retry_indices = (size_t*)malloc(count * sizeof(size_t));
	if (!cur_items || !retry_indices) {
		free(cur_items);
		free(retry_indices);
		if (out_errors) {
			*out_errors += count;
		}
		return 0;
	}
	memcpy(cur_items, items, count * sizeof(HttpDownloadItem));
	size_t cur_count = count;

	for (int attempt = 0; attempt <= HTTP_MAX_RETRIES && cur_count > 0; attempt++) {
		size_t retry_count = 0;
		total_ok += download_batch_once(cur_items, cur_count, max_parallel,
		                                retry_indices, &retry_count, &local_errors);
		if (retry_count == 0) {
			cur_count = 0;
			break;
		}
		if (attempt == HTTP_MAX_RETRIES) {
			local_errors += retry_count;
			break;
		}
		fprintf(stderr, "HTTP 429 rate limited on %zu badge(s), backing off %d ms...\n",
		        retry_count, backoff_ms);
		sleep_ms(backoff_ms);
		backoff_ms *= 2;
		for (size_t i = 0; i < retry_count; i++) {
			cur_items[i] = cur_items[retry_indices[i]];
		}
		cur_count = retry_count;
	}

	free(cur_items);
	free(retry_indices);
	if (out_errors) {
		*out_errors += local_errors;
	}
	return total_ok;
}
