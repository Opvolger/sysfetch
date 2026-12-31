/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * SYSFETCH on DOS for x86: a 16-bit real mode program for the small memory model of Open Watcom, that starts on
 * every CPU from the 8086. The functions with newer instructions are only called when cpu_level() allows it.
 */
#include <bios.h>
#include <dos.h>
#include <i86.h>
#include <io.h>

#define MACHINE "x86   "
typedef unsigned long long u64;

/* 0: 8086 to 80186, 2: 80286, 3: 80386, 4: 80486, 5: has CPUID */
static int cpu_level(void);
#pragma aux cpu_level = \
	".386" \
	"pushf" \
	"xor ax,ax" "push ax" "popf" "pushf" "pop ax" \
	"and ax,0F000h" "cmp ax,0F000h" "mov ax,0" "je done" \
	"mov ax,0F000h" "push ax" "popf" "pushf" "pop ax" \
	"and ax,0F000h" "mov ax,2" "jz done" \
	"mov dx,sp" "and sp,0FFFCh" \
	"pushfd" "pop eax" "mov ecx,eax" \
	"xor eax,40000h" "push eax" "popfd" "pushfd" "pop eax" \
	"xor eax,ecx" "test eax,40000h" "mov bx,3" "jz restore" \
	"mov eax,ecx" "xor eax,200000h" "push eax" "popfd" "pushfd" "pop eax" \
	"xor eax,ecx" "test eax,200000h" "mov bx,4" "jz restore" \
	"mov bx,5" \
	"restore: push ecx" "popfd" "mov sp,dx" "mov ax,bx" \
	"done: popf" \
	value [ax] modify exact [ax bx cx dx];

/* r: eax ebx ecx edx */
static void cpuid(uint32_t leaf, unsigned subleaf, uint32_t *r);
#pragma aux cpuid = \
	".586" \
	"shl edx,16" "mov dx,ax" "mov eax,edx" "movzx ecx,cx" \
	"cpuid" \
	"mov [si],eax" "mov [si+4],ebx" "mov [si+8],ecx" "mov [si+12],edx" \
	parm [dx ax] [cx] [si] modify exact [ax bx cx dx];

static void read_tsc(u64 *t);
#pragma aux read_tsc = \
	".586" \
	"rdtsc" "mov [si],eax" "mov [si+4],edx" \
	parm [si] modify exact [ax dx];

/* INT 15h AX=E820h: a piece of the memory map; returns 0 if the BIOS does not have it */
static struct { uint32_t next, base, base_high, size, size_high, type; } map;
static int e820(void *m);
#pragma aux e820 = \
	".386" \
	"push es" "push ds" "pop es" "push bp" "push si" \
	"mov ebx,[si]" "lea di,[si+4]" \
	"mov eax,0E820h" "mov edx,534D4150h" "mov ecx,20" \
	"int 15h" \
	"pop si" "pop bp" "pop es" \
	"jc bad" "cmp eax,534D4150h" "jne bad" \
	"mov [si],ebx" "mov ax,1" "jmp ready" \
	"bad: xor ax,ax" \
	"ready:" \
	parm [si] value [ax] modify exact [ax bx cx dx di];

static int level, has_tsc;
static uint32_t khz;				/* of the TSC */

/* The text of some BIOS and CPU makers has spaces at both ends, and more than one between words */
static void clean(char *s)
{
	char *d = s, *p = s, *start = s;

	while (*p) {
		if (!strncmp(p, "(R)", 3) || !strncmp(p, "(r)", 3))
			p += 3;
		else if (!strncmp(p, "(TM)", 4) || !strncmp(p, "(tm)", 4))
			p += 4;
		else if (*p == ' ' && (d == start || d[-1] == ' '))
			p++;
		else
			*d++ = *p++;
	}
	while (d > start && d[-1] == ' ')
		d--;
	*d = 0;
}

