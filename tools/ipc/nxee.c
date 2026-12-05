/*
 * nxee: JPEG 선명화 (edge enhancement) 조절. 이미지 처리 펌웨어 (RTOS) 의 RAM 에 있는 정지 사진용 선명화 조정 표를 바꾼다.
 *
 * 왜 표인가: 선명화 값 (세기, 넘침 한계, 노이즈 문턱) 은 카메라가 찍을 때마다 ISO 에 맞는 줄을 이 표에서 골라 레지스터에 넣는다
 * (ISO 100~32000 을 1/3 스톱씩 찍어 되읽음, 2026-12-05 실기). 색 처리 로더의 wbee.txt 로도 바꿀 수 있지만 그 파일은 키 73개를
 * 고정 값으로 적어야 해서 ISO 에 따라 달라지는 노이즈 문턱이 굳어 버린다. 표의 모든 ISO 줄을 같은 비율로 바꾸면 ISO 별 차이는 그대로 남는다.
 * 표는 RAM 에만 있어 전원을 끄면 순정으로 돌아간다 (3D LUT 와 같은 방식. 플래시에는 쓰지 않는다).
 *
 * 표의 자리 (펌웨어 1.12, 정지 사진용 표는 0x80635f0c 부터. ISO 줄 11개: 100 이하, 100, 200, 400, 800, 1600, 3200, 6400, 12800, 25600, 그 위):
 *   세기      0x80635f38  줄마다 8바이트 (GS, GH, GD, GH_SEL, WS, WH, WD, WH_SEL). 순정 86, 100, 86 (ISO 800 까지), 25600 에서 70, 80, 65
 *   노이즈 문턱 0x80635f90  줄마다 16비트 8개 (밝기 구간별). 순정 ISO 100 은 65 ~ 693, ISO 6400 은 260 ~ 3333
 *   넘침 한계   0x806361f4  줄마다 22바이트: 16비트 (고르기, 한계) 네 쌍 (S+, S-, D+, D-), 16비트 8191, 바이트 3, 255, 255, 0. 순정 한계 2860, 3072
 *
 * 사용:
 *   nxee set <세기 %> <한계 %> <문턱 %> <원본 파일>   원본 표에 비율을 곱해 쓴다 (100 100 100 이 순정). 원본 파일이 없으면 지금 표를 읽어 만든다
 *   nxee off <원본 파일>                              원본 표로 되돌린다
 *   nxee show                                         지금 표의 ISO 줄마다 세기, 한계, 문턱 첫 값을 보여 준다
 * 쓰기 전에 표의 모양을 확인한다 (고르기 값, 8191, 원본의 ISO 100 줄). 맞지 않으면 (다른 펌웨어) 아무것도 쓰지 않고 2 로 끝난다.
 *
 * 근거: docs/research/2026-12-05-sharpening-table.md
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

#define ROWS 11
#define A_GAIN 0x80635f38u
#define N_GAIN (ROWS * 8)
#define A_CORE 0x80635f90u
#define N_CORE (ROWS * 16)
#define A_LIM 0x806361f4u
#define N_LIM 244                    /* 22 x 11 = 242, 4바이트 단위로 맞춤 (뒤 2바이트는 읽은 그대로 다시 쓴다) */
#define N_ALL (N_GAIN + N_CORE + N_LIM)

static int memfd = -1;

/* 4바이트 단위로만 읽고 쓴다 (nxmem 과 같은 규칙) */
static int region(unsigned addr, unsigned len, unsigned char *buf, int wr)
{
	long pg = sysconf(_SC_PAGESIZE);
	unsigned a0 = addr & ~((unsigned)pg - 1), i;
	size_t ml = (addr - a0 + len + (unsigned)pg - 1) & ~((size_t)pg - 1);
	void *m = mmap(0, ml, wr ? PROT_READ | PROT_WRITE : PROT_READ, MAP_SHARED, memfd, (off_t)a0);
	volatile uint32_t *p;
	if (m == MAP_FAILED) { perror("mmap"); return 0; }
	p = (volatile uint32_t *)((char *)m + (addr - a0));
	for (i = 0; i < len / 4; i++) {
		uint32_t w;
		if (wr) { memcpy(&w, buf + i * 4, 4); p[i] = w; }
		else { w = p[i]; memcpy(buf + i * 4, &w, 4); }
	}
	munmap(m, ml);
	return 1;
}
static int all(unsigned char *t, int wr)
{
	return region(A_GAIN, N_GAIN, t, wr) && region(A_CORE, N_CORE, t + N_GAIN, wr) && region(A_LIM, N_LIM, t + N_GAIN + N_CORE, wr);
}
static unsigned u16(const unsigned char *p) { return p[0] | p[1] << 8; }
static void p16(unsigned char *p, unsigned v) { p[0] = v & 0xff; p[1] = v >> 8; }

