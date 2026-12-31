/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SYSFETCH on DOS for RISC-V: 64-bit programs, INT n = ecall, see lib/include/dos.h of dos-riscv */
#include <dos.h>

#define MACHINE "RISC-V"
#define P(p) ((uint64_t)(uintptr_t)(p))

/* INT 15h AH=F0h of the kernel (struct sysinfo in kernel/kernel.h) */
static struct {
	uint64_t memory, hz, mvendorid, marchid, mimpid, hart;
	uint32_t cores, sbi_name, sbi_version, reserved;
	char model[64], soc[32], compatible[64], cpu[64], isa[512];
} info;

#define QEMU 42				/* marchid, whatever CPU it plays */

/* "sifive,u74-mc" is SiFive U74-MC */
static void pretty(char *d, const char *s)
{
	static const struct { const char *id, *name; } vendors[] = {
		{ "sifive", "SiFive" }, { "thead", "T-Head" }, { "spacemit", "SpacemiT" }, { "starfive", "StarFive" },
		{ "sophgo", "Sophgo" }, { "cvitek", "CVITEK" },
	};
	const char *part = strchr(s, ',');
	size_t i, n = part ? (size_t)(part - s) : 0;

	if (part) {
		for (i = 0; i < sizeof(vendors) / sizeof(*vendors); i++)
			if (strlen(vendors[i].id) == n && !strncmp(s, vendors[i].id, n))
				break;
		if (i < sizeof(vendors) / sizeof(*vendors))
			d += sprintf(d, "%s ", vendors[i].name);
		else
			d += sprintf(d, "%.*s ", (int)n, s);
		s = part + 1;
	}
	while (*s)
		*d++ = toupper((unsigned char)*s++);
	*d = 0;
}

/* The name of the core: the device tree knows it, or else the registers that every core has */
static void cpu_name(char *s)
{
	if (info.marchid == QEMU)
		strcpy(s, "QEMU, not a real one");
	else if (strchr(info.cpu, ','))
		pretty(s, info.cpu);
	else if (info.mvendorid == 0x489 && info.marchid == 0x8000000000000007)
		strcpy(s, "SiFive 7 series");
	else if (info.mvendorid == 0x710 && info.marchid == 0x8000000058000001)
		strcpy(s, "SpacemiT X60");
	else if (info.mvendorid == 0x5b7)
		strcpy(s, "T-Head");
	else
		strcpy(s, "unknown");
}

static void hardware(void)
{
	struct dosregs r = { .ax = 0xf000, .cx = sizeof(info), .di = P(&info) };
	char s[128], lower[64];
	unsigned i;

	int_call(0x15, &r);
	add("Board", "%s", info.model);
	/* the device tree can be more exact than the name in the kernel: JH7110S */
	for (i = 0; info.soc[i]; i++)
		lower[i] = tolower((unsigned char)info.soc[i]);
	lower[i] = 0;
	if (strstr(info.compatible, lower))
		pretty(s, info.compatible);
	else
		strcpy(s, info.soc);
	add("SoC", "%s", s);
	cpu_name(s);
	add("CPU", "%s", s);
	if (info.cores)
		add("Cores", "%u, DOS uses 1", info.cores);
	if (info.hz && info.marchid != QEMU)		/* there the counter is that of the PC */
		add("Clock", "%lu MHz (measured)", (info.hz + 500000) / 1000000);
	if (info.isa[0])
		add("ISA", "%s", info.isa);
	add("CPU id", "%lx / %lx / %lx", info.mvendorid, info.marchid, info.mimpid);
	if (info.sbi_name == 1)
		add("Firmware", "OpenSBI %u.%u", info.sbi_version >> 16, info.sbi_version & 0xffff);
}

static void memory(void)
{
	struct dosregs r = { .ax = 0x4800, .bx = 0xffffffff };	/* too much: DOS tells what there is */
	char a[16], b[16];

	int_call(0x21, &r);
	size_text(a, info.memory >> 10), size_text(b, (r.bx & 0xffffffff) >> 6);
	if (info.memory)
		add("Memory", "%s, %s free for DOS", a, b);
	else
		add("Memory", "%s free for DOS", b);
}

static int on_screen(void)
{
	struct dosregs r = { .ax = 0x4400, .bx = 1 };

	int_call(0x21, &r);
	return !(r.flags & CARRY) && (r.dx & 0x82) == 0x82;
}