/* SMBIOS: the table with the name of the computer. Only if it is in the first MB, where it nearly always is */
static const char __far *smbios_string(const uint8_t __far *t, int nr)
{
	const char __far *p = (const char __far *)t + t[1];

	if (!nr)
		return "";
	while (--nr && *p)
		while (*p++)
			;
	return p;
}

static void far_text(char *d, const char __far *s, int size)
{
	while (--size && *s)
		*d++ = *s++;
	*d = 0;
}

static void board(void)
{
	static char maker[64], product[64];
	const uint8_t __far *p, __far *t;
	unsigned seg, n, i;
	uint32_t address;
	uint8_t sum;

	for (seg = 0xf000; seg; seg++) {		/* until it is 0 again */
		p = MK_FP(seg, 0);
		if (p[0] == '_' && p[1] == 'D' && p[2] == 'M' && p[3] == 'I' && p[4] == '_') {
			for (sum = 0, i = 0; i < 15; i++)
				sum += p[i];
			if (!sum)
				break;
		}
	}
	if (!seg)
		return;
	address = *(const uint32_t __far *)(p + 8);
	n = *(const uint16_t __far *)(p + 12);
	if (address >= 0x100000)
		return;
	for (t = MK_FP((unsigned)(address >> 4), (unsigned)address & 15); n; n--) {
		if (t[0] == 1) {
			far_text(maker, smbios_string(t, t[4]), sizeof(maker));
			far_text(product, smbios_string(t, t[5]), sizeof(product));
			clean(maker), clean(product);
			if (*maker || *product)
				add("Board", "%s%s%s", maker, *maker && *product ? " " : "", product);
			return;
		}
		if (t[0] == 127 || t[1] < 4)
			return;
		t += t[1];
		while (t[0] || t[1])
			t++;
		t += 2;
	}
}

#define BIOS_TICKS (*(volatile uint32_t __far *)MK_FP(0x40, 0x6c))

/* The speed of the TSC, in 4 ticks of the clock: 4 * 65536 / 1193182 s */
static void measure(void)
{
	u64 a, b;
	uint32_t t = BIOS_TICKS;

	while (BIOS_TICKS == t)
		;
	read_tsc(&a);
	t = BIOS_TICKS;
	while (BIOS_TICKS - t < 4)
		if (BIOS_TICKS < t)			/* midnight */
			return;
	read_tsc(&b);
	khz = (uint32_t)((b - a) * 1193182 / 262144 / 1000);
}

static void hardware(void)
{
	static const char *const old[] = { "8086, 8088 or 80186", "", "80286", "80386", "80486" };
	static uint32_t r[4], f[4], x[4];
	static char name[52], isa[128];
	uint32_t last, last_x;
	int i;

	board();
	level = cpu_level();
	if (level < 5) {
		add("CPU", "%s", old[level]);
		add("ISA", level >= 3 ? "32-bit x86" : "16-bit x86");
		return;
	}
	cpuid(0, 0, r);
	last = r[0];
	memcpy(name, &r[1], 4), memcpy(name + 4, &r[3], 4), memcpy(name + 8, &r[2], 4);
	cpuid(1, 0, f);
	cpuid(0x80000000, 0, r);
	last_x = r[0] & 0x80000000 ? r[0] : 0;
	if (last_x >= 0x80000001)
		cpuid(0x80000001, 0, x);
	if (last_x >= 0x80000004) {
		for (i = 0; i < 3; i++) {
			cpuid(0x80000002 + i, 0, r);
			memcpy(name + 16 * i, r, 16);
		}
		name[48] = 0;
		clean(name);
	} else {
		uint32_t family = f[0] >> 8 & 15, model = f[0] >> 4 & 15;

		sprintf(name + strlen(name), ", family %lu model %lu", (unsigned long)family, (unsigned long)model);
	}
	add("CPU", "%s", name);
	/* how many: only where the CPU tells it exactly */
	r[1] = 0;
	if (last >= 11)
		cpuid(11, 1, r);
	if (r[1] & 0xffff)
		add("Threads", "%u, DOS uses 1", (unsigned)(r[1] & 0xffff));
	else if (last_x >= 0x80000008 && !strncmp(name, "AMD", 3)) {
		cpuid(0x80000008, 0, r);
		add("Cores", "%u, DOS uses 1", (unsigned)(r[2] & 255) + 1);
	} else if (!(f[3] >> 28 & 1))
		add("Cores", "1");
	has_tsc = f[3] >> 4 & 1;
	if (has_tsc)
		measure();
	if (khz)
		add("Clock", "%lu MHz (measured)", (unsigned long)((khz + 500) / 1000));
	strcpy(isa, x[3] >> 29 & 1 ? "x86-64" : "32-bit x86");
	if (f[3] & 1)
		strcat(isa, " FPU");
	if (f[3] >> 23 & 1)
		strcat(isa, " MMX");
	if (x[3] >> 31)
		strcat(isa, " 3DNow!");
	if (f[3] >> 25 & 1)
		strcat(isa, " SSE");
	if (f[3] >> 26 & 1)
		strcat(isa, " SSE2");
	if (f[2] & 1)
		strcat(isa, " SSE3");
	if (f[2] >> 9 & 1)
		strcat(isa, " SSSE3");
	if (f[2] >> 19 & 1)
		strcat(isa, " SSE4.1");
	if (f[2] >> 20 & 1)
		strcat(isa, " SSE4.2");
	if (f[2] >> 25 & 1)
		strcat(isa, " AES");
	if (f[2] >> 28 & 1)
		strcat(isa, " AVX");
	add("ISA", "%s", isa);
	add("CPU id", "%08lX", (unsigned long)f[0]);
}

