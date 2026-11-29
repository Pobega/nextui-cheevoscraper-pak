#ifndef RA_CONSOLES_H
#define RA_CONSOLES_H

#include <rc_consoles.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

typedef struct {
	const char* emu_tag;
	int console_id;
} RA_ConsoleMapping;

static const RA_ConsoleMapping ra_console_table[] = {
	{ "32X",       RC_CONSOLE_SEGA_32X },
	{ "3DO",       RC_CONSOLE_3DO },
	{ "A2600",     RC_CONSOLE_ATARI_2600 },
	{ "A5200",     RC_CONSOLE_ATARI_5200 },
	{ "A7800",     RC_CONSOLE_ATARI_7800 },
	{ "ARCADE",    RC_CONSOLE_ARCADE },
	{ "ARMGBA",    RC_CONSOLE_GAMEBOY_ADVANCE },
	{ "BSNES",     RC_CONSOLE_SUPER_NINTENDO },
	{ "C128",      RC_CONSOLE_COMMODORE_64 },
	{ "C64",       RC_CONSOLE_COMMODORE_64 },
	{ "COLECO",    RC_CONSOLE_COLECOVISION },
	{ "CPC",       RC_CONSOLE_AMSTRAD_PC },
	{ "DC",        RC_CONSOLE_DREAMCAST },
	{ "DOS",       RC_CONSOLE_MS_DOS },
	{ "DREAMCAST", RC_CONSOLE_DREAMCAST },
	{ "DS",        RC_CONSOLE_NINTENDO_DS },
	{ "FBN",       RC_CONSOLE_ARCADE },
	{ "FBNEO",     RC_CONSOLE_ARCADE },
	{ "FC",        RC_CONSOLE_NINTENDO },
	{ "FDS",       RC_CONSOLE_FAMICOM_DISK_SYSTEM },
	{ "GB",        RC_CONSOLE_GAMEBOY },
	{ "GBA",       RC_CONSOLE_GAMEBOY_ADVANCE },
	{ "GBC",       RC_CONSOLE_GAMEBOY_COLOR },
	{ "GEN",       RC_CONSOLE_MEGA_DRIVE },
	{ "GENESIS",   RC_CONSOLE_MEGA_DRIVE },
	{ "GG",        RC_CONSOLE_GAME_GEAR },
	{ "GPSP",      RC_CONSOLE_GAMEBOY_ADVANCE },
	{ "INTV",      RC_CONSOLE_INTELLIVISION },
	{ "JAGUAR",    RC_CONSOLE_ATARI_JAGUAR },
	{ "LYNX",      RC_CONSOLE_ATARI_LYNX },
	{ "MAME",      RC_CONSOLE_ARCADE },
	{ "MD",        RC_CONSOLE_MEGA_DRIVE },
	{ "MGBA",      RC_CONSOLE_GAMEBOY_ADVANCE },
	{ "MSX",       RC_CONSOLE_MSX },
	{ "N64",       RC_CONSOLE_NINTENDO_64 },
	{ "NDS",       RC_CONSOLE_NINTENDO_DS },
	{ "NEOCD",     RC_CONSOLE_NEO_GEO_CD },
	{ "NEOGEO",    RC_CONSOLE_ARCADE },
	{ "NES",       RC_CONSOLE_NINTENDO },
	{ "NGCD",      RC_CONSOLE_NEO_GEO_CD },
	{ "NGP",       RC_CONSOLE_NEOGEO_POCKET },
	{ "NGPC",      RC_CONSOLE_NEOGEO_POCKET },
	{ "P8",        RC_CONSOLE_PICO },
	{ "PCE",       RC_CONSOLE_PC_ENGINE },
	{ "PCECD",     RC_CONSOLE_PC_ENGINE_CD },
	{ "PCFX",      RC_CONSOLE_PCFX },
	{ "PICO",      RC_CONSOLE_PICO },
	{ "PICO8",     RC_CONSOLE_PICO },
	{ "PKM",       RC_CONSOLE_POKEMON_MINI },
	{ "PPSSPP",    RC_CONSOLE_PSP },
	{ "PS",        RC_CONSOLE_PLAYSTATION },
	{ "PSP",       RC_CONSOLE_PSP },
	{ "PSX",       RC_CONSOLE_PLAYSTATION },
	{ "PUAE",      RC_CONSOLE_AMIGA },
	{ "SATURN",    RC_CONSOLE_SATURN },
	{ "SEGACD",    RC_CONSOLE_SEGA_CD },
	{ "SFC",       RC_CONSOLE_SUPER_NINTENDO },
	{ "SG1000",    RC_CONSOLE_SG1000 },
	{ "SGB",       RC_CONSOLE_GAMEBOY },
	{ "SGX",       RC_CONSOLE_PC_ENGINE },
	{ "SMD",       RC_CONSOLE_MEGA_DRIVE },
	{ "SMS",       RC_CONSOLE_MASTER_SYSTEM },
	{ "SNES",      RC_CONSOLE_SUPER_NINTENDO },
	{ "SS",        RC_CONSOLE_SATURN },
	{ "SUPA",      RC_CONSOLE_SUPER_NINTENDO },
	{ "VB",        RC_CONSOLE_VIRTUAL_BOY },
	{ "VBA",       RC_CONSOLE_GAMEBOY_ADVANCE },
	{ "VBAM",      RC_CONSOLE_GAMEBOY_ADVANCE },
	{ "VECTREX",   RC_CONSOLE_VECTREX },
	{ "VIC",       RC_CONSOLE_VIC20 },
	{ "WS",        RC_CONSOLE_WONDERSWAN },
	{ "WSC",       RC_CONSOLE_WONDERSWAN },
};