/* The kernel knows the ANSI codes for colours, and sends them on to a serial terminal */
static void put(int colour, const char *s)
{
	static const char ansi[] = "04261537";
	static int now = GREY, screen = -1;

	if (screen < 0)
		screen = on_screen();
	if (screen && colour != now) {
		printf("\033[0");
		if (colour & 8)
			printf(";1");
		if (colour != GREY)
			printf(";3%c", ansi[colour & 7]);
		if (colour >> 4)
			printf(";4%c", ansi[colour >> 4 & 7]);
		printf("m");
		now = colour;
	}
	printf("%s", s);
}

static unsigned dos_version(int *oem)
{
	struct dosregs r = { .ax = 0x3000 };

	int_call(0x21, &r);
	*oem = r.bx >> 8 & 0xff;
	return (r.ax & 0xff) << 8 | (r.ax >> 8 & 0xff);
}

static int freedos_release(char *s)
{
	struct dosregs r = { .ax = 0x33ff };

	int_call(0x21, &r);
	snprintf(s, 128, "%s", (const char *)MK_FP(r.dx, r.ax & 0xffff));
	return *s != 0;
}

static int current_drive(void) { return getdisk(); }

static int disk_size(int drive, uint32_t *total, uint32_t *available)
{
	struct __attribute__((packed)) {
		uint16_t size, version;
		uint32_t cluster, sector, clusters_free, clusters;
		uint8_t rest[64];
	} x = { 0 };
	char path[] = "A:\\";
	struct dosregs r = { .ax = 0x7303, .cx = sizeof(x), .dx = P(path), .di = P(&x) };
	struct diskfree_t d;
	uint64_t cluster;

	path[0] += drive;
	int_call(0x21, &r);
	if (!(r.flags & CARRY) && x.clusters) {
		cluster = (uint64_t)x.cluster * x.sector;
		*total = x.clusters * cluster >> 10, *available = x.clusters_free * cluster >> 10;
		return 1;
	}
	if (_dos_getdiskfree(drive + 1, &d))
		return 0;
	cluster = (uint64_t)d.sectors_per_cluster * d.bytes_per_sector;
	*total = d.total_clusters * cluster >> 10, *available = d.avail_clusters * cluster >> 10;
	return *total != 0;
}

static uint32_t uptime(void)			/* the clock of the CPU runs since the power went on */
{
	struct dosregs r = { .ax = 0xf000 };

	int_call(0x1a, &r);
	return r.ax / 1000000;
}

static int text_mode(int *columns, int *rows)
{
	struct dosregs r = { .ax = 0x0f00 };

	int_call(0x10, &r);
	*columns = r.ax >> 8 & 0xff, *rows = 25;
	return r.ax & 0x7f;
}

static int video_card(char *s)
{
	static uint8_t vbe[512];
	struct dosregs r = { .ax = 0x4f00, .di = P(vbe) };
	uint32_t name;

	*s = 0;
	int_call(0x10, &r);
	if ((r.ax & 0xffff) != 0x4f)
		return 0;
	memcpy(&name, vbe + 6, 4);
	snprintf(s, 128, "%s", (const char *)(uintptr_t)name);
	return *s != 0;
}

/* The address that DHCP.EXE left in the driver: net/port/dosnet.c of dos-riscv */
static int network(char *s)
{
	struct { uint32_t magic; uint8_t address[4]; uint8_t rest[56]; } x = { 0 };
	struct dosregs r = { .ax = 0x0100 };
	unsigned speed;

	int_call(0x60, &r);
	if (r.flags & CARRY)
		return 0;
	r = (struct dosregs){ .ax = 0xf000 };
	int_call(0x60, &r);
	speed = r.ax & 0xffff;
	if (!speed)
		return strcpy(s, "no cable"), 1;
	r = (struct dosregs){ .ax = 0xf300, .cx = sizeof(x), .di = P(&x) };
	int_call(0x60, &r);
	if (!(r.flags & CARRY) && r.cx >= 8 && x.magic == 0x31504944)
		sprintf(s, "%u.%u.%u.%u, %u Mbit/s", x.address[0], x.address[1], x.address[2], x.address[3], speed);
	else
		sprintf(s, "%u Mbit/s, no address yet (type DHCP)", speed);
	return 1;
}