/* 표의 모양이 맞는지 (비율을 곱해도 변하지 않는 자리만 본다) */
static int shape_ok(const unsigned char *t)
{
	const unsigned char *lim = t + N_GAIN + N_CORE;
	int r, k;
	for (r = 0; r < ROWS; r++) {
		if (t[r * 8 + 3] > 3 || t[r * 8 + 7] > 3) return 0;
		for (k = 0; k < 4; k++) if (u16(lim + r * 22 + k * 4) > 15 || u16(lim + r * 22 + k * 4 + 2) > 4095) return 0;
		if (u16(lim + r * 22 + 16) != 8191) return 0;
	}
	return 1;
}
/* 순정 표인지 (원본으로 저장해도 되는지): ISO 100 줄의 값 */
static int stock_ok(const unsigned char *t)
{
	static const unsigned core0[8] = { 65, 200, 300, 400, 490, 566, 633, 693 };
	const unsigned char *lim = t + N_GAIN + N_CORE;
	int k;
	if (!shape_ok(t)) return 0;
	if (t[8] != 86 || t[9] != 100 || t[10] != 86 || t[12] != 86 || t[13] != 100 || t[14] != 86) return 0;
	for (k = 0; k < 8; k++) if (u16(t + N_GAIN + 16 + k * 2) != core0[k]) return 0;
	if (u16(lim + 22 + 2) != 2860 || u16(lim + 22 + 6) != 3072) return 0;
	return 1;
}
static unsigned scale(unsigned v, int pct, unsigned max)
{
	unsigned long x = ((unsigned long)v * (unsigned long)pct + 50) / 100;
	return x > max ? max : (unsigned)x;
}
static int file_rw(const char *path, unsigned char *t, int wr)
{
	int fd = open(path, wr ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0644), ok;
	if (fd < 0) return 0;
	ok = (wr ? write(fd, t, N_ALL) : read(fd, t, N_ALL)) == N_ALL;
	if (wr) fsync(fd);
	close(fd);
	return ok;
}

int main(int argc, char **argv)
{
	unsigned char live[N_ALL], orig[N_ALL], out[N_ALL];
	int set = argc == 6 && !strcmp(argv[1], "set"), off = argc == 3 && !strcmp(argv[1], "off"), show = argc == 2 && !strcmp(argv[1], "show");
	int r, k;
	if (!set && !off && !show) { fprintf(stderr, "usage: nxee set <gain%%> <limit%%> <coring%%> <orig file> | off <orig file> | show\n"); return 1; }
	memfd = open("/dev/mem", (show ? O_RDONLY : O_RDWR) | O_SYNC);
	if (memfd < 0) { perror("/dev/mem"); return 1; }
	if (!all(live, 0)) return 1;
	if (show) {
		const unsigned char *lim = live + N_GAIN + N_CORE;
		printf("shape %s, stock %s\n", shape_ok(live) ? "ok" : "BAD", stock_ok(live) ? "yes" : "no");
		for (r = 0; r < ROWS; r++)
			printf("row %2d  gain %3d %3d %3d  limit %4u %4u  coring %4u .. %4u\n", r, live[r * 8], live[r * 8 + 1], live[r * 8 + 2],
			       u16(lim + r * 22 + 2), u16(lim + r * 22 + 6), u16(live + N_GAIN + r * 16), u16(live + N_GAIN + r * 16 + 14));
		return 0;
	}
	if (!shape_ok(live)) { fprintf(stderr, "nxee: table shape mismatch (other firmware?), nothing written\n"); return 2; }
	{
		const char *path = argv[set ? 5 : 2];
		if (!file_rw(path, orig, 0)) {
			if (off) return 0;                                  /* 원본이 없으면 바꾼 적도 없다 */
			if (!stock_ok(live)) { fprintf(stderr, "nxee: live table is not stock and no saved original, nothing written\n"); return 2; }
			memcpy(orig, live, N_ALL);
			if (!file_rw(path, orig, 1)) { perror(path); return 1; }
		} else if (!stock_ok(orig)) { fprintf(stderr, "nxee: saved original is not a stock table, nothing written\n"); return 2; }
	}
	memcpy(out, orig, N_ALL);
	memcpy(out + N_GAIN + N_CORE + 242, live + N_GAIN + N_CORE + 242, 2);   /* 표 밖의 2바이트는 지금 값 그대로 */
	if (set) {
		int g = atoi(argv[2]), l = atoi(argv[3]), c = atoi(argv[4]);
		if (g < 0 || g > 300 || l < 1 || l > 300 || c < 1 || c > 1000) { fprintf(stderr, "nxee: percent out of range\n"); return 1; }
		for (r = 0; r < ROWS; r++) {
			unsigned char *gp = out + r * 8, *lp = out + N_GAIN + N_CORE + r * 22, *cp = out + N_GAIN + r * 16;
			gp[0] = scale(gp[0], g, 255); gp[1] = scale(gp[1], g, 127); gp[2] = scale(gp[2], g, 255);
			gp[4] = scale(gp[4], g, 255); gp[5] = scale(gp[5], g, 127); gp[6] = scale(gp[6], g, 255);
			for (k = 0; k < 4; k++) p16(lp + k * 4 + 2, scale(u16(lp + k * 4 + 2), l, 4095));
			for (k = 0; k < 8; k++) p16(cp + k * 2, scale(u16(cp + k * 2), c, 16383));
		}
	}
	if (!all(out, 1)) return 1;
	if (!all(live, 0) || memcmp(live, out, N_ALL)) { fprintf(stderr, "nxee: readback mismatch\n"); return 1; }
	return 0;
}
