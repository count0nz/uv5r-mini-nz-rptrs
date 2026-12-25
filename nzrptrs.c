/* NZ RPTRS for Open-UV5R-Mini, adapted from OK FREQS by @michalsiman (UV-5R-Mini-Apps).
 * Auckland/South Auckland repeaters, National System, calling/simplex. MENU tunes VFO with shift+tone,
 * or saves to memory. Selected row plays live; PTT transmits there (licence required). EXIT back. */
#include "app/userapp.h"
#include "app/keys.h"
#include "radio/radio.h"
#include "ui/screen_main.h"
#include "ui/screen_menu.h"

#define APP_VERSION "1.0"
#define APP_AUTHOR  "Luna for Phillip"
#define APP_SYSTEM  "1.0.23"
#define APP_WARN    "Tuning does not make transmitting legal. Amateur bands need a licence."

enum { F_NARROW = 1, F_RX = 2, F_1W = 4, F_5W = 8, F_TSQL = 16 };
/* narrow FM; listen only; the most a shared channel allows; the repeater sends the tone too, so it is the receive
 * tone as well */

typedef struct {
	uint32_t f;                             /* receive, 10 Hz */
	int16_t  off;                           /* transmit - receive, kHz; 0 simplex */
	uint16_t tone;                          /* CTCSS on transmit, 0.1 Hz; 0 none */
	uint8_t  fl;
	char     name[20];                      /* the row: 19 characters fit beside the corner */
} Ent_t;


/* NZ data checked 25 Dec 2026 against vhf.nz amateur repeater list (data updated 18 Jan 2025).
 * Auckland/South Auckland focus. Most NZ repeaters need no CTCSS; tone shown where listed. */
static const Ent_t AKL2[] = {
	{ 14577500u, -600, 0, 0, "AKL 5775 MUSICK" },
	{ 14662500u, -600, 0, 0, "AKL 6625 KLONDYKE" },
	{ 14670000u, -600, 0, 0, "AKL 670 IRLP" },
	{ 14690000u, -600, 0, 0, "AKL 690 BOMBAY" },
	{ 14705000u, 600, 0, 0, "MEREMERE 705" },
	{ 14695000u, -600, 0, 0, "WAIKATO 695" },
};
static const Ent_t AKL70[] = {
	{ 43850000u, -5000, 0, 0, "AKL 850 NTH HEAD" },
	{ 43857500u, -5000, 0, 0, "AKL 8575 MEADOWBK" },
	{ 43860000u, -5000, 0, 0, "HUNUA 860" },
	{ 43880000u, -5000, 0, 0, "MEREMERE 880" },
	{ 43947500u, -5000, 0, 0, "WAIHEKE 9475" },
	{ 43977500u, -5000, 0, 0, "ARDMORE 9775" },
	{ 43987500u, -5000, 0, 0, "AKL NAT SYS 9875" },
};
static const Ent_t NAT[] = {
	{ 43987500u, -5000, 0, 0, "AKL NATIONAL" },
	{ 43992500u, -5000, 0, 0, "WHANGAREI NAT" },
	{ 43997500u, -5000, 0, 0, "HAMILTON NAT" },
	{ 43485000u, 5000, 0, 0, "KAIMAI NAT" },
	{ 43997500u, -5000, 0, 0, "WHARITE NAT" },
	{ 43987500u, -5000, 1230, 0, "CHRISTCHURCH NAT" },
	{ 43992500u, -5000, 0, 0, "DUNEDIN NAT" },
};
static const Ent_t CALL[] = {
	{ 14650000u, 0, 0, 0, "2M CALL 146.500" },
	{ 14652500u, 0, 0, 0, "2M SIMPLEX 146.525" },
	{ 14655000u, 0, 0, 0, "2M SIMPLEX 146.550" },
	{ 14457500u, 0, 0, 0, "2M SSB CALL" },
	{ 14480000u, 0, 0, 0, "APRS 144.800" },
	{ 14580000u, 0, 0, F_RX, "ISS VOICE DOWN" },
	{ 43780000u, 0, 0, F_RX, "ISS RPTR DOWN" },
	{ 43350000u, 0, 0, 0, "70CM CALL 433.500" },
};

typedef struct {
	const char  *name;
	const char  *title;                     /* the group's own screen: short, the corner beside it */
	const Ent_t *list;                      /* 0: made by gen() */
	uint8_t      n;
	const char  *note;                      /* under a group's name in the group list */
} Group_t;

