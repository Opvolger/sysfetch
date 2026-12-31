// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * SYSFETCH: a logo with information about this computer next to it, for DOS on x86 and on RISC-V.
 * This file is the same for both. sysf_rv.h and sysf_x86.h ask the hardware and DOS; what they cannot find out
 * they leave out, so that nothing on the screen is a guess.
 */
#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* colours of VGA text: foreground + background * 16 */
enum { GREY = 7, DARK = 8, GREEN = 10, CYAN = 11, RED = 12, YELLOW = 14, WHITE = 15 };

#define SCREEN 79			/* the last column stays empty: a character there starts a new line */
#define LEFT 27				/* the logo */
#define KEY 9
#define WIDTH (SCREEN - LEFT - KEY)
#define MAX_LINES 24

static char keys[MAX_LINES][KEY], values[MAX_LINES][WIDTH + 1];
static int lines;

static void add(const char *key, const char *fmt, ...);

/* a number of KB as text */
static const char *size_text(char *s, uint32_t kb)
{
	if (kb < 10240)
		sprintf(s, "%lu KB", (unsigned long)kb);
	else if (kb < 10240ul * 1024)
		sprintf(s, "%lu MB", (unsigned long)((kb + 512) / 1024));
	else
		sprintf(s, "%lu.%lu GB", (unsigned long)(kb / 1048576), (unsigned long)(kb % 1048576 * 10 / 1048576));
	return s;
}

/* What sysf_rv.h and sysf_x86.h have. Text goes to a buffer of 128 bytes; they return 0 if it is not known */
static void hardware(void);			/* adds the lines about the board and the CPU */
static void memory(void);			/* and the memory */
static int on_screen(void);			/* or is the output redirected? */
static void put(int colour, const char *s);
static unsigned dos_version(int *oem);		/* major * 256 + minor */
static int freedos_release(char *s);
static int current_drive(void);			/* 0 = A: */
static int disk_size(int drive, uint32_t *total, uint32_t *available);	/* in KB */
static uint32_t uptime(void);			/* seconds */
static int text_mode(int *columns, int *rows);	/* number of the mode */
static int video_card(char *s);
static int network(char *s);

#ifdef __riscv
#include "sysf_rv.h"
#else
#include "sysf_x86.h"
#endif

/* A line. What does not fit goes on in the next one (at "_" in the ISA, or a space), at most 3 lines */
static void add(const char *key, const char *fmt, ...)
{
	static char text[640];
	char *p = text, *end;
	int i, n, part;
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(text, sizeof(text), fmt, ap);
	va_end(ap);
	text[sizeof(text) - 1] = 0;
	for (i = 0; text[i]; i++)
		if ((unsigned char)text[i] < ' ')
			text[i] = ' ';
	end = text + i;
	while (end > text && end[-1] == ' ')
		*--end = 0;
	for (part = 0; part < 3 && lines < MAX_LINES; part++) {
		n = strlen(p);
		if (n > WIDTH) {
			for (n = WIDTH; n > WIDTH / 2 && p[n] != '_' && p[n] != ' '; n--)
				;
			if (n == WIDTH / 2)
				n = WIDTH;
		}
		sprintf(keys[lines], "%.*s", KEY - 1, part ? "" : key);
		if (part == 2 && p[n] && n > WIDTH - 4)		/* room for the dots */
			for (n = WIDTH - 4; n > WIDTH / 2 && p[n] != '_' && p[n] != ' '; n--)
				;
		sprintf(values[lines], "%.*s", n, p);
		p += n;
		while (*p == ' ')
			p++;
		if (*p && part == 2)
			strcat(values[lines], " ...");
		lines++;
		if (!*p)
			break;
	}
}

/* The character ~ and a digit choose the next colour */
static const char *const logo[] = {
	"~7 .---------------------.",
	"~7 | ~8.-----------------.~7 |",
	"~7 | ~8|~7 C:\\>_           ~8|~7 |",
	"~7 | ~8|                 |~7 |",
	"~7 | ~8|~2 ###  ~3 ###  ~1 ### ~8|~7 |",
	"~7 | ~8|~2 #  # ~3#   # ~1#    ~8|~7 |",
	"~7 | ~8|~2 #  # ~3#   # ~1 ##  ~8|~7 |",
	"~7 | ~8|~2 #  # ~3#   # ~1   # ~8|~7 |",
	"~7 | ~8|~2 ###  ~3 ###  ~1###  ~8|~7 |",
	"~7 | ~8|                 |~7 |",
	"~7 | ~8'-----------------'~7 |",
	"~7 |  ~9" MACHINE "~7    ~2o~7  [=] |",
	"~7 '---------------------'",
	"~7      ___|_____|___",
	"~7 .---------------------.",
	"~7 | [][][][][][][]  [][]|",
	"~7 | [][][======][]  [][]|",
	"~7 '---------------------'",
};
#define LOGO_LINES ((int)(sizeof(logo) / sizeof(*logo)))