/* KB of RAM: from the memory map, or in the older ways */
static uint32_t ram(void)
{
	union REGS r;
	uint32_t kb = 0;

	if (level >= 3) {
		int n = 0;

		map.next = 0;
		while (n++ < 64 && e820(&map)) {
			if (map.type == 1)
				kb += (map.size >> 10) + (map.size_high << 22);
			if (!map.next)
				break;
		}
		if (kb)
			return kb;
		memset(&r, 0, sizeof(r));
		r.w.ax = 0xe801;
		int86(0x15, &r, &r);
		if (!r.w.cflag) {
			if (!(r.w.ax | r.w.bx))
				r.w.ax = r.w.cx, r.w.bx = r.w.dx;
			if (r.w.ax | r.w.bx)
				return 1024 + r.w.ax + (uint32_t)r.w.bx * 64;
		}
	}
	int86(0x12, &r, &r);
	kb = r.w.ax;
	if (level >= 2) {
		r.w.ax = 0x8800;
		int86(0x15, &r, &r);
		if (!r.w.cflag && r.w.ax)
			kb = 1024 + (uint32_t)r.w.ax;	/* with the part below 1 MB */
	}
	return kb;
}

static void memory(void)
{
	union REGS r;
	char a[16], b[16];

	r.w.ax = 0x4800, r.w.bx = 0xffff;		/* too much: DOS tells what there is */
	intdos(&r, &r);
	size_text(a, ram()), size_text(b, r.w.bx / 64);
	add("Memory", "%s, %s free for DOS", a, b);
}

static int on_screen(void)
{
	union REGS r;

	r.w.ax = 0x4400, r.w.bx = 1;
	intdos(&r, &r);
	return !r.w.cflag && (r.w.dx & 0x82) == 0x82;
}

/* Colours without ANSI.SYS: the BIOS writes the character, DOS does the end of the line */
static void put(int colour, const char *s)
{
	static int screen = -1;
	union REGS r;
	int page;

	if (screen < 0)
		screen = on_screen();
	if (!screen) {
		printf("%s", s);
		return;
	}
	r.h.ah = 0x0f;
	int86(0x10, &r, &r);
	page = r.h.bh;
	for (; *s; s++) {
		if (*s == '\n') {
			r.h.ah = 2, r.h.dl = '\r';
			intdos(&r, &r);
			r.h.ah = 2, r.h.dl = '\n';
			intdos(&r, &r);
			continue;
		}
		r.h.ah = 9, r.h.al = *s, r.h.bh = page, r.h.bl = colour, r.w.cx = 1;
		int86(0x10, &r, &r);
		r.h.ah = 3, r.h.bh = page;
		int86(0x10, &r, &r);
		r.h.ah = 2, r.h.bh = page, r.h.dl++;
		int86(0x10, &r, &r);
	}
}

