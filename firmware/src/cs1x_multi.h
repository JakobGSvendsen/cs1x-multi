/* SPDX-License-Identifier: GPL-3.0-only */
/* Trancequilizer: the song. Four tracks (DRUMS, and BASS ARP PAD: CS-1X performances, cs1_voice.h), one chord lane
 * they all follow, sections that play in a row (INTRO, BUILD, DROP, BREAK, ..), patterns picked rather than written.
 *
 *   the chord lane  a section has a chord a bar: a degree of the song's key and scale (minor: i ii III iv v VI VII);
 *                   BASS, ARP and PAD play its notes
 *   DRUMS           synthesized: KICK, SNARE, CLAP, closed and open HAT; a pattern a section (FULL, INTRO, BUILD: the
 *                   snare roll that thickens to the drop, ...); the kick ducks the synths (DUCK, the trance pump)
 *   BASS            a pattern (OFFBEAT, ROLLING, GALLOP, OCTAVES, ...) on the chord's root
 *   ARP             a pattern over the chord's notes and the octave above (UP, 1-5-8, GALLOP, BROKEN, 3 OVER 4, ..)
 *   PAD             the chord, held a bar or gated in a 16-step pattern (the trance gate)
 *   a section       its length (4 or 8 bars), its chords, which tracks play, its drum pattern, and its scene: 1, 2,
 *                   or BUILD (each track's MORPH from scene 1 to scene 2 over the section: the filters open)
 *
 * The sequencer runs in the audio interrupt (seq_block, a block at a time; a drum hit to the sample). The keys and
 * MIDI queue their notes (nq_*) for it: one writer of the voices. The song is saved in its own flash sector. */

#ifndef RING_PUBLISH
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#endif
#define NSECT 8u
#define NBARS 8u
enum { DL_KICK = 0, DL_SNARE, DL_CLAP, DL_CH, DL_OH, NDL };
enum { SC_1 = 0, SC_2, SC_BUILD };
typedef struct {
    uint8_t bars;                 /* 1..8 */
    uint8_t scene;                /* SC_1, SC_2, SC_BUILD */
    uint8_t mute;                 /* bit t: track t silent (0 DRUMS 1 BASS 2 ARP 3 PAD) */
    uint8_t drums;                /* its drum pattern */
    uint8_t chord[NBARS];         /* a degree a bar, 0..6 */
} sect_t;
typedef struct {
    uint8_t magic, ver;
    uint8_t bpm;                  /* less 40: 40..240 */
    uint8_t root, scale;          /* the key: C = 0 .. B = 11; 0 minor, 1 major, 2 phrygian, 3 harmonic minor */
    uint8_t nsect;                /* sections in the song, 1..NSECT */
    uint8_t bass_pat, arp_pat, pad_gate;   /* the patterns */
    uint8_t bass_oct, arp_oct, pad_oct;    /* octaves (2 = as written) */
    uint8_t duck;                 /* the kick's pump on the synths, 0..127 */
    uint8_t kick_decay, swing;
    uint8_t level[4];             /* DRUMS BASS ARP PAD */
    uint8_t sound[NTRKS];         /* the performance each track loaded (its number on HOME) */
    uint8_t spare[5];
    sect_t sect[NSECT];
} song_t;
#define SONG_MAGIC 0x7Au
#define SONG_VER 1u
static song_t song;
static uint8_t edit_sect;         /* the section the SECTION and CHORDS pages show (follows the playing one) */

