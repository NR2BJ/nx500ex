/*
 * nxcc: 기반 색 (scripts/base.sh color) 의 도우미. 색 처리 로더가 읽는 color.txt 를 만들어 두고 계속 맞춰 준다.
 *
 * 왜 필요한가: color.txt 는 키 31개 (CC 두 벌 18, R2Y 9, SE 4) 를 전부 넣어야 한다 (로더가 빈 자리를 초기화하지 않는다).
 * 그런데 CC 는 카메라가 화이트 밸런스와 픽처 위저드에 따라 그때그때 계산한다 (백열등, 자동, 태양광에서 첫 줄 둘째 값이 113, 125, 174.
 * 2026-12-03 실기). 고정 값을 적으면 다른 광원에서 색이 틀어진다. 라이브 뷰용 레지스터 블록의 CC 는 로더의 영향을 받지 않고
 * 정지 사진의 CC 와 같은 값을 따라가므로 (같은 날 실기: 태양광, 백열등은 같고 자동과 비비드는 3 이내),
 * 그것을 읽어 CC 자리에 적고 R2Y 와 SE 만 프로필의 값으로 적는다.
 *
 * 사용: nxcc <프로필 파일> <만들 color.txt> [주기 ms, 기본 1500]
 *   프로필 파일: R2Y_MAT_00..22 와 SE_MAT_00..11 의 "키 값" 쌍 (빠진 것은 순정 값). 한 번만 읽는다.
 *   처음 한 번 바로 쓰고, 그 뒤로는 CC 가 적어 둔 값에서 3 이상 벗어났을 때만 다시 쓴다 (값이 장마다 1~2 흔들린다. 카드 쓰기를 줄임).
 *   파일은 길이가 늘 같게 (값마다 6칸) 만들어 제자리에 한 번에 덮어쓴다: 찍는 순간과 겹쳐도 반쯤 잘린 파일이 읽히지 않는다.
 *   nxcc once <프로필 파일> <만들 color.txt>   한 번만 쓰고 끝낸다.
 *
 * 근거: docs/research/2026-12-03-ipc-loader-field-test.md 3장, 7장. 주소는 펌웨어 1.12 (DRIMeV) 의 것.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>

#define LV_CC_ADDR 0xbb71d200u      /* 라이브 뷰 블록 0xbb71b300 + 0x1f00: 16비트 칸 20개 (H 9개, 빈 칸, L 9개, 빈 칸). 값은 아래 11비트 부호 */

static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }

static int r2y[9] = { 77, 150, 29, -48, -95, 143, 143, -120, -23 };   /* 순정 */
static int se[4] = { 128, 0, 0, 128 };
static const char *IJ[9] = { "00", "01", "02", "10", "11", "12", "20", "21", "22" };
static const char *SE_IJ[4] = { "00", "01", "10", "11" };

static int sx11(unsigned v) { v &= 0x7ff; return v >= 0x400 ? (int)v - 0x800 : (int)v; }

static void profile_load(const char *path)
{
	char key[40]; int val, i;
	FILE *f = fopen(path, "r");
	if (!f) { perror(path); exit(1); }
	while (fscanf(f, "%39s %d", key, &val) == 2) {
		if (val < -1024 || val > 1023) continue;
		for (i = 0; i < 9; i++) if (!strncmp(key, "R2Y_MAT_", 8) && !strcmp(key + 8, IJ[i])) r2y[i] = val;
		for (i = 0; i < 4; i++) if (!strncmp(key, "SE_MAT_", 7) && !strcmp(key + 7, SE_IJ[i])) se[i] = val;
	}
	fclose(f);
}

/* CC 를 읽는다. 값이 말이 안 되면 (전부 0, 첫 열이 1.0 근처가 아님) 0 을 돌려준다 */
static int cc_read(const volatile uint16_t *reg, int *h, int *l)
{
	int i;
	for (i = 0; i < 9; i++) { h[i] = sx11(reg[i]); l[i] = sx11(reg[10 + i]); }
	for (i = 0; i < 9; i += 3) if (h[i] < 96 || h[i] > 160 || l[i] < 96 || l[i] > 160) return 0;
	return 1;
}

static int file_write(const char *path, const int *h, const int *l)
{
	char buf[1024]; int n = 0, i, fd;
	for (i = 0; i < 9; i++) n += snprintf(buf + n, sizeof buf - n, "CC_RGBL_MAT_%s %6d\n", IJ[i], l[i]);
	for (i = 0; i < 9; i++) n += snprintf(buf + n, sizeof buf - n, "CC_RGBH_MAT_%s %6d\n", IJ[i], h[i]);
	for (i = 0; i < 9; i++) n += snprintf(buf + n, sizeof buf - n, "R2Y_MAT_%s %6d\n", IJ[i], r2y[i]);
	for (i = 0; i < 4; i++) n += snprintf(buf + n, sizeof buf - n, "SE_MAT_%s %6d\n", SE_IJ[i], se[i]);
	fd = open(path, O_WRONLY | O_CREAT, 0644);      /* 자르지 않는다: 길이가 늘 같다 */
	if (fd < 0) { perror(path); return 0; }
	if (pwrite(fd, buf, (size_t)n, 0) != n) { perror("write"); close(fd); return 0; }
	if (ftruncate(fd, n) < 0) { /* 예전에 더 긴 파일이 있었을 때만 뜻이 있다 */ }
	fsync(fd); close(fd);
	return 1;
}

int main(int argc, char **argv)
{
	int once = argc > 1 && !strcmp(argv[1], "once"), a = once ? 2 : 1;
	int h[9], l[9], wh[9], wl[9], have = 0, i, fd, period;
	long pg = sysconf(_SC_PAGESIZE);
	unsigned base = LV_CC_ADDR & ~((unsigned)pg - 1);
	void *m;
	const volatile uint16_t *reg;
	if (argc < a + 2) { fprintf(stderr, "usage: nxcc [once] <profile> <color.txt> [period ms]\n"); return 2; }
	period = argc > a + 2 ? atoi(argv[a + 2]) : 1500;
	if (period < 200) period = 200;
	profile_load(argv[a]);
	fd = open("/dev/mem", O_RDONLY | O_SYNC);
	if (fd < 0) { perror("/dev/mem"); return 1; }
	m = mmap(0, (size_t)pg * 2, PROT_READ, MAP_SHARED, fd, (off_t)base);
	if (m == MAP_FAILED) { perror("mmap"); return 1; }
	reg = (const volatile uint16_t *)((const char *)m + (LV_CC_ADDR - base));
	signal(SIGTERM, on_sig); signal(SIGINT, on_sig); signal(SIGHUP, SIG_IGN);
	while (!stop) {
		if (cc_read(reg, h, l)) {
			int far = !have;
			for (i = 0; i < 9 && !far; i++) if (abs(h[i] - wh[i]) > 2 || abs(l[i] - wl[i]) > 2) far = 1;
			if (far && file_write(argv[a + 1], h, l)) { memcpy(wh, h, sizeof h); memcpy(wl, l, sizeof l); have = 1; }
		}
		if (once) return have ? 0 : 1;
		usleep((useconds_t)period * 1000);
	}
	return 0;
}
