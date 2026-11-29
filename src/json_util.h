#ifndef JSON_UTIL_H
#define JSON_UTIL_H

#include <stdbool.h>

typedef void (*JsonItemCallback)(const char* name, long selected_idx, void* ctx);

/**
 * Parse a JSON string literal starting at *p (which must point to '"').
 * Advances *p past the closing quote and sets *out to a heap-allocated UTF-8
 * string (caller frees). Preserves raw UTF-8 bytes and decodes \uXXXX escapes.
 */
bool json_parse_string(const char** p, char** out);

/**
 * Parse a checklist JSON file of the form {"<item_key>": [{"name": "...", "selected": ...}, ...]}
 * and invoke cb for each non-empty item.
 */
bool parse_minui_list_json(const char* json_path, const char* item_key,
                           JsonItemCallback cb, void* ctx);

#endif
