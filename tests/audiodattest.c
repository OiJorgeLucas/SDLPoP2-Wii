/* Regression for DAT sound resources: the index size is the entire body, excluding the checksum. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "../source/audio.h"

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } else if (getenv("VERBOSE")) { printf("ok: " __VA_ARGS__); printf("\n"); } } while (0)

/* Two unpacked 8-bit PCM resources at 11000 Hz, one silent and one with a non-silent last sample. */
static const uint8_t sounds[][18] = {
	{1, 0xf8, 0x2a, 8, 8, 0, 0, 0, 0, 0, 128, 128, 128, 128, 128, 128, 128, 128},
	{1, 0xf8, 0x2a, 8, 8, 0, 0, 0, 0, 0, 128, 128, 128, 128, 128, 128, 128, 144},
};
static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, v); wr16(p + 2, v >> 16); }

static int write_dat(const char *path)
{
	enum { N = sizeof sounds[0], TABLE = 6 + 2 * (1 + N), INDEX_SIZE = 2 + 6 + 2 + 2 * 11 };
	uint8_t dat[TABLE + INDEX_SIZE] = {0};
	wr32(dat, TABLE); wr16(dat + 4, INDEX_SIZE);
	wr16(dat + TABLE, 1); memcpy(dat + TABLE + 2, "DNS", 4);
	wr16(dat + TABLE + 6, 8); wr16(dat + TABLE + 8, 2);
	for (unsigned i = 0; i < 2; i++) {
		unsigned off = 6 + i * (1 + N), sum = 0;
		memcpy(dat + off + 1, sounds[i], N);
		for (unsigned j = 0; j < N; j++) sum += sounds[i][j];
		dat[off] = (uint8_t)(0xff - sum);
		uint8_t *e = dat + TABLE + 10 + i * 11;
		wr16(e, 10000 + i); wr32(e + 2, off); wr16(e + 6, N); wr16(e + 8, 0x40);
	}
	FILE *f = fopen(path, "wb"); if (!f) { perror(path); return 0; }
	int ok = fwrite(dat, 1, sizeof dat, f) == sizeof dat;
	if (fclose(f)) ok = 0;
	if (!ok) remove(path);
	return ok;
}

static void sound_test(unsigned i)
{
	uint16_t id = 10000 + i, ref = 20000 + i;
	uint32_t len = 0;
	const uint8_t *p = audio_resource(id, &len);
	CHECK(p && len == sizeof sounds[i], "sound %u: %u bytes (expected %zu)", (unsigned)id, (unsigned)len, sizeof sounds[i]);
	CHECK(p && len == sizeof sounds[i] && !memcmp(p, sounds[i], sizeof sounds[i]), "sound %u: the whole body is preserved", (unsigned)id);
	int16_t actual[256], expected[256];
	int started = audio_request(id);
	CHECK(started, "sound %u: starts", (unsigned)id);
	if (!started) return;
	audio_render(actual, 256, 44100);
	CHECK(!audio_playing(id), "sound %u: ends", (unsigned)id);
	audio_stop(0);
	/* The direct resource is the reference; only the DAT loading path should differ. */
	started = audio_request_res(ref, sounds[i], sizeof sounds[i]);
	CHECK(started, "sound %u: reference starts", (unsigned)id);
	if (!started) return;
	audio_render(expected, 256, 44100);
	CHECK(!audio_playing(ref), "sound %u: reference ends", (unsigned)id);
	audio_stop(0);
	int nonzero = 0, diff = -1;
	for (int j = 0; j < 256; j++) {
		if (expected[j]) nonzero = 1;
		if (actual[j] != expected[j] && diff < 0) diff = j;
	}
	CHECK(nonzero == (i != 0), "sound %u: reference %s", (unsigned)id, i ? "is non-silent" : "is silent");
	CHECK(diff < 0, "sound %u: same PCM as the direct resource (first difference at sample %d)", (unsigned)id, diff);
}

int main(void)
{
	char dir[] = "/tmp/sdlpop2-audiodattest-XXXXXX", path[256];
	if (!mkdtemp(dir)) { perror("mkdtemp"); return 2; }
	snprintf(path, sizeof path, "%s/DIGISND.DAT", dir);
	int written = write_dat(path);
	int loaded = written && audio_init(dir, AUDIO_CAP_DIGI);
	/* dat_open reads the file in full; the fixture is no longer needed. */
	if (unlink(path) && written) { perror(path); failures++; }
	if (rmdir(dir)) { perror(dir); failures++; }
	CHECK(loaded, "the synthetic sound DAT loads");
	if (loaded) {
		/* The digitized channel alone, without FM or the output coupling filter. */
		audio_gain_fm = 0; audio_gain_digi = 256; audio_dc_block = 0;
		for (unsigned i = 0; i < 2; i++) sound_test(i);
	}
	audio_shutdown();
	printf("%s: %d failure(s)\n", failures ? "FAILED" : "passed", failures);
	return failures ? 1 : 0;
}