#define RA_CONSOLE_TABLE_SIZE (sizeof(ra_console_table) / sizeof(ra_console_table[0]))

static const char* const ra_excluded_tags[] = {
	"PET",
	"PLUS4",
	"PORTS",
	"PRBOOM",
};

#define RA_EXCLUDED_TAGS_SIZE (sizeof(ra_excluded_tags) / sizeof(ra_excluded_tags[0]))

/* Fallback prefix matches for community emulator Paks with unfamiliar tags. */
static const RA_ConsoleMapping ra_folder_prefix_table[] = {
	{ "Game Boy Advance",            RC_CONSOLE_GAMEBOY_ADVANCE },
	{ "Game Boy Color",              RC_CONSOLE_GAMEBOY_COLOR },
	{ "Game Boy",                    RC_CONSOLE_GAMEBOY },
	{ "Super Nintendo",              RC_CONSOLE_SUPER_NINTENDO },
	{ "Nintendo Entertainment",      RC_CONSOLE_NINTENDO },
	{ "Nintendo 64",                 RC_CONSOLE_NINTENDO_64 },
	{ "Nintendo DS",                 RC_CONSOLE_NINTENDO_DS },
	{ "Sony PlayStation Portable",   RC_CONSOLE_PSP },
	{ "PlayStation Portable",        RC_CONSOLE_PSP },
	{ "Sony PlayStation",            RC_CONSOLE_PLAYSTATION },
	{ "PlayStation",                 RC_CONSOLE_PLAYSTATION },
	{ "PC Engine CD",                RC_CONSOLE_PC_ENGINE_CD },
	{ "TurboGrafx-CD",               RC_CONSOLE_PC_ENGINE_CD },
	{ "PC Engine",                   RC_CONSOLE_PC_ENGINE },
	{ "TurboGrafx-16",               RC_CONSOLE_PC_ENGINE },
	{ "Sega Dreamcast",              RC_CONSOLE_DREAMCAST },
	{ "Sega Saturn",                 RC_CONSOLE_SATURN },
	{ "Sega CD",                     RC_CONSOLE_SEGA_CD },
	{ "Sega Genesis",                RC_CONSOLE_MEGA_DRIVE },
	{ "Sega Mega Drive",             RC_CONSOLE_MEGA_DRIVE },
	{ "Mega Drive",                  RC_CONSOLE_MEGA_DRIVE },
	{ "WonderSwan",                  RC_CONSOLE_WONDERSWAN },
	{ "Neo Geo CD",                  RC_CONSOLE_NEO_GEO_CD },
	{ "Arcade",                      RC_CONSOLE_ARCADE },
};

#define RA_FOLDER_PREFIX_TABLE_SIZE (sizeof(ra_folder_prefix_table) / sizeof(ra_folder_prefix_table[0]))

static inline bool ra_is_excluded_tag(const char* emu_tag) {
	if (!emu_tag || !*emu_tag) {
		return false;
	}
	for (size_t i = 0; i < RA_EXCLUDED_TAGS_SIZE; i++) {
		if (strcasecmp(emu_tag, ra_excluded_tags[i]) == 0) {
			return true;
		}
	}
	return false;
}

