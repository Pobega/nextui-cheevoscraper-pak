#include "json_util.h"

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define JSON_FILE_MAX_BYTES (16u * 1024u * 1024u)
#define JSON_INITIAL_STR_CAP 256

static void json_skip_ws(const char** p) {
	while (**p == ' ' || **p == '\t' || **p == '\n' || **p == '\r') {
		(*p)++;
	}
}

static bool json_parse_hex4(const char* p, uint32_t* out) {
	uint32_t val = 0;
	for (int i = 0; i < 4; i++) {
		unsigned char c = (unsigned char)p[i];
		if (!isxdigit(c)) {
			return false;
		}
		val <<= 4;
		if (c >= '0' && c <= '9') {
			val |= (uint32_t)(c - '0');
		} else if (c >= 'a' && c <= 'f') {
			val |= (uint32_t)(c - 'a' + 10);
		} else {
			val |= (uint32_t)(c - 'A' + 10);
		}
	}
	*out = val;
	return true;
}

static bool json_append_utf8(char** buf, size_t* len, size_t* cap, uint32_t cp) {
	char tmp[4];
	size_t n = 0;
	if (cp <= 0x7F) {
		tmp[0] = (char)cp;
		n = 1;
	} else if (cp <= 0x7FF) {
		tmp[0] = (char)(0xC0 | (cp >> 6));
		tmp[1] = (char)(0x80 | (cp & 0x3F));
		n = 2;
	} else if (cp <= 0xFFFF) {
		tmp[0] = (char)(0xE0 | (cp >> 12));
		tmp[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
		tmp[2] = (char)(0x80 | (cp & 0x3F));
		n = 3;
	} else if (cp <= 0x10FFFF) {
		tmp[0] = (char)(0xF0 | (cp >> 18));
		tmp[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
		tmp[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
		tmp[3] = (char)(0x80 | (cp & 0x3F));
		n = 4;
	} else {
		return false;
	}

	if (*len + n + 1 > *cap) {
		size_t new_cap = (*cap == 0) ? JSON_INITIAL_STR_CAP : (*cap * 2);
		while (new_cap < *len + n + 1) {
			new_cap *= 2;
		}
		char* grown = realloc(*buf, new_cap);
		if (!grown) {
			return false;
		}
		*buf = grown;
		*cap = new_cap;
	}

	memcpy(*buf + *len, tmp, n);
	*len += n;
	(*buf)[*len] = '\0';
	return true;
}

bool json_parse_string(const char** p, char** out) {
	if (!p || !*p || !out || **p != '"') {
		return false;
	}
	(*p)++;

	char* buf = NULL;
	size_t len = 0;
	size_t cap = 0;
	if (!json_append_utf8(&buf, &len, &cap, 0)) {
		return false;
	}
	len = 0;
	buf[0] = '\0';

	while (**p != '\0' && **p != '"') {
		unsigned char c = (unsigned char)**p;
		(*p)++;
		if (c == '\\') {
			char esc = **p;
			if (!esc) {
				free(buf);
				return false;
			}
			(*p)++;
			uint32_t cp = 0;
			switch (esc) {
				case '"':  cp = '"'; break;
				case '\\': cp = '\\'; break;
				case '/':  cp = '/'; break;
				case 'b':  cp = '\b'; break;
				case 'f':  cp = '\f'; break;
				case 'n':  cp = '\n'; break;
				case 'r':  cp = '\r'; break;
				case 't':  cp = '\t'; break;
				case 'u': {
					if (!json_parse_hex4(*p, &cp)) {
						free(buf);
						return false;
					}
					*p += 4;
					if (cp >= 0xD800 && cp <= 0xDBFF && (*p)[0] == '\\' && (*p)[1] == 'u') {
						uint32_t low = 0;
						if (json_parse_hex4(*p + 2, &low) && low >= 0xDC00 && low <= 0xDFFF) {
							cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
							*p += 6;
						}
					}
					break;
				}
				default:
					free(buf);
					return false;
			}
			if (!json_append_utf8(&buf, &len, &cap, cp)) {
				free(buf);
				return false;
			}
		} else {
			if (len + 2 > cap) {
				size_t new_cap = (cap == 0) ? JSON_INITIAL_STR_CAP : (cap * 2);
				char* grown = realloc(buf, new_cap);
				if (!grown) {
					free(buf);
					return false;
				}
				buf = grown;
				cap = new_cap;
			}
			buf[len++] = (char)c;
			buf[len] = '\0';
		}
	}

	if (**p != '"') {
		free(buf);
		return false;
	}
	(*p)++;
	*out = buf;
	return true;
}

static bool json_skip_value(const char** p);

static bool json_skip_string(const char** p) {
	if (**p != '"') {
		return false;
	}
	(*p)++;
	while (**p != '\0' && **p != '"') {
		if (**p == '\\') {
			(*p)++;
			if (**p == '\0') {
				return false;
			}
		}
		(*p)++;
	}
	if (**p != '"') {
		return false;
	}
	(*p)++;
	return true;
}

static bool json_skip_value(const char** p) {
	json_skip_ws(p);
	char c = **p;
	if (c == '"') {
		return json_skip_string(p);
	}
	if (c == '{') {
		(*p)++;
		json_skip_ws(p);
		if (**p == '}') {
			(*p)++;
			return true;
		}
		while (**p != '\0') {
			json_skip_ws(p);
			if (!json_skip_string(p)) {
				return false;
			}
			json_skip_ws(p);
			if (**p != ':') {
				return false;
			}
			(*p)++;
			if (!json_skip_value(p)) {
				return false;
			}
			json_skip_ws(p);
			if (**p == ',') {
				(*p)++;
			} else if (**p == '}') {
				(*p)++;
				return true;
			} else {
				return false;
			}
		}
		return false;
	}
	if (c == '[') {
		(*p)++;
		json_skip_ws(p);
		if (**p == ']') {
			(*p)++;
			return true;
		}
		while (**p != '\0') {
			if (!json_skip_value(p)) {
				return false;
			}
			json_skip_ws(p);
			if (**p == ',') {
				(*p)++;
			} else if (**p == ']') {
				(*p)++;
				return true;
			} else {
				return false;
			}
		}
		return false;
	}
	if (strncmp(*p, "true", 4) == 0) {
		*p += 4;
		return true;
	}
	if (strncmp(*p, "false", 5) == 0) {
		*p += 5;
		return true;
	}
	if (strncmp(*p, "null", 4) == 0) {
		*p += 4;
		return true;
	}
	if (c == '-' || isdigit((unsigned char)c)) {
		char* end = NULL;
		(void)strtod(*p, &end);
		if (end == *p) {
			return false;
		}
		*p = end;
		return true;
	}
	return false;
}

static bool json_parse_item_object(const char** p, JsonItemCallback cb, void* ctx) {
	json_skip_ws(p);
	if (**p != '{') {
		return false;
	}
	(*p)++;
	json_skip_ws(p);
	if (**p == '}') {
		(*p)++;
		return true;
	}

	char* name = NULL;
	long selected = 0;

	while (**p != '\0') {
		json_skip_ws(p);
		char* key = NULL;
		if (!json_parse_string(p, &key)) {
			free(name);
			return false;
		}
		json_skip_ws(p);
		if (**p != ':') {
			free(key);
			free(name);
			return false;
		}
		(*p)++;
		json_skip_ws(p);

		if (strcmp(key, "name") == 0 && **p == '"') {
			free(name);
			name = NULL;
			if (!json_parse_string(p, &name)) {
				free(key);
				return false;
			}
		} else if (strcmp(key, "selected") == 0) {
			if (**p == '-' || isdigit((unsigned char)**p)) {
				char* end = NULL;
				selected = strtol(*p, &end, 10);
				*p = end;
			} else if (strncmp(*p, "true", 4) == 0) {
				*p += 4;
				selected = 1;
			} else if (strncmp(*p, "false", 5) == 0) {
				*p += 5;
				selected = 0;
			} else if (!json_skip_value(p)) {
				free(key);
				free(name);
				return false;
			}
		} else if (!json_skip_value(p)) {
			free(key);
			free(name);
			return false;
		}
		free(key);

		json_skip_ws(p);
		if (**p == ',') {
			(*p)++;
		} else if (**p == '}') {
			(*p)++;
			if (name && *name) {
				cb(name, selected, ctx);
			}
			free(name);
			return true;
		} else {
			free(name);
			return false;
		}
	}

	free(name);
	return false;
}

bool parse_minui_list_json(const char* json_path, const char* item_key,
                           JsonItemCallback cb, void* ctx) {
	if (!json_path || !item_key || !cb) {
		return false;
	}
	FILE* f = fopen(json_path, "rb");
	if (!f) {
		fprintf(stderr, "Error: cannot open JSON file %s: %s\n", json_path, strerror(errno));
		return false;
	}

	if (fseek(f, 0, SEEK_END) != 0) {
		fclose(f);
		return false;
	}
	long fsize = ftell(f);
	if (fsize < 0 || (unsigned long)fsize > JSON_FILE_MAX_BYTES || fseek(f, 0, SEEK_SET) != 0) {
		fclose(f);
		return false;
	}

	char* buf = malloc((size_t)fsize + 1);
	if (!buf) {
		fclose(f);
		return false;
	}
	size_t nread = fread(buf, 1, (size_t)fsize, f);
	fclose(f);
	buf[nread] = '\0';

	const char* p = buf;
	json_skip_ws(&p);
	if (*p != '{') {
		free(buf);
		return false;
	}
	p++;
	json_skip_ws(&p);
	if (*p == '}') {
		free(buf);
		return true;
	}

	bool ok = true;
	while (*p != '\0') {
		json_skip_ws(&p);
		char* key = NULL;
		if (!json_parse_string(&p, &key)) {
			ok = false;
			break;
		}
		json_skip_ws(&p);
		if (*p != ':') {
			free(key);
			ok = false;
			break;
		}
		p++;
		json_skip_ws(&p);

		if (strcmp(key, item_key) == 0 && *p == '[') {
			p++;
			json_skip_ws(&p);
			if (*p != ']') {
				while (*p != '\0') {
					if (!json_parse_item_object(&p, cb, ctx)) {
						ok = false;
						break;
					}
					json_skip_ws(&p);
					if (*p == ',') {
						p++;
					} else if (*p == ']') {
						p++;
						break;
					} else {
						ok = false;
						break;
					}
				}
			} else {
				p++;
			}
		} else if (!json_skip_value(&p)) {
			ok = false;
		}
		free(key);

		if (!ok) {
			break;
		}
		json_skip_ws(&p);
		if (*p == ',') {
			p++;
		} else if (*p == '}') {
			p++;
			break;
		} else {
			ok = false;
			break;
		}
	}

	free(buf);
	return ok;
}