/* ---- patterns: 16 steps */
typedef struct { const char *name; uint16_t lane[NDL]; } dpat_t;   /* bit s: step s */
#define S16(a) ((uint16_t)(a))
static const dpat_t DRUM_PATS[] = {
    {"FULL",   {0x1111, 0x0000, 0x1010, 0xAAAA, 0x4444}},   /* four on the floor, the clap on 2 and 4, open hats off the beat */
    {"INTRO",  {0x1111, 0x0000, 0x0000, 0x4444, 0x0000}},
    {"BUILD",  {0x1111, 0x1010, 0x0000, 0x4444, 0x0000}},   /* (the snare thickens bar by bar: seq) */
    {"DRIVE",  {0x1111, 0x0000, 0x1010, 0xFFFF, 0x4444}},
    {"BROKEN", {0x0911, 0x1010, 0x0000, 0x6666, 0x0000}},
    {"KICK",   {0x1111, 0x0000, 0x0000, 0x0000, 0x0000}},
    {"HATS",   {0x0000, 0x0000, 0x0000, 0xAAAA, 0x4444}},
    {"NONE",   {0, 0, 0, 0, 0}},
};
#define NDPAT (sizeof DRUM_PATS / sizeof DRUM_PATS[0])
#define DP_BUILD 2u
/* BASS: a step's note: 0 rest, 1 root, 2 the octave, 3 the fifth, 4 the root held (a tie: no new note) */
typedef struct { const char *name; uint8_t s[16]; } npat_t;
static const npat_t BASS_PATS[] = {
    {"OFFBEAT",  {0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0}},
    {"ROLLING",  {0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1}},
    {"GALLOP",   {0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1}},
    {"OCTAVES",  {1, 0, 2, 0, 1, 0, 2, 0, 1, 0, 2, 0, 1, 0, 2, 0}},
    {"PUMP 8TH", {0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 1, 0, 1, 0, 1, 0}},
    {"ROOT-5TH", {1, 0, 1, 3, 0, 1, 0, 3, 1, 0, 1, 3, 0, 1, 2, 3}},
    {"LONG",     {1, 4, 4, 4, 4, 4, 4, 4, 1, 4, 4, 4, 4, 4, 4, 4}},
};
#define NBPAT (sizeof BASS_PATS / sizeof BASS_PATS[0])
/* ARP: a step's note: 0 rest, 1..3 the chord's notes, 4..6 the same an octave up, 7 two octaves up the root; +8 an
 * accent */
#define AC 8
static const npat_t ARP_PATS[] = {
    {"UP 16",     {1, 2, 3, 4, 5, 6, 5, 4, 1, 2, 3, 4, 5, 6, 5, 4}},
    {"1-5-8",     {1 + AC, 3, 4, 3, 1, 3, 4, 3, 1 + AC, 3, 4, 3, 1, 3, 4, 3}},
    {"GALLOP",    {1 + AC, 0, 4, 4, 2, 0, 5, 5, 3 + AC, 0, 6, 6, 2, 0, 5, 5}},
    {"BROKEN",    {1 + AC, 4, 2, 5, 3, 6, 2, 5, 1 + AC, 4, 2, 5, 3, 6, 5, 4}},
    {"3 OVER 4",  {1 + AC, 2, 3, 1, 2, 3, 1, 2, 3 + AC, 1, 2, 3, 1, 2, 3, 1}},
    {"OCT JUMP",  {1 + AC, 4, 1, 4, 2, 5, 2, 5, 3 + AC, 6, 3, 6, 2, 5, 2, 5}},
    {"DOWN 16",   {7, 6, 5, 4, 3, 2, 1, 2, 7, 6, 5, 4, 3, 2, 1, 2}},
    {"PLUCK 8TH", {1 + AC, 0, 4, 0, 3, 0, 5, 0, 1 + AC, 0, 4, 0, 6, 0, 5, 0}},
};
#define NAPAT (sizeof ARP_PATS / sizeof ARP_PATS[0])
typedef struct { const char *name; uint16_t m; } gpat_t;
static const gpat_t GATE_PATS[] = {
    {"HOLD", 0},                  /* the chord held the bar */
    {"16THS", 0xFFFF},
    {"8THS", 0x5555},
    {"TRANCE 1", 0xDB6D},         /* x x . x x . x x . x x . x x . x */
    {"TRANCE 2", 0xB6DB},
    {"OFFBEAT", 0x4444},
    {"STUTTER", 0xF3CF},
};
#define NGPAT (sizeof GATE_PATS / sizeof GATE_PATS[0])