#define COUNT(a) ((uint8_t)(sizeof (a) / sizeof (a)[0]))

static const Group_t GROUPS[] = {
	{ "AUCKLAND 2M",   "AKL 2M",   AKL2,  COUNT(AKL2),  "LICENCE TO TX" },
	{ "AUCKLAND 70CM", "AKL 70CM", AKL70, COUNT(AKL70), "LICENCE TO TX" },
	{ "NATIONAL SYS",  "NATIONAL", NAT,   COUNT(NAT),   "70CM LINKED" },
	{ "CALL + SIMPLEX","CALLING",  CALL,  COUNT(CALL),  "LICENCE TO TX" },
	{ "ABOUT",         "INFO",     0,     0,            "NZ RPTRS V1" },
};
#define NG ((int)COUNT(GROUPS))
#define G_INFO 4                            /* no rows: a text about the app */

static int8_t  s_g;                         /* the open group, -1 the group list */
static uint8_t s_sel, s_top, s_gsel, s_gtop;
static int8_t  s_typed;                     /* the first of two digits, or -1 */
static bool    s_full;                      /* the rows changed: draw them all */
static Ent_t   s_gen;                       /* PMR446 rows are made here */
static char    s_rows[UI_MENU_ROWS][20], s_value[16], s_note[22];
static Vfo_t   s_saved;                     /* the side as it was before the app tuned it */
static bool    s_own;                       /* the side is on the selected row: s_saved holds what goes back */
static bool    s_ask;                       /* MENU on a row: memory or VFO? */
static uint8_t s_ask_sel;                   /* 0 memory, 1 VFO */
static int16_t s_free;                      /* the first empty memory, 0-based, or -1 */
static char    s_msg[22];                   /* a line under the frequency for a moment, or "" */
static uint32_t s_msg_until;

static char *put(char *o, const char *s)
{
	while (*s)
		*o++ = *s++;
	*o = 0;
	return o;
}

/* "PMR 1" ... "PMR 16": 446.00625 MHz + 12.5 kHz a channel. The only group made here (G_PMR). */
static const Ent_t *gen(int g, int i)
{
	char *o;

	(void)g;
	s_gen.f = 44600625u + (uint32_t)i * 1250u;
	s_gen.fl = F_NARROW | F_RX;               /* PMR446: 0.5 W and a fixed antenna */
	o = put(s_gen.name, "PMR ");
	s_gen.off = 0;
	s_gen.tone = 0;
	PutInt(o, i + 1);
	return &s_gen;
}

static const Ent_t *ent(int g, int i)
{
	return GROUPS[g].list ? &GROUPS[g].list[i] : gen(g, i);
}

/* "-600K  T88.5", "-600K  T77.0 RX+TX", "-7.6M", "NFM MAX 5 W", "LISTEN ONLY" */
static void note_of(char *b, const Ent_t *e)
{
	char *o = b;

	*o = 0;
	if (e->fl & F_RX) {
		put(o, "LISTEN ONLY");
		return;
	}
	if (e->fl & (F_1W | F_5W)) {
		put(o, e->fl & F_1W ? "NFM MAX 1 W" : "NFM MAX 5 W");
		return;
	}
	if (e->off) {
		int k = e->off < 0 ? -e->off : e->off;
		*o++ = e->off < 0 ? '-' : '+';
		if (k % 1000) {
			if (k >= 1000) {
				o = PutInt(o, k / 1000);
				*o++ = '.';
				o = PutInt(o, k % 1000 / 100);
				*o++ = 'M';
			} else {
				o = PutInt(o, k);
				*o++ = 'K';
			}
		} else {
			o = PutInt(o, k / 1000);
			*o++ = 'M';
		}
		*o = 0;
	} else
		o = put(o, e->fl & F_NARROW ? "NFM" : "FM");
	if (e->tone) {
		o = put(o, "  T");
		o = PutInt(o, e->tone / 10);
		*o++ = '.';
		o = PutInt(o, e->tone % 10);
		*o = 0;
		if (e->fl & F_TSQL)
			put(o, " RX+TX");            /* "-600K  T77.0 RX+TX" */
	}
}

