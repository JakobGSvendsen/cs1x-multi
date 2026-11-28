/* SPDX-License-Identifier: GPL-3.0-only */
/* CS-1X's performance layer: the way a 90s performance synth is played from its front panel, on the CS-1 voice.
 *
 * Two layers: the voice's two channels (I and II) are the performance's two layers, every note plays both, MIX
 * balances them. Six knobs work as offsets on the layers' own values (64 = none), the way the knobs of such a
 * panel do: CUTOFF (the low-pass), RESONANCE, ATTACK and RELEASE (the amplifier's and the filter's), and two
 * ASSIGN knobs whose target the performance picks; a seventh, BALANCE, moves the layer mix. LAYERS says which
 * layers the knobs reach.
 *
 * Two scenes: each a snapshot of the seven knobs. SCENE 1 / SCENE 2 recall one; the scene control (a CC, the mod
 * wheel unless set otherwise, or the MORPH knob) moves the knobs from scene 1 to scene 2 in a straight line. SAVE
 * held and a scene button stores the knobs as they are into that scene.
 *
 * Everything here is the main loop's: perf_apply writes the render's copy of the panel (vp) from the panel (patch)
 * and the knobs, a byte at a time and only the bytes that changed. Integers only (docs/RULES.md). */

enum { KN_CUT = 0, KN_RES, KN_ATK, KN_REL, KN_AS1, KN_AS2, KN_BAL, NKN };
enum { ARP_UP = 0, ARP_DOWN, ARP_UPDN, ARP_DNUP, ARP_RANDOM, ARP_ORDER, ARP_CHORD, NARPT };
enum { ARD_4 = 0, ARD_8, ARD_8T, ARD_16, ARD_16T, ARD_32, NARD };

typedef struct {                  /* what a performance adds to a sound: kept with it in a user slot and the settings */
    uint8_t kn[NKN];              /* the knobs now (64 = no offset) */
    uint8_t scene[2][NKN];        /* the two scenes */
    uint8_t as_tgt[2];            /* ASSIGN 1 / 2: what they move (AS_...) */
    uint8_t layers;               /* the layers the knobs reach: 1 = I, 2 = II, 3 = both */
    uint8_t arp_on, arp_type, arp_oct, arp_div, arp_gate, arp_swing, arp_vel, arp_hold, arp_bpm;   /* the arpeggiator:
                                   * on, the pattern, octaves - 1 (0..3), the step (ARD_), the gate (127 = legato), the
                                   * swing, the velocity (0: as played), the hold (latch), the tempo less 40 (40..240 bpm) */
} perf_t;

/* the ASSIGN knobs' targets: an offset on one value of the panel, the layers' or the globals' */
enum { AS_OFF = 0, AS_VIBRATO, AS_LFOVCF, AS_LFOSPD, AS_DECAY, AS_SUSTAIN, AS_DETUNE, AS_PORTA, AS_HPF, AS_PWM,
       AS_FMIDX, AS_NOISE, AS_BRILL, AS_CHORUS, AS_DELAY, AS_DLYFB, AS_REVERB, AS_PHASER, AS_DRIVE, AS_FENV, NAS };
static const char *const N_AS[NAS] = {"OFF", "VIBRATO", "LFO>VCF", "LFO SPD", "DECAY", "SUSTAIN", "DETUNE", "PORTA",
                                      "HPF", "PWM", "FM IDX", "NOISE", "BRILL", "CHORUS", "DELAY", "DLY FB", "REVERB",
                                      "PHASER", "DRIVE", "F.ENV"};
static const char *const N_AS_SHORT[NAS] = {"--", "VIB", "WOW", "LFO", "DEC", "SUS", "DTUN", "PORT", "HPF", "PWM",
                                            "FMIX", "NOIS", "BRIL", "CHOR", "DLY", "D.FB", "REV", "PHAS", "DRIV", "FENV"};