static void logo_line(const char *s)
{
	static const char colours[] = { 0, RED, GREEN, CYAN, 0, 0, 0, GREY, DARK, WHITE };
	int colour = GREY, n, column = 0;
	char part[LEFT + 1];

	while (*s) {
		if (*s == '~') {
			colour = colours[s[1] - '0'];
			s += 2;
		}
		for (n = 0; *s && *s != '~'; )
			part[n++] = *s++;
		part[n] = 0;
		column += n;
		put(colour, part);
	}
	sprintf(part, "%*s", LEFT - column, "");
	put(GREY, part);
}

static void dos_lines(void)
{
	static char s[128], a[16], b[16];
	int oem, drive, mode, columns, rows;
	unsigned v = dos_version(&oem);
	uint32_t total, available, t;
	const char *shell = getenv("COMSPEC");

	add("DOS", "%s%u.%02u", oem == 0xfd ? "FreeDOS, compatible with DOS " : oem == 0xff ? "MS-DOS " :
	    oem == 0 ? "PC DOS " : "version ", v >> 8, v & 255);
	if (oem == 0xfd && freedos_release(s)) {
		char *p = strchr(s, '[');		/* after it: when it was compiled */

		if (p)
			*p = 0;
		p = s;
		if (!strncmp(p, "FreeDOS kernel ", 15))
			p += 15;
		if (!strncmp(p, "- ", 2))
			p += 2;
		add("Kernel", "%s", p);
	}
	if (shell)
		add("Shell", "%s", shell);
	t = uptime();
	if (t) {
		unsigned long d = t / 86400, h = t / 3600 % 24, m = t / 60 % 60;

		if (d)
			add("Uptime", "%lu days, %lu h %lu min", d, h, m);
		else if (h)
			add("Uptime", "%lu h %lu min", h, m);
		else if (m)
			add("Uptime", "%lu min %lu s", m, (unsigned long)(t % 60));
		else
			add("Uptime", "%lu s", (unsigned long)t);
	}
	memory();
	mode = text_mode(&columns, &rows);
	add("Screen", "%dx%d text, mode %02Xh%s%s", columns, rows, mode, video_card(s) ? ", " : "", s);
	drive = 2;
	if (!disk_size(drive, &total, &available)) {	/* there is no C: */
		drive = current_drive();
		if (!disk_size(drive, &total, &available))
			drive = -1;
	}
	if (drive >= 0) {
		size_text(a, total), size_text(b, available);
		add("Disk", "%c: %s, %s free", 'A' + drive, a, b);
	}
	if (network(s))
		add("Network", "%s", s);
}

int main(int argc, char **argv)
{
	int i, n, screen, title;
	char s[8];

	if (argc > 1) {
		printf("SYSFETCH shows information about this computer. It has no options.\n"
		       "SYSFETCH > FILE.TXT writes it to a file.\n");
		return strcmp(argv[1], "/?") != 0;
	}
	screen = on_screen();
	hardware();
	dos_lines();
	title = lines + 2 < LOGO_LINES ? 1 : 0;		/* a line lower looks better if there is room */
	n = lines + title + (screen ? 2 : 0);
	if (n < LOGO_LINES)
		n = LOGO_LINES;
	for (i = 0; i < n; i++) {
		int l = i - title, c;

		logo_line(i < LOGO_LINES ? logo[i] : "");
		if (l >= 0 && l < lines) {
			char key[KEY + 1];

			sprintf(key, "%-*s", KEY, keys[l]);
			put(YELLOW, key);
			put(GREY, values[l]);
		} else if (screen && l == lines + 1) {
			strcpy(s, "    ");
			for (c = 0; c < 8; c++)
				put(c << 4 | GREY, s);
		}
		put(GREY, "\n");
	}
	return 0;
}
