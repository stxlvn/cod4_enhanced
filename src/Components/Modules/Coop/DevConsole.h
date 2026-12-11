#pragma once
// The developer console (DevConsole.c, in C: MW2 Enhanced's) and the game's side of it (CoopConsole.cpp).
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	DVAR_TYPE_BOOL = 0,
	DVAR_TYPE_FLOAT = 1,
	DVAR_TYPE_FLOAT_2 = 2,
	DVAR_TYPE_FLOAT_3 = 3,
	DVAR_TYPE_FLOAT_4 = 4,
	DVAR_TYPE_INT = 5,
	DVAR_TYPE_ENUM = 6,
	DVAR_TYPE_STRING = 7,
	DVAR_TYPE_COLOR = 8,
	DVAR_TYPE_FLOAT_3_COLOR = 9, // (none in this engine)
} dvar_type_t;

typedef union {
	uint8_t enabled;
	int32_t integer;
	float value;
	float vector[4];
	const char* string;
	uint8_t color[4];
} dvar_value_t;

// this engine's dvar_s (Structs.hpp)
typedef struct dvar_t {
	const char* name;        // 0x00
	const char* description; // 0x04
	uint16_t flags;          // 0x08
	uint8_t type;            // 0x0A
	uint8_t modified;        // 0x0B
	dvar_value_t current;    // 0x0C
	dvar_value_t latched;    // 0x1C
	dvar_value_t reset;      // 0x2C
	uint8_t domain[8];       // 0x3C: numbers: the least and the greatest; an enum: the count and the names
	void* domain_func;       // 0x44
	struct dvar_t* hash_next; // 0x48
} dvar_t;

struct IDirect3DDevice9;

// ---- DevConsole.c
void console_install(void);
void console_ready(void);                 // the main thread, once the game's dvars are there
void console_banner(void);
void console_print(const char* text);     // whole lines, any thread
int console_window_message(HWND h, UINT msg, WPARAM w, LPARAM l, LRESULT* result); // 1 = taken
int console_open_now(void);
void console_set_open(int open);
void console_present(struct IDirect3DDevice9* dev); // before the frame is presented
int console_drawing(void);                // now, in console_present
void console_device_gone(void);           // before the device's Reset
int console_mod_messages_wanted(void);
void console_sv_cheats_command(const char* arg, const char* extra);
void console_dvar_verify_command(void);
void console_type_line(const char* text);                  // QA
int console_read_output(char* out, int size, int count);   // QA

// ---- CoopConsole.cpp
void log_printf(const char* fmt, ...);
const char* ctexts_get(const char* name, int russian); // UTF-8
int game_is_russian(void);
void game_cbuf_addtext(const char* text);
dvar_t* game_find_dvar(const char* name);
const char* game_dvar_string(const char* name, char* buf, int size);
void game_dvar_value_text(const dvar_t* d, const dvar_value_t* v, char* buf, int size);
void game_for_each_dvar(int (*fn)(dvar_t* dvar, void* ctx), void* ctx);
void game_for_each_command(int (*fn)(const char* name, void* ctx), void* ctx);
int game_command_exists(const char* name);
int game_cmd_argc(void);
const char* game_cmd_argv(int index);
enum { GAME_CHEATS_SET, GAME_CHEATS_REJECTED, GAME_CHEATS_HOST_ONLY };
int game_set_cheats(int on);
int game_coop_session(void);
void game_set_paused(int paused);
int game_console_allowed(void);           // the game's own option "Enable console"
void game_console_opened(int open);
int game_exclusive_full_screen(void);

#ifdef __cplusplus
}
#endif