static const char *const N_KN[NKN] = {"CUTOFF", "RESO", "ATTACK", "RELEASE", "ASSIGN1", "ASSIGN2", "BALANCE"};
static const char *const N_ARPT[NARPT] = {"UP", "DOWN", "UP/DN", "DN/UP", "RANDOM", "ORDER", "CHORD"};
static const char *const N_ARD[NARD] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const uint8_t ARD_PULSES[NARD] = {24, 12, 8, 6, 4, 3};      /* MIDI clock pulses (24 a quarter note) a step */
static const char *const N_LAYERS[4] = {"NONE", "I", "II", "I+II"};

static perf_t perfs[NTRKS];       /* each synth track's performance: the main loop's */
static uint8_t morphs[NTRKS];     /* the scene control: 0 = scene 1 .. 127 = scene 2 */
static uint8_t scene_ats[NTRKS];  /* the scene the knobs were last set from: 1, 2, or 0 (turned, or morphed between) */
#define perf perfs[edit_trk]      /* (the edited track's) */
#define morph morphs[edit_trk]
#define scene_at scene_ats[edit_trk]

static const perf_t PERF_INIT = {
    {64, 64, 64, 64, 64, 64, 64},
    {{64, 64, 64, 64, 64, 64, 64}, {96, 76, 64, 72, 64, 64, 64}},   /* scene 2: brighter, a little resonance and tail */
    {AS_VIBRATO, AS_REVERB}, 3,
    0, ARP_UP, 0, ARD_16, 80, 0, 0, 0, 120 - 40,
};
static int perf_valid(const perf_t *p)
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t i;
    for (i = 0; i < sizeof *p; i++)
        if (b[i] > 127u && i != offsetof(perf_t, arp_bpm)) return 0;
    return p->as_tgt[0] < NAS && p->as_tgt[1] < NAS && p->layers >= 1u && p->layers <= 3u && p->arp_on <= 1u
        && p->arp_type < NARPT && p->arp_oct <= 3u && p->arp_div < NARD && p->arp_hold <= 1u && p->arp_bpm <= 200u;
}

static inline uint8_t offs(uint32_t v, int32_t d, uint32_t max)   /* a value moved by an offset, kept in range */
{
    int32_t x = (int32_t)v + d;
    return (uint8_t)(x < 0 ? 0 : x > (int32_t)max ? (int32_t)max : x);
}
/* one ASSIGN knob's offset d (-64 .. +63) on the panel q (a copy of the panel being made into the render's) */
static void assign_apply(patch_t *q, uint32_t tgt, int32_t d, uint32_t layers)
{
    uint32_t ch;
    if (!d) return;
    switch (tgt) {
    case AS_VIBRATO: q->lfo_vco = offs(q->lfo_vco, d, 127); return;
    case AS_LFOVCF: q->lfo_vcf = offs(q->lfo_vcf, d, 127); return;
    case AS_LFOSPD: q->lfo_spd = offs(q->lfo_spd, d, 127); return;
    case AS_DETUNE: q->detune = offs(q->detune, d / 2, 127); return;   /* (half: the detune is fine-grained) */
    case AS_PORTA: q->porta = offs(q->porta, d, 127); return;
    case AS_BRILL: q->brill = offs(q->brill, d, 127); return;
    case AS_CHORUS: if (!q->cho_mode && d > 0) q->cho_mode = CHO_CHORUS; q->cho_depth = offs(q->cho_depth, d, 127); return;
    case AS_DELAY: q->dly_mix = offs(q->dly_mix, d, 127); return;
    case AS_DLYFB: q->dly_fb = offs(q->dly_fb, d, 127); return;
    case AS_REVERB: q->rv_mix = offs(q->rv_mix, d, 127); return;
    case AS_PHASER: q->ph_mix = offs(q->ph_mix, d, 127); return;
    case AS_DRIVE: q->drive = offs(q->drive, d, 127); return;
    default: break;
    }
    for (ch = 0; ch < NCH; ch++) {                    /* the layers' own values */
        chan_patch_t *c = &q->ch[ch];
        if (!(layers >> ch & 1u)) continue;
        switch (tgt) {
        case AS_DECAY: c->v_d = offs(c->v_d, d, 127); c->f_d = offs(c->f_d, d, 127); break;
        case AS_SUSTAIN: c->v_s = offs(c->v_s, d, 127); break;
        case AS_HPF: c->hp_cut = offs(c->hp_cut, d, 127); break;
        case AS_PWM: c->pwm = offs(c->pwm, d, 127); break;   /* (on an FM layer: its index, as FM IDX) */
        case AS_FMIDX: if (c->wave == W_FM) c->pwm = offs(c->pwm, d, 127); break;
        case AS_NOISE: c->noise = offs(c->noise, d, 127); break;
        case AS_FENV: c->f_al = offs(c->f_al, d, 127); break;   /* the filter envelope's attack level: its amount */
        default: break;
        }
    }
}
/* the render's panel: the panel with the knobs on it. Only the bytes that differ are written (the render may be
 * reading them now: each byte is then the old value or the new one) */
