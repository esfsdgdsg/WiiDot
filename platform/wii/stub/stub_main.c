#include <stdint.h>
#include <stddef.h>
#include "zlib.h"

extern const uint8_t _payload_start[];
extern const uint8_t _payload_end[];
extern uint8_t __bss_start[];
extern uint8_t __bss_end[];

/* Minimal libc helpers for -nostdlib */
void *memcpy(void *dst, const void *src, size_t n) {
	uint8_t *d = (uint8_t *)dst;
	const uint8_t *s = (const uint8_t *)src;
	while (n--) {
		*d++ = *s++;
	}
	return dst;
}

void *memset(void *dst, int c, size_t n) {
	uint8_t *d = (uint8_t *)dst;
	while (n--) {
		*d++ = (uint8_t)c;
	}
	return dst;
}

/* Simple bump allocator in top MEM1 for zlib inflate state (needs ~40 KB) */
static uint8_t *g_heap_ptr = (uint8_t *)0x81710000;
static uint8_t *const g_heap_end = (uint8_t *)0x81780000;

static void *stub_zalloc(void *opaque, unsigned int items, unsigned int size) {
	(void)opaque;
	size_t total = ((size_t)items * (size_t)size + 31u) & ~31u;
	if (g_heap_ptr + total > g_heap_end) {
		return NULL;
	}
	void *p = g_heap_ptr;
	g_heap_ptr += total;
	return p;
}

static void stub_zfree(void *opaque, void *address) {
	(void)opaque;
	(void)address;
}

/* Flush D-cache and invalidate I-cache for PowerPC 750CL (32-byte cache lines) */
static void flush_and_invalidate(uint32_t addr, uint32_t size) {
	uint32_t start = addr & ~31u;
	uint32_t end = (addr + size + 31u) & ~31u;
	for (uint32_t p = start; p < end; p += 32u) {
		__asm__ volatile("dcbst 0, %0" : : "r"(p) : "memory");
	}
	__asm__ volatile("sync" ::: "memory");
	for (uint32_t p = start; p < end; p += 32u) {
		__asm__ volatile("icbi 0, %0" : : "r"(p) : "memory");
	}
	__asm__ volatile("isync" ::: "memory");
}

static uint32_t read_be32(const uint8_t *p) {
	return ((uint32_t)p[0] << 24) |
		   ((uint32_t)p[1] << 16) |
		   ((uint32_t)p[2] << 8) |
		   ((uint32_t)p[3]);
}

static int inflate_exact(z_stream *strm, uint8_t *out, uint32_t len) {
	strm->next_out = out;
	strm->avail_out = len;
	while (strm->avail_out > 0) {
		int ret = inflate(strm, Z_NO_FLUSH);
		if (ret == Z_STREAM_END) {
			break;
		}
		if (ret != Z_OK) {
			return -1;
		}
	}
	return (strm->avail_out == 0) ? 0 : -1;
}

static int inflate_skip(z_stream *strm, uint32_t len) {
	uint8_t scratch[256];
	while (len > 0) {
		uint32_t chunk = (len > sizeof(scratch)) ? sizeof(scratch) : len;
		if (inflate_exact(strm, scratch, chunk) != 0) {
			return -1;
		}
		len -= chunk;
	}
	return 0;
}

void stub_main(void) {
	/* Clear stub BSS in MEM2 */
	for (uint8_t *p = __bss_start; p < __bss_end; p++) {
		*p = 0;
	}

	uint32_t payload_size = (uint32_t)(_payload_end - _payload_start);

	/* Copy compressed payload from MEM1 (0x80004000) to MEM2 (0x90004000)
	   so decompressing Godot into MEM1 (0x80003F00) never overwrites it. */
	uint8_t *mem2_payload = (uint8_t *)0x90004000;
	memcpy(mem2_payload, _payload_start, payload_size);

	z_stream strm;
	memset(&strm, 0, sizeof(strm));
	strm.zalloc = stub_zalloc;
	strm.zfree = stub_zfree;
	strm.next_in = (Bytef *)mem2_payload;
	strm.avail_in = payload_size;

	if (inflateInit(&strm) != Z_OK) {
		for (;;) {}
	}

	/* 1. Read 256-byte DOL header */
	uint8_t hdr[256];
	if (inflate_exact(&strm, hdr, 256) != 0) {
		inflateEnd(&strm);
		for (;;) {}
	}
	uint32_t stream_pos = 256;

	uint32_t offs[18], addrs[18], sizes[18];
	for (int i = 0; i < 18; i++) {
		offs[i] = read_be32(hdr + i * 4);
		addrs[i] = read_be32(hdr + 72 + i * 4);
		sizes[i] = read_be32(hdr + 144 + i * 4);
	}
	uint32_t bss_addr = read_be32(hdr + 216);
	uint32_t bss_size = read_be32(hdr + 220);
	uint32_t entry = read_be32(hdr + 224);

	/* 2. Stream each TEXT/DATA section directly into MEM1 */
	for (int i = 0; i < 18; i++) {
		if (sizes[i] == 0) {
			continue;
		}
		if (offs[i] > stream_pos) {
			if (inflate_skip(&strm, offs[i] - stream_pos) != 0) {
				inflateEnd(&strm);
				for (;;) {}
			}
			stream_pos = offs[i];
		}
		if (inflate_exact(&strm, (uint8_t *)addrs[i], sizes[i]) != 0) {
			inflateEnd(&strm);
			for (;;) {}
		}
		stream_pos += sizes[i];
		flush_and_invalidate(addrs[i], sizes[i]);
	}

	inflateEnd(&strm);

	/* 3. Zero BSS and flush cache */
	if (bss_size > 0) {
		memset((void *)bss_addr, 0, bss_size);
		flush_and_invalidate(bss_addr, bss_size);
	}

	/* 4. Jump to Godot entry point in MEM1 */
	void (*entry_fn)(void) = (void (*)(void))entry;
	entry_fn();

	for (;;) {}
}

/* Bare-metal PowerPC entry point: enable Broadway MEM2 BAT4 (0x90000000 -> phys 0x10000000, 64 MB),
   place stack at top of MEM1 (0x817F0000), and call stub_main */
__asm__(
	".section .text._start,\"ax\",@progbits\n"
	".global _start\n"
	"_start:\n"
	"    mfspr 3, 1011\n"          /* HID4 */
	"    oris  3, 3, 0x8200\n"      /* SBE=1 (enable BAT4-7) */
	"    mtspr 1011, 3\n"
	"    isync\n"
	"    lis   3, 0x9000\n"         /* DBAT4U: 0x90000000, 64 MB, Vs=1, Vp=1 */
	"    ori   3, 3, 0x07FF\n"
	"    lis   4, 0x1000\n"         /* DBAT4L: phys 0x10000000, RW cached */
	"    ori   4, 4, 0x0002\n"
	"    mtspr 568, 3\n"            /* DBAT4U */
	"    mtspr 569, 4\n"            /* DBAT4L */
	"    sync\n"
	"    isync\n"
	"    lis   1, 0x817F\n"         /* Stack at top of MEM1 */
	"    ori   1, 1, 0x0000\n"
	"    bl    stub_main\n"
	"1:  b     1b\n"
);
