/* MPK mini IV DoggedUp: application state shared between the logic (app.c) and the screen (ui.c). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "theory.h"
#include "arp.h"
#include "inputs.h"
#include "looper.h"

typedef struct {
    char     pop_title[20], pop_value[24], pop_tag[8];
    uint32_t pop_until;
    bool     menu_open;
    uint8_t  menu_sel;
    bool     arp_page;          /* SHIFT + ARP: the knobs follow the printed arp labels */
    char     chord_name[16];    /* last pad chord */
    uint32_t chord_until;
    uint8_t  last_note;
    uint32_t note_until;
    uint8_t  track;             /* current track 0..15 */
    bool     shift, bank_b;
    bool     arp_sync;          /* arp restarts on every bar */
    uint8_t  chord_fn;          /* function of the last pad chord, for its colour */
    bool     rec_armed;         /* RECORD while stopped: the first note starts loop + recording */
    bool     loop_resume;       /* MIDI Stop paused the loop: the next Start resumes it */
    bool     gen_hold, gen_used;   /* (+) is held / something was set while holding it (then no generate) */
    uint32_t gen_since;
    uint16_t evolve;            /* tracks that evolve, one bit each */
    uint8_t  pattern;           /* 0..15 */
    int8_t   pattern_q;         /* queued pattern: switches at the loop end; -1 = none */
    uint8_t  page;              /* PAGE_SETUP (page_sel = the chosen track) */
    uint8_t  page_sel;
    bool     unsaved;           /* the current pattern has changes its saved copy doesn't (a working copy exists) */
    bool     pattern_view;      /* SHIFT + PATTERN key held: all 16 tracks on the screen */
    uint8_t  pop_kind;          /* POP_TEXT, POP_KNOB (pop_knob: which of the 8), POP_FX (pop_fx, full screen), POP_TRACK */
    int8_t   pop_knob;          /* 0..7: the knob just turned (its spot on the panel); -1 = none */
    uint8_t  pop_fx;            /* FXV_*: the effect drawn by a POP_FX */
    uint8_t  wheel_fx;          /* FXV_*: what the mod wheel plays (FXV_MOD = plain CC 1) */
    bool     wheel_pick;        /* SHIFT + mod wheel: picking the wheel's effect */
    uint8_t  wheel_pos;         /* the wheel, 0..127 */
    int8_t   last_knob;         /* the knob last turned on the generator / arp / edit page, -1 = none */
    bool     edit_page;         /* SHIFT + EDIT key: settings over every track of the pattern */
    uint8_t  strings;           /* the wheel as a pick (wheel on Strum): strings of the chord fretted, 0 = no pad */
    uint32_t pluck_ms[6];       /* when each string was last plucked (g_ms), low string first */
    uint8_t  notify_kind;       /* a notification: something happened (NOTIFY_*), over the screen until notify_until */
    char     notify_title[20], notify_detail[32];
    uint32_t notify_until, notify_since;
} ui_state_t;
enum { NOTIFY_DONE = 0, NOTIFY_CLEARED, NOTIFY_SAVED, NOTIFY_LOADED, NOTIFY_COPIED, NOTIFY_UNDO, NOTIFY_REDO, NOTIFY_NEW, NOTIFY_PROBLEM };
enum { POP_TEXT = 0, POP_KNOB, POP_FX, POP_TRACK };
/* the effects the screen draws, in the wheel picker's order (bottom of the wheel first) */
enum { FXV_MOD = 0, FXV_STRUM, FXV_OCTAVER, FXV_ECHO, FXV_RATCHET, FXV_GATE, FXV_DRIFT, FXV_SHIFT, FXV_HARMONY,
       FXV_STUTTER, FXV_SPEED, FXV_BLOOM, FXV_OFF, FXV_COUNT };   /* FXV_OFF: the wheel sends nothing */
enum { PAGE_NONE = 0, PAGE_SETUP };

extern ui_state_t U;
extern theory_cfg_t T;
extern arp_t ARP;
extern looper_t LOOP;
enum { LOOP_LEN_COUNT = 6 };
extern const uint16_t LOOP_LENS[LOOP_LEN_COUNT];
extern const char *const LOOP_LEN_NAMES[LOOP_LEN_COUNT];
int  gen_page_item(int k, const char **name, char *value, int vlen, bool brief);   /* knob k while (+) is held */
int  edit_page_item(int k, const char **name, char *value, int vlen, bool brief);  /* knob k on the edit page */
#define NO_PACK 0xFF
extern uint8_t g_scale, g_pack;
int  sound_count(void);
bool sound_is_style(int s);
const char *sound_name(int s);
uint8_t pad_colour_fn(int pad);   /* 0 tonic, 1 subdominant, 2 dominant (chord root relative to the key) */

void app_init(void);
void app_event(const input_ev_t *e);
void app_midi_in(const uint8_t pkt[4]);
void app_poll(void);
bool app_pad_held(void);
bool app_track_has_notes(int t);

int  menu_count(void);
void menu_item(int i, const char **name, char *value, int vlen);
int  arp_page_item(int k, const char **name, char *value, int vlen, bool brief);   /* knob k on the arp page; brief: a
                                                                        short form for a box that is not being turned */
uint32_t app_mem_used(void);
uint32_t app_mem_capacity(void);
bool app_saving(void);               /* a pattern is being written */
bool app_unsaved(void);              /* the current pattern differs from its saved copy */
uint16_t app_pattern_mask(void);     /* the patterns that hold notes */
uint8_t app_stutter(void);           /* 0 off, 1..4 = 1/4 .. 1/32 */

void ui_draw(void);
void app_wheel_swap(void);                  /* the wheel's own setting of its effect into S and back (for the screen) */
void ui_splash(const char *line, bool problem);