static inline int ra_get_console_id(const char* emu_tag) {
	if (!emu_tag || !*emu_tag || ra_is_excluded_tag(emu_tag)) {
		return RC_CONSOLE_UNKNOWN;
	}
	for (size_t i = 0; i < RA_CONSOLE_TABLE_SIZE; i++) {
		if (strcasecmp(emu_tag, ra_console_table[i].emu_tag) == 0) {
			return ra_console_table[i].console_id;
		}
	}
	return RC_CONSOLE_UNKNOWN;
}

static inline const char* ra_get_console_name(int console_id) {
	if (console_id == RC_CONSOLE_UNKNOWN) {
		return "Unknown";
	}
	return rc_console_name(console_id);
}

/**
 * Extract the EMU_TAG from a ROM folder name (e.g. "Super Nintendo (SFC)" -> "SFC").
 * Falls back to the full folder name if no parenthesized tag is present.
 */
static inline void ra_extract_emu_tag(const char* folder_name, char* out, size_t out_size) {
	if (!out || out_size == 0) {
		return;
	}
	out[0] = '\0';
	if (!folder_name || !*folder_name) {
		return;
	}

	const char* lparen = strrchr(folder_name, '(');
	const char* rparen = lparen ? strchr(lparen + 1, ')') : NULL;
	if (lparen && rparen && rparen > lparen + 1) {
		size_t len = (size_t)(rparen - (lparen + 1));
		if (len >= out_size) {
			len = out_size - 1;
		}
		memcpy(out, lparen + 1, len);
		out[len] = '\0';
		return;
	}

	size_t len = strlen(folder_name);
	if (len >= out_size) {
		len = out_size - 1;
	}
	memcpy(out, folder_name, len);
	out[len] = '\0';
}

static inline bool ra_folder_has_prefix_ci(const char* folder_name, const char* prefix) {
	size_t plen = strlen(prefix);
	return strncasecmp(folder_name, prefix, plen) == 0 &&
	       (folder_name[plen] == '\0' || folder_name[plen] == ' ' || folder_name[plen] == '(');
}

/**
 * Resolve a ROM folder name (e.g. "Game Boy Advance (armGBA)") to an rcheevos
 * console ID, using the parenthesized tag first and falling back to well-known
 * console folder prefixes for community emulator Paks.
 */
static inline int ra_get_console_id_for_folder(const char* folder_name) {
	if (!folder_name || !*folder_name) {
		return RC_CONSOLE_UNKNOWN;
	}

	char emu_tag[64];
	ra_extract_emu_tag(folder_name, emu_tag, sizeof(emu_tag));
	if (ra_is_excluded_tag(emu_tag)) {
		return RC_CONSOLE_UNKNOWN;
	}

	int console_id = ra_get_console_id(emu_tag);
	if (console_id == RC_CONSOLE_PC_ENGINE &&
	    (ra_folder_has_prefix_ci(folder_name, "PC Engine CD") ||
	     ra_folder_has_prefix_ci(folder_name, "TurboGrafx-CD"))) {
		return RC_CONSOLE_PC_ENGINE_CD;
	}
	if (console_id == RC_CONSOLE_MEGA_DRIVE &&
	    ra_folder_has_prefix_ci(folder_name, "Sega CD")) {
		return RC_CONSOLE_SEGA_CD;
	}
	if (console_id != RC_CONSOLE_UNKNOWN) {
		return console_id;
	}

	for (size_t i = 0; i < RA_FOLDER_PREFIX_TABLE_SIZE; i++) {
		if (ra_folder_has_prefix_ci(folder_name, ra_folder_prefix_table[i].emu_tag)) {
			return ra_folder_prefix_table[i].console_id;
		}
	}
	return RC_CONSOLE_UNKNOWN;
}

static inline bool ra_is_disc_console(int console_id) {
	switch (console_id) {
		case RC_CONSOLE_SEGA_CD:
		case RC_CONSOLE_PLAYSTATION:
		case RC_CONSOLE_GAMECUBE:
		case RC_CONSOLE_WII:
		case RC_CONSOLE_WII_U:
		case RC_CONSOLE_PLAYSTATION_2:
		case RC_CONSOLE_XBOX:
		case RC_CONSOLE_SATURN:
		case RC_CONSOLE_DREAMCAST:
		case RC_CONSOLE_PSP:
		case RC_CONSOLE_CDI:
		case RC_CONSOLE_3DO:
		case RC_CONSOLE_PCFX:
		case RC_CONSOLE_NEO_GEO_CD:
		case RC_CONSOLE_PC_ENGINE_CD:
		case RC_CONSOLE_ATARI_JAGUAR_CD:
			return true;
		default:
			return false;
	}
}

#endif