static void perf_apply_k(uint32_t k)
{
    patch_t q = patches[k];
    const perf_t *pf = &perfs[k];
    uint8_t *dst = (uint8_t *)&vpt[k];
    const uint8_t *src = (const uint8_t *)&q;
    uint32_t ch, i, lay = pf->layers;
    int32_t cut = (int32_t)pf->kn[KN_CUT] - 64, res = (int32_t)pf->kn[KN_RES] - 64;
    int32_t atk = (int32_t)pf->kn[KN_ATK] - 64, rel = (int32_t)pf->kn[KN_REL] - 64;
    for (ch = 0; ch < NCH; ch++) {
        chan_patch_t *c = &q.ch[ch];
        if (!(lay >> ch & 1u)) continue;
        c->lp_cut = offs(c->lp_cut, cut, 127);         /* 15/16 semitone a step: +-60 semitones */
        c->lp_res = offs(c->lp_res, res, 127);
        c->v_a = offs(c->v_a, atk, 127); c->f_a = offs(c->f_a, atk, 127);
        c->v_r = offs(c->v_r, rel, 127); c->f_r = offs(c->f_r, rel, 127);
    }
    assign_apply(&q, pf->as_tgt[0], (int32_t)pf->kn[KN_AS1] - 64, lay);
    assign_apply(&q, pf->as_tgt[1], (int32_t)pf->kn[KN_AS2] - 64, lay);
    q.mix = offs(q.mix, (int32_t)pf->kn[KN_BAL] - 64, 127);
    for (i = 0; i < sizeof q; i++)
        if (dst[i] != src[i]) dst[i] = src[i];
}
static void perf_apply(void) { uint32_t k; for (k = 0; k < NTRKS; k++) perf_apply_k(k); }

/* the scene control: track k's knobs on the straight line from scene 1 (0) to scene 2 (127) */
static void scene_morph_k(uint32_t k, uint32_t m)
{
    uint32_t i;
    perf_t *pf = &perfs[k];
    morphs[k] = (uint8_t)(m > 127u ? 127u : m);
    for (i = 0; i < NKN; i++) {
        int32_t a = pf->scene[0][i], b = pf->scene[1][i];
        pf->kn[i] = (uint8_t)(a + ((b - a) * (int32_t)morphs[k] + (b > a ? 63 : -63)) / 127);
    }
    scene_ats[k] = morphs[k] == 0u ? 1u : morphs[k] == 127u ? 2u : 0u;
}
static void scene_morph(uint32_t m) { scene_morph_k(edit_trk, m); }
static void scene_recall(uint32_t s) { scene_morph(s ? 127u : 0u); }
static void scene_store(uint32_t s)
{
    uint32_t k;
    for (k = 0; k < NKN; k++) perf.scene[s & 1u][k] = perf.kn[k];
    scene_at = (uint8_t)(1u + (s & 1u));
    morph = s ? 127u : 0u;
}