/* the memory's name, 12 characters at most: the row's text cut at a space ("OK0BAB", "VHF1 172.650", "PRG ATIS") */
static void name_of(char *b, const Ent_t *e)
{
	int n = 0, cut = 0;

	while (n < 12 && e->name[n]) {
		if (e->name[n] == ' ')
			cut = n;
		n++;
	}
	if (e->name[n] && e->name[n] != ' ' && cut)
		n = cut;
	memcpy(b, e->name, (size_t)n);
	b[n] = 0;
}

/* The lowest empty memory, 0-based, or -1. CHANNEL_Next reads one slot a step, so this reads the filled ones at the
 * start and one more. */
static int16_t free_slot(void)
{
	int n = -1, x;

	if (!gAppsFlashOk)
		return -1;
	for (;;) {
		x = CHANNEL_Next(n, +1);
		if (x < 0)
			return 0;
		if (x != n + 1)
			return n + 1 < (int)CHANNEL_COUNT ? (int16_t)(n + 1) : -1;
		n = x;
	}
}

static void say(const char *s)
{
	put(s_msg, s);
	s_msg_until = gAppsUptimeMs + 2000u;
}

/* the row into memory s_free: receive only for a listen-only row, low power on a 1 W channel, in the scan */
static void save_row(const Ent_t *e)
{
	const MemoryFeature_t *mem = (const MemoryFeature_t *)SYS_Feature(SYS_FEATURE_MEMORY, MEMORY_FEATURE_REV);
	Channel_t c;
	char *o;

	if (s_free < 0) {
		say(gAppsFlashOk ? "MEMORY FULL" : "NO MEMORY");
		return;
	}
	if (!mem || mem->size < offsetof(MemoryFeature_t, save) + sizeof mem->save) {
		say("CANNOT SAVE");
		return;
	}
	memset(&c, 0, sizeof c);
	c.rx = e->f;
	c.tx = e->fl & F_RX ? 0 : e->off ? (uint32_t)((int32_t)e->f + (int32_t)e->off * 100) : e->f;
	c.tx_tone = e->off ? e->tone : 0;
	c.rx_tone = e->fl & F_TSQL ? e->tone : 0;
	c.low_power = (e->fl & F_1W) != 0;
	c.narrow = (e->fl & F_NARROW) != 0;
	c.scan = true;
	name_of(c.name, e);
	if (!mem->save((uint16_t)s_free, &c)) {
		say("SAVE FAILED");
		return;
	}
	o = put(s_msg, "SAVED TO ");
	*o++ = (char)('0' + (s_free + 1) / 100);
	*o++ = (char)('0' + (s_free + 1) / 10 % 10);
	*o++ = (char)('0' + (s_free + 1) % 10);
	*o = 0;
	s_msg_until = gAppsUptimeMs + 2000u;
}

static void corner(char *c, int sel, int n)
{
	char *p = c;

	if (s_typed >= 0) {
		p = PutInt(p, s_typed);
		put(p, "_");
		return;
	}
	p = PutInt(p, sel + 1);
	*p++ = '/';
	PutInt(p, n);
}