/* ---- the key: a degree's chord, its notes */
static const uint8_t SCALES[4][7] = {{0, 2, 3, 5, 7, 8, 10}, {0, 2, 4, 5, 7, 9, 11},   /* MIN, MAJ */
                                     {0, 1, 3, 5, 7, 8, 10}, {0, 2, 3, 5, 7, 8, 11}};   /* PHRYG (psytrance's), HARM (harmonic minor) */
static const char *const N_NOTE[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static int32_t deg_note(uint32_t deg, uint32_t i)       /* the i-th note (0 root, 1 third, 2 fifth) of degree deg's
                                                          * triad, in semitones above the key's root */
{
    const uint8_t *sc = SCALES[song.scale & 3u];
    uint32_t d = deg % 7u + 2u * i;
    return (int32_t)sc[d % 7u] + 12 * (int32_t)(d / 7u);
}
static void chord_name(uint32_t deg, char *b)           /* "Am", "F", "G" */
{
    int32_t r = (int32_t)song.root + deg_note(deg, 0), third = deg_note(deg, 1) - deg_note(deg, 0);
    int32_t fifth = deg_note(deg, 2) - deg_note(deg, 0);
    const char *n = N_NOTE[r % 12];
    uint32_t i = 0;
    while (*n) b[i++] = *n++;
    if (third == 3) b[i++] = 'm';
    if (fifth == 6) { b[i++] = 'd'; b[i++] = 'i'; b[i++] = 'm'; }
    b[i] = 0;
}

/* ---- the demo song: dark progressive psytrance. 140 BPM in F# phrygian (i, bII, bVI, bvii): a rolling bass from the
 * start, an acid line galloping over it, a dark pad; INTRO, BUILD, DROP, BREAK, BUILD, DROP */
static void song_demo(void)
{
    static const sect_t S[6] = {
        {8, SC_1, 0x0C, 1, {0, 0, 0, 1, 0, 0, 0, 1}},     /* INTRO: kick, hats, the rolling bass */
        {8, SC_BUILD, 0x08, DP_BUILD, {0, 0, 0, 1, 0, 0, 5, 6}},   /* BUILD: the acid comes in, the snare roll, the filters open */
        {8, SC_2, 0x00, 3, {0, 0, 0, 1, 0, 0, 5, 1}},     /* DROP: everything, the hats driving */
        {8, SC_1, 0x03, 7, {0, 5, 6, 0, 0, 5, 1, 0}},     /* BREAK: the pad and the acid alone */
        {4, SC_BUILD, 0x02, DP_BUILD, {0, 0, 1, 1, 0, 0, 0, 0}},
        {8, SC_2, 0x00, 0, {0, 0, 0, 1, 0, 0, 5, 6}},     /* DROP 2 */
    };
    uint32_t i;
    for (i = 0; i < sizeof song; i++) ((uint8_t *)&song)[i] = 0;
    song.magic = SONG_MAGIC; song.ver = SONG_VER;
    song.bpm = 140 - 40; song.root = 6; song.scale = 2;   /* F# phrygian */
    song.nsect = 6;
    song.bass_pat = 1; song.arp_pat = 2; song.pad_gate = 0;   /* ROLLING, GALLOP, HOLD */
    song.bass_oct = 2; song.arp_oct = 1; song.pad_oct = 1;
    song.duck = 104; song.kick_decay = 52; song.swing = 0; song.spare[0] = 1;
    song.level[0] = 116; song.level[1] = 108; song.level[2] = 84; song.level[3] = 78;
    for (i = 0; i < 6u; i++) song.sect[i] = S[i];
    for (; i < NSECT; i++) song.sect[i] = S[2];
}
static int song_valid(const song_t *s)
{
    uint32_t i, b;
    if (s->magic != SONG_MAGIC || s->ver != SONG_VER || s->bpm > 200u || s->root > 11u || s->scale > 3u ||
        !s->nsect || s->nsect > NSECT || s->bass_pat >= NBPAT || s->arp_pat >= NAPAT || s->pad_gate >= NGPAT ||
        s->bass_oct > 4u || s->arp_oct > 4u || s->pad_oct > 4u || s->duck > 127u || s->kick_decay > 127u || s->swing > 127u)
        return 0;
    for (i = 0; i < 4u; i++) if (s->level[i] > 127u) return 0;
    for (i = 0; i < NSECT; i++) {
        const sect_t *c = &s->sect[i];
        if (!c->bars || c->bars > NBARS || c->scene > SC_BUILD || c->mute > 15u || c->drums >= NDPAT) return 0;
        for (b = 0; b < NBARS; b++) if (c->chord[b] > 6u) return 0;
    }
    return 1;
}

/* ---- the notes the keys and MIDI play (the main loop's), for the interrupt: a ring, one writer each side */
typedef struct { uint8_t trk, note, vel, on; } nq_t;
#define NQ 64u
static nq_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static void nq_put(uint32_t trk, uint32_t note, uint32_t vel, uint32_t on)
{
    uint32_t w = nq_w;
    if (w - nq_r >= NQ) return;                            /* (full: the note is lost, never a voice in two hands) */
    nq[w % NQ].trk = (uint8_t)trk; nq[w % NQ].note = (uint8_t)note; nq[w % NQ].vel = (uint8_t)vel; nq[w % NQ].on = (uint8_t)on;
    RING_PUBLISH();
    nq_w = w + 1u;
}
static uint8_t live_trk = 1u + TR_PAD;                    /* the track the keys play (the selected one: 0 DRUMS) */
static void voice_on(uint32_t note, uint32_t vel) { nq_put(live_trk, note, vel, 1); }   /* (the main loop's notes) */
static void voice_off(uint32_t note) { nq_put(0xFFu, note, 0, 0); }   /* (every track: the key may have
                                                                        * started it on a track since deselected) */
static void drum_hit(uint32_t lane, uint32_t vel, uint32_t at);

/* ---- the transport and the position (the interrupt's; the main loop reads them) */
static volatile uint8_t seq_play_req;                    /* the main loop's: 1 start, 2 stop */
static volatile uint8_t seq_playing, seq_sect, seq_bar, seq_step;
static volatile uint32_t seq_step_q8;                     /* the main loop's: a 16th in frames, << 8 (the tempo) */
static uint32_t seq_acc_q8;                               /* frames << 8 into the step */
typedef struct { uint8_t note[4], n; int32_t left; } soff_t;   /* notes to end, frames from now */
static soff_t seq_off[NTRKS];
static uint8_t pad_on[4], pad_n;                          /* the chord the pad holds */

static void seq_end(uint32_t k)                           /* track k's sequenced notes end now */
{
    uint32_t i;
    for (i = 0; i < seq_off[k].n; i++) voice_off_t(k, seq_off[k].note[i]);
    seq_off[k].n = 0;
}
static void seq_note(uint32_t k, uint32_t note, uint32_t vel, int32_t len)   /* a note of track k, len frames */
{
    soff_t *o = &seq_off[k];
    if (note > 127u) return;
    voice_on_t(k, note, vel);
    if (o->n < 4u) o->note[o->n++] = (uint8_t)note;
    o->left = len;
}
static void seq_fire(uint32_t at)                         /* a step: the drums at frame `at`, the notes at the block */
{
    const sect_t *c = &song.sect[seq_sect % NSECT];
    uint32_t s = seq_step, bar = seq_bar, deg = c->chord[bar % NBARS], m = c->mute, l;
    int32_t step = (int32_t)(seq_step_q8 >> 8), key = (int32_t)song.root;
    if (!(m & 1u)) {                                      /* DRUMS */
        const dpat_t *d = &DRUM_PATS[c->drums % NDPAT];
        for (l = 0; l < NDL; l++) {
            uint32_t on = d->lane[l] >> s & 1u;
            if (c->drums == DP_BUILD && l == DL_SNARE) {  /* the build's snare: 4ths, then 8ths, 16ths over the section */
                uint32_t q = (uint32_t)c->bars, prog = bar * 4u / (q ? q : 1u);
                on = prog == 0u ? (s & 3u) == 0u : prog == 1u ? (s & 1u) == 0u : 1u;
            }
            if (on) drum_hit(l, l == DL_KICK || (s & 3u) == 0u ? 120u : 90u, at);
        }
    }
    if (!(m & 2u)) {                                      /* BASS: the chord's root, two octaves down */
        uint32_t b = BASS_PATS[song.bass_pat % NBPAT].s[s];
        if (b && b != 4u) {
            int32_t n = 12 * (int32_t)song.bass_oct + 12 + key + deg_note(deg, 0) + (b == 2u ? 12 : b == 3u ? deg_note(deg, 2) - deg_note(deg, 0) : 0);
            seq_end(TR_BASS);
            seq_note(TR_BASS, (uint32_t)n, s & 3u ? 96u : 118u, step * 3 / 4);
        } else if (b == 4u)
            seq_off[TR_BASS].left += step;                /* (held on) */
    }
    if (!(m & 4u)) {                                      /* ARP: the chord's notes over an octave and a half */
        uint32_t a = ARP_PATS[song.arp_pat % NAPAT].s[s], idx = a & 7u;
        if (idx) {
            int32_t n = 12 * (int32_t)song.arp_oct + 36 + key + (idx == 7u ? 24 + deg_note(deg, 0) :
                        deg_note(deg, (idx - 1u) % 3u) + (idx > 3u ? 12 : 0));
            seq_end(TR_ARP);
            seq_note(TR_ARP, (uint32_t)n, a & AC ? 120u : 92u, step * 2 / 3);
        }
    }
    if (!(m & 8u)) {                                      /* PAD: the chord, held or gated */
        uint16_t g = GATE_PATS[song.pad_gate % NGPAT].m;
        if ((!g && s == 0u) || (g >> s & 1u)) {
            uint32_t i;
            seq_end(TR_PAD);
            for (i = 0; i < 3u; i++) {                    /* the triad, its notes from the key's root up (an octave span) */
                int32_t n = 12 * (int32_t)song.pad_oct + 24 + key + deg_note(deg, i);
                if (n > 12 * (int32_t)song.pad_oct + 24 + 16) n -= 12;   /* (kept close: a voicing, not a ladder) */
                seq_note(TR_PAD, (uint32_t)n, 100u, g ? step * 5 / 8 : step * 16 - 64);
                pad_on[i] = (uint8_t)n;
            }
            pad_n = 3;
        }
    }
}
static void seq_advance(void)                             /* the next step, bar, section */
{
    if (++seq_step < 16u) return;
    seq_step = 0;
    if (++seq_bar < song.sect[seq_sect % NSECT].bars) return;
    seq_bar = 0;
    seq_sect = (uint8_t)((seq_sect + 1u) % (song.nsect ? song.nsect : 1u));
}
static void seq_block(void)
{
    uint32_t r, k, done = 0;
    while ((r = nq_r) != nq_w) {                          /* the keys' and MIDI's notes */
        const nq_t *e = &nq[r % NQ];
        if (e->trk == 0u) {                               /* DRUMS: the keys are its lanes: C kick, D snare, E clap, F closed */
            static const uint8_t DMAP[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 4, 4, 4};   /* hat, G and up open hat */
            if (e->on) drum_hit(DMAP[e->note % 12u], e->vel, 0);
        }
        else if (e->on) voice_on_t(e->trk - 1u, e->note, e->vel);
        else if (e->trk == 0xFEu) { voices_off_t(TR_BASS); voices_off_t(TR_ARP); voices_off_t(TR_PAD); }
        else if (e->trk == 0xFFu) { voice_off_t(TR_BASS, e->note); voice_off_t(TR_ARP, e->note); voice_off_t(TR_PAD, e->note); }
        else voice_off_t(e->trk - 1u, e->note);
        nq_r = r + 1u;
    }
    if (seq_play_req) {
        if (seq_play_req == 1u) { seq_playing = 1; seq_sect = 0; seq_bar = 0; seq_step = 0; seq_acc_q8 = 0; }
        else { seq_playing = 0; for (k = 0; k < NTRKS; k++) { seq_end(k); voices_off_t(k); } }
        seq_play_req = 0;
        if (seq_playing) { seq_fire(0); done = 1; }
    }
    for (k = 0; k < NTRKS; k++)                           /* the notes' ends */
        if (seq_off[k].n && (seq_off[k].left -= (int32_t)HALF_FRAMES) <= 0) seq_end(k);
    if (!seq_playing) return;
    seq_acc_q8 += HALF_FRAMES << 8;
    while (seq_step_q8 && seq_acc_q8 >= seq_step_q8) {   /* the steps due in this block, each at its frame */
        uint32_t at;
        seq_acc_q8 -= seq_step_q8;
        at = HALF_FRAMES - 1u - ((seq_acc_q8 >> 8) < HALF_FRAMES ? (seq_acc_q8 >> 8) : HALF_FRAMES - 1u);
        seq_advance();
        seq_fire(at);
    }
    (void)done;
}

/* ---- the drums: a voice a lane, synthesized (no samples), and the duck */
typedef struct {
    int32_t amp;                  /* the level, 1 << 30 full, falling */
    uint32_t ph, inc;             /* the tone (KICK, SNARE) */
    int32_t pe;                   /* the kick's pitch envelope, 1 << 30 */
    int32_t hp, lp;               /* filter states (the noise) */
    int32_t start;                /* frames into this block before it starts (-1: none pending) */
    int32_t vel;                  /* Q15 */
    uint32_t t;                   /* frames since it started (the clap's bursts) */
} dvoice_t;
static dvoice_t dv[NDL];
static uint32_t dnoise = 0xA5A5F00Du;
static int32_t duck_env;          /* Q15: how far the synths are down */
static uint8_t duck_mark[NTICK];  /* a kick starts in this tick */
static void drum_hit(uint32_t lane, uint32_t vel, uint32_t at)
{
    dvoice_t *d = &dv[lane % NDL];
    d->start = (int32_t)(at < HALF_FRAMES ? at : HALF_FRAMES - 1u);
    d->vel = (int32_t)(vel > 127u ? 127u : vel) * 258;
    if (lane == DL_CH) dv[DL_OH].amp >>= 4;               /* the closed hat chokes the open one */
}
/* decay rates: amp -= (amp >> 16) * k a frame: tau = 65536 / k frames */
static void drums_render(int32_t *d, int32_t *duck)
{
    uint32_t i, l;
    int32_t kdec = 3 + (int32_t)(127u - song.kick_decay) / 16;   /* the kick: ~0.2 .. 0.5 s */
    int32_t dk = (int32_t)song.duck * 200;                          /* the duck: down at the kick (up to -12 dB), back in ~150 ms */
    int32_t lvl = (int32_t)song.level[0] * 258;
    for (i = 0; i < HALF_FRAMES; i++) d[i] = 0;
    for (l = 0; l < NDL; l++) {
        dvoice_t *v = &dv[l];
        if (v->start >= 0) {                              /* a hit at its frame: from there to the block's end */
            uint32_t s0 = (uint32_t)v->start;
            v->start = -1;
            v->amp = 1 << 30; v->t = 0; v->ph = 0; v->pe = 1 << 30;
            v->inc = l == DL_SNARE ? 16357000u : 0u;     /* the snare's tone: ~170 Hz */
            if (l == DL_KICK)
                duck_mark[s0 / CTL] = 1;                  /* (the duck starts at that tick) */
            for (i = s0; i < HALF_FRAMES; i++) {
                int32_t x = 0, a, n;
                if (!v->amp) break;
                n = (int32_t)(noise32(&dnoise) >> 17) - 16384;
                switch (l) {
                case DL_KICK: {                           /* a sine from ~240 Hz falling to 45, the click at its start */
                    uint32_t inc = 4382720u + (uint32_t)((v->pe >> 15) * 594);
                    x = sine_i(v->ph);
                    v->ph += inc;
                    v->pe -= (v->pe >> 16) * 70;
                    if (v->t < 90u) x += n >> 2;
                    v->amp -= (v->amp >> 16) * kdec;
                    break;
                }
                case DL_SNARE:                            /* a short tone and a longer noise, high-passed */
                    v->hp += (n - v->hp) >> 3;
                    x = (sine_i(v->ph) >> 2) * (v->t < 2500u) + ((n - v->hp) * 3 >> 1);
                    v->ph += v->inc;
                    v->amp -= (v->amp >> 16) * 30;
                    break;
                case DL_CLAP: {                           /* three quick bursts, then the tail, band-passed */
                    int32_t bp;
                    v->lp += (n - v->lp) >> 1;
                    v->hp += (v->lp - v->hp) >> 4;
                    bp = (v->lp - v->hp) * 2;
                    x = v->t < 1300u && (v->t % 440u) > 330u ? 0 : bp;
                    v->amp -= (v->amp >> 16) * (v->t < 1300u ? 8 : 40);
                    break;
                }
                default:                                  /* the hats: noise above ~7 kHz */
                    v->hp += (n - v->hp) >> 1;
                    x = (n - v->hp) * 2;
                    v->amp -= (v->amp >> 16) * (l == DL_CH ? 160 : 22);
                    break;
                }
                if (v->amp < (1 << 14)) v->amp = 0;
                a = mulq15(v->amp >> 15, v->vel);
                d[i] += mulq15(clamp(x, -32767, 32767), a) >> (l == DL_CH || l == DL_OH ? 3 : 0);
                v->t++;
            }
            continue;
        }
        for (i = 0; i < HALF_FRAMES && v->amp; i++) {     /* sounding on from the block before */
            int32_t x = 0, a, n = (int32_t)(noise32(&dnoise) >> 17) - 16384;
            switch (l) {
            case DL_KICK: {
                uint32_t inc = 4382720u + (uint32_t)((v->pe >> 15) * 594);
                x = sine_i(v->ph); v->ph += inc; v->pe -= (v->pe >> 16) * 70;
                if (v->t < 90u) x += n >> 2;
                v->amp -= (v->amp >> 16) * kdec;
                break;
            }
            case DL_SNARE:
                v->hp += (n - v->hp) >> 3;
                x = (sine_i(v->ph) >> 2) * (v->t < 2500u) + ((n - v->hp) * 3 >> 1);
                v->ph += v->inc;
                v->amp -= (v->amp >> 16) * 30;
                break;
            case DL_CLAP: {
                int32_t bp;
                v->lp += (n - v->lp) >> 1; v->hp += (v->lp - v->hp) >> 4; bp = (v->lp - v->hp) * 2;
                x = v->t < 1300u && (v->t % 440u) > 330u ? 0 : bp;
                v->amp -= (v->amp >> 16) * (v->t < 1300u ? 8 : 40);
                break;
            }
            default:
                v->hp += (n - v->hp) >> 1; x = (n - v->hp) * 2;
                v->amp -= (v->amp >> 16) * (l == DL_CH ? 160 : 22);
                break;
            }
            if (v->amp < (1 << 14)) v->amp = 0;
            a = mulq15(v->amp >> 15, v->vel);
            d[i] += mulq15(clamp(x, -32767, 32767), a) >> (l == DL_CH || l == DL_OH ? 3 : 0);
            v->t++;
        }
    }
    for (i = 0; i < HALF_FRAMES; i++) d[i] = mulq15(d[i], lvl) >> 1;   /* (the bus: the kick near -12 dBFS) */
    for (i = 0; i < NTICK; i++) {                         /* the duck: pushed down where the kick marked, back up after */
        if (duck_mark[i]) { duck_mark[i] = 0; duck_env = dk; }
        else duck_env -= (duck_env * 5) >> 10;
        if (duck_env < 0) duck_env = 0;
        duck[i] = 32767 - duck_env;
    }
}
