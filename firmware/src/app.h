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
} ui_state_t;

extern ui_state_t U;
extern theory_cfg_t T;
extern arp_t ARP;
extern looper_t LOOP;
enum { LOOP_LEN_COUNT = 6 };
extern const uint16_t LOOP_LENS[LOOP_LEN_COUNT];
extern const char *const LOOP_LEN_NAMES[LOOP_LEN_COUNT];
int  gen_page_item(int k, const char **name, char *value, int vlen);   /* knob k while (+) is held */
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
int  arp_page_item(int k, const char **name, char *value, int vlen);   /* knob k on the arp page */

void ui_draw(void);