static void draw(bool full)
{
	UiMenu_t m;
	int n, sel, top;

	full = full || s_full;
	s_full = false;
	memset(&m, 0, sizeof m);
	m.cursor = -1;
	if (s_ask) {
		const Ent_t *e = ent(s_g, s_sel);
		char *o;
		m.title = "SAVE";
		if (s_free >= 0) {
			o = put(s_rows[0], "TO MEMORY ");
			*o++ = (char)('0' + (s_free + 1) / 100);
			*o++ = (char)('0' + (s_free + 1) / 10 % 10);
			*o++ = (char)('0' + (s_free + 1) % 10);
			*o = 0;
		} else
			put(s_rows[0], gAppsFlashOk ? "MEMORY FULL" : "NO MEMORY");
		m.name[0] = s_rows[0];
		m.name[1] = "TUNE VFO";
		m.num[0] = 1;
		m.num[1] = 2;
		UI_FormatFreq(s_value, e->f);
		name_of(s_note, e);
		m.value = s_value;
		m.note = s_note;
		m.count = 2;
		m.sel = s_ask_sel;
		UI_MenuDraw(&m, full);
		return;
	}
	if (s_g == G_INFO) {
		if (!full)
			return;
		Clear("ABOUT", APP_VERSION);
		Print(0, "NZ RPTRS " APP_VERSION, COLOR_TEXT);
		Print(1, "NZ REPEATERS", COLOR_DIM);
		Print(3, "DATA: VHF.NZ LIST", COLOR_TEXT);
		Print(4, "CHECKED 25 DEC 2026", COLOR_TEXT);
		Print(5, "MENU TUNES VFO +", COLOR_TEXT);
		Print(6, "SHIFT + TONE", COLOR_ACCENT);
		Print(7, "LICENCE NEEDED", COLOR_ACCENT);
		Print(8, "TO TRANSMIT", COLOR_ACCENT);
		Print(9, "EXIT  BACK", COLOR_DIM);
		return;
	}
	if (s_g < 0) {
		n = NG;
		sel = s_gsel;
		top = s_gtop;
		m.title = "NZ RPTRS";
		for (int r = 0; r < UI_MENU_ROWS && top + r < n; r++) {
			m.name[r] = GROUPS[top + r].name;
			m.num[r] = (uint8_t)(top + r + 1);   /* the digit that opens it */
		}
		if (sel == G_INFO)
			put(s_value, APP_VERSION);
		else
			PutInt(s_value, GROUPS[sel].n);
		m.value = s_value;
		m.note = GROUPS[sel].note;
	} else {
		const Ent_t *e;
		n = GROUPS[s_g].n;
		sel = s_sel;
		top = s_top;
		m.title = GROUPS[s_g].title;
		for (int r = 0; r < UI_MENU_ROWS && top + r < n; r++) {
			e = ent(s_g, top + r);
			memcpy(s_rows[r], e->name, sizeof s_rows[r]);
			m.name[r] = s_rows[r];
		}
		e = ent(s_g, sel);
		UI_FormatFreq(s_value, e->f);
		if (s_msg[0])
			put(s_note, s_msg);
		else
			note_of(s_note, e);
		m.value = s_value;
		m.note = s_note;
	}
	m.count = (uint8_t)n;
	m.sel = (uint8_t)sel;
	m.top = (uint8_t)top;
	m.corner_warn = s_typed >= 0;
	corner(m.corner, sel, n);
	UI_MenuDraw(&m, full);
}

/* the selection to row i of n, the top following it */
static void go(uint8_t *sel, uint8_t *top, int i)
{
	uint8_t t = *top;

	*sel = (uint8_t)i;
	if (i < t)
		t = (uint8_t)i;
	if (i >= t + UI_MENU_ROWS)
		t = (uint8_t)(i - UI_MENU_ROWS + 1);
	if (t != *top)
		s_full = true;
	*top = t;
}

/* The selected side on row e while the app is open, as NEAR RPTRS does it: heard at once, and PTT transmits there
 * (ptt_stays), a repeater with its shift and tone. Nothing is saved meanwhile (APP_HoldSaves); release() puts the
 * side back. A listen-only row is rx_only, so PTT is refused there. */
static void apply(const Ent_t *e)
{
	uint8_t vol = gVfo.volume;

	if (!s_own) {
		APP_OwnSide();                      /* off the other side, if dual watch was there */
		s_saved = gVfo;
		APP_HoldSaves(true);
		s_own = true;
	}
	gVfo = s_saved;
	gVfo.volume = vol;
	gVfo.freq = e->f;
	gVfo.tx_freq = e->off ? (uint32_t)((int32_t)e->f + (int32_t)e->off * 100) : 0;
	gVfo.rx_only = (e->fl & F_RX) != 0;
	gVfo.mod = MOD_AUTO;
	gVfo.narrow = (e->fl & F_NARROW) != 0;
	gVfo.rx_tone = e->fl & F_TSQL ? e->tone : 0;   /* else hear everything on the output */
	gVfo.tx_tone = e->off ? e->tone : 0;
	gVfo.wfm = false;
	gVfo.ptt_id = 0;
	RADIO_Apply();
}

static void release(void)
{
	uint8_t vol;

	if (!s_own)
		return;
	if (RADIO_State() == RADIO_TX)
		RADIO_EndTx();
	vol = gVfo.volume;
	gVfo = s_saved;
	gVfo.volume = vol;
	RADIO_Apply();
	APP_HoldSaves(false);
	s_own = false;
}

static bool busy(void) { return s_own; }    /* dual watch waits while the side is on a row */