static unsigned dos_version(int *oem)
{
	union REGS r;

	r.w.ax = 0x3000;
	intdos(&r, &r);
	*oem = r.h.bh;
	return r.h.al << 8 | r.h.ah;
}

static int freedos_release(char *s)
{
	union REGS r;

	r.w.ax = 0x33ff;
	intdos(&r, &r);
	far_text(s, MK_FP(r.w.dx, r.w.ax), 128);
	return *s != 0;
}

static int current_drive(void)
{
	unsigned d;

	_dos_getdrive(&d);
	return d - 1;
}

static int disk_size(int drive, uint32_t *total, uint32_t *available)
{
	static struct {
		uint16_t size, version;
		uint32_t cluster, sector, clusters_free, clusters;
		uint8_t rest[64];
	} x;
	static char path[] = "A:\\";
	struct diskfree_t d;
	union REGS r;
	struct SREGS seg;
	uint32_t half;					/* KB in a cluster */
	int oem;

	path[0] = 'A' + drive;
	if (dos_version(&oem) >= 0x70a) {		/* FAT32 */
		segread(&seg);
		seg.es = seg.ds;
		r.w.ax = 0x7303, r.w.cx = sizeof(x), r.w.dx = (unsigned)path, r.w.di = (unsigned)&x;
		int86x(0x21, &r, &r, &seg);
		if (!r.w.cflag && r.w.ax != 0x7300 && x.clusters) {
			half = x.cluster * x.sector / 512;
			*total = x.clusters * half / 2, *available = x.clusters_free * half / 2;
			return 1;
		}
	}
	if (_dos_getdiskfree(drive + 1, &d))
		return 0;
	half = (uint32_t)d.sectors_per_cluster * d.bytes_per_sector / 512;
	*total = d.total_clusters * half / 2, *available = d.avail_clusters * half / 2;
	return *total != 0;
}

/* The TSC starts at 0 when the CPU does. The BIOS only knows the time of the day, so no answer without a TSC */
static uint32_t uptime(void)
{
	u64 t;

	if (!khz)
		return 0;
	read_tsc(&t);
	return (uint32_t)(t / khz / 1000);
}

static int text_mode(int *columns, int *rows)
{
	union REGS r;
	uint8_t last = *(const uint8_t __far *)MK_FP(0x40, 0x84);	/* 0 before EGA */

	r.h.ah = 0x0f;
	int86(0x10, &r, &r);
	*columns = r.h.ah, *rows = last ? last + 1 : 25;
	return r.h.al & 0x7f;
}

static int video_card(char *s)
{
	static uint8_t vbe[512];
	union REGS r;
	struct SREGS seg;

	*s = 0;
	segread(&seg);
	seg.es = seg.ds;
	r.w.ax = 0x4f00, r.w.di = (unsigned)vbe;
	int86x(0x10, &r, &r, &seg);
	if (r.w.ax != 0x4f || memcmp(vbe, "VESA", 4))
		return 0;
	far_text(s, *(const char __far *__near *)(vbe + 6), 128);
	return *s != 0;
}

/* DOS itself has no network. Programs with mTCP keep the address in the file that MTCPCFG names */
static int network(char *s)
{
	const char *name = getenv("MTCPCFG");
	char line[80];
	FILE *f = name ? fopen(name, "r") : NULL;
	int found = 0;

	if (!f)
		return 0;
	while (!found && fgets(line, sizeof(line), f))
		found = !strnicmp(line, "IPADDR", 6) && sscanf(line + 6, "%40s", s) == 1;
	fclose(f);
	if (found)
		strcat(s, " (mTCP)");
	return found;
}