static AppsResult_t tune(const Ent_t *e)
{
	if (!e->off) {
		gVfo.mod = MOD_AUTO;                /* AM in the air band, FM elsewhere */
		gVfo.narrow = (e->fl & F_NARROW) != 0;
		gVfo.rx_tone = gVfo.tx_tone = 0;
		gAppsTune = e->f;
		return APPS_TUNE;
	}
	if (!APP_TuneFreq(e->f))
		return APPS_STAY;
	gVfo.tx_freq = (uint32_t)((int32_t)e->f + (int32_t)e->off * 100);
	gVfo.rx_only = false;
	gVfo.mod = MOD_AUTO;
	gVfo.narrow = (e->fl & F_NARROW) != 0;
	gVfo.rx_tone = e->fl & F_TSQL ? e->tone : 0;   /* else hear everything on the output */
	gVfo.tx_tone = e->tone;
	RADIO_Apply();
	return APPS_EXIT;
}

static void enter(void)
{
	s_g = -1;
	s_typed = -1;
	s_own = false;
	s_ask = false;
	s_msg[0] = 0;
}

static void leave(void) { release(); }

static void open_group(int g)
{
	s_gsel = (uint8_t)g;
	s_g = (int8_t)g;
	s_sel = s_top = 0;
	s_full = true;
	if (g != G_INFO)
		apply(ent(g, 0));
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);
	int n = s_g < 0 ? NG : GROUPS[s_g].n;
	uint8_t *sel = s_g < 0 ? &s_gsel : &s_sel, *top = s_g < 0 ? &s_gtop : &s_top;
	uint8_t was = *sel;

	if (RADIO_State() == RADIO_TX)          /* the row stays where it transmits */
		return APPS_STAY;
	if (s_ask) {                            /* MENU on a row: 1 memory, 2 VFO */
		int d2 = KEY_Digit(k);
		if (k == KEY_ACT_UP || k == KEY_ACT_DOWN)
			s_ask_sel ^= 1u;
		else if (k == KEY_ACT_EXIT)
			s_ask = false;
		else if (k == KEY_ACT_MENU || d2 == 1 || d2 == 2) {
			if (d2 > 0)
				s_ask_sel = (uint8_t)(d2 - 1);
			s_ask = false;
			if (s_ask_sel) {
				release();                  /* tune() starts from the side as it was */
				return tune(ent(s_g, s_sel));
			}
			save_row(ent(s_g, s_sel));
		} else
			return APPS_STAY;
		s_full = true;
		draw(false);
		return APPS_STAY;
	}
	s_msg[0] = 0;
	if (s_g == G_INFO) {                     /* the text: only EXIT */
		if (k != KEY_ACT_EXIT)
			return APPS_STAY;
		s_g = -1;
		s_full = true;
		draw(false);
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT) {
		if (s_typed >= 0)
			s_typed = -1;
		else if (s_g >= 0) {
			release();
			s_g = -1;
			s_full = true;
		} else
			return APPS_EXIT;
	} else if (d >= 0) {
		if (s_g < 0) {                      /* one digit opens a group */
			if (d >= 1 && d <= NG)
				open_group(d - 1);
		} else if (s_typed < 0 && n >= 10)
			s_typed = (int8_t)d;
		else {
			int i = (s_typed < 0 ? 0 : s_typed * 10) + d;
			s_typed = -1;
			if (i >= 1 && i <= n)
				go(sel, top, i - 1);
		}
	} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		s_typed = -1;
		go(sel, top, k == KEY_ACT_UP ? (*sel ? *sel - 1 : n - 1) : (*sel + 1 < n ? *sel + 1 : 0));
	} else if (k == KEY_ACT_MENU) {
		s_typed = -1;
		if (s_g >= 0) {                     /* ask: into a memory, or the VFO */
			s_ask = true;
			s_ask_sel = 0;
			s_free = free_slot();
			s_full = true;
			draw(false);
			return APPS_STAY;
		}
		open_group(s_gsel);
	} else
		return APPS_STAY;
	if (s_g >= 0 && sel == &s_sel && *sel != was)
		apply(ent(s_g, *sel));
	draw(false);
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if (s_msg[0] && (int32_t)(gAppsUptimeMs - s_msg_until) >= 0) {
		s_msg[0] = 0;
		draw(false);
	}
	if (full)
		draw(true);
	return APPS_STAY;
}

USER_APP_FULL("NZ RPTRS", enter, key, tick, leave, false, true,
	"UP/DN  VYBER\nMENU  OTEVRIT/ULOZIT\nPTT  VYSILAT ZDE\n1-7  SKUPINA\n0-9  RADEK SKUPINY\nEXIT  BACK\n"
	"ROW PLAYS LIVE\nREPEATER SHIFT\nAND TONE SET", busy);
