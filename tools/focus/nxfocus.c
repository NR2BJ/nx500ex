/*
 * nxfocus: 라이브 뷰 버퍼에서 선명도를 잰다 (어두운 곳 AF 도우미 scripts/dark_af.sh 가 쓴다).
 *
 * 라이브 뷰: 표시용 NV12 720x480 버퍼 네 곳 (/dev/mem, nxosd, nxweb 와 같은 주소). 카메라가 번갈아 쓰므로 내용이 바뀐 뒤
 * 잠깐 그대로인 버퍼 (다 쓴 프레임) 만 골라 K 장을 화소마다 더한다. 어두운 화면은 노이즈가 선명도 값을 올리므로
 * 평균을 낸 뒤에 기울기를 잰다 (노이즈의 몫이 1/K 로 준다).
 *
 * 선명도: 평균 낸 Y 에서 d 화소 떨어진 값의 차를 제곱해 평균 (가로와 세로). d 가 1, 2, 4 인 셋을 낸다
 * (d 가 크면 굵은 무늬, 흐린 상태에서도 반응. 작으면 초점이 맞을 때만 큼).
 *
 * 초점 찾기에는 g2 를 밝기의 제곱으로 나눈 값 (대비) 을 쓴다. 방 밝기가 흔들리면 g 가 밝기의 제곱에 비례해 따라 흔들리기 때문이다
 * (2026-12-05 실기: 나누기 전에는 봉우리가 둘로 보였고 나눈 뒤에는 하나의 대칭 봉우리).
 *
 * 사용:
 *   nxfocus measure [장수 8] [가로 240] [세로 160] [가운데 x 360] [가운데 y 240]
 *     출력 한 줄: n=<더한 장수> ms=<걸린 시간> bright=<평균 밝기 x10> g1=<..> g2=<..> g4=<..>   (g 는 x100)
 *     장수를 못 채우면 (3초) 모은 만큼으로 계산한다. 한 장도 못 얻으면 1 로 끝난다.
 *   nxfocus af [가로 240] [세로 160] [가운데 x 360] [가운데 y 240]
 *     초점 모터를 직접 옮기며 (st cap iq af mv) 대비가 가장 큰 위치를 찾아 거기에 세운다. 렌즈 스위치가 AF 일 때만 부를 것
 *     (MF 에서 st cap iq af mv 는 촬영 서비스를 죽인다. scripts/dark_af.sh 가 확인하고 부른다).
 *     1) 가까운 끝 찾기: 한계 밖으로 가는 이동은 통째로 거부되므로 걸음을 반씩 줄여 가며 내려간다 (먼 끝은 한계에서 멈춘다).
 *     2) 거칠게: 80 씩 올라가며 끝까지 잰다 (대비 = g2 / 밝기^2). 가장 큰 값이 가장 작은 값의 1.6 배가 안 되면 실패 (처음 위치로 돌아감).
 *     3) 촘촘히: 거친 곡선의 무게중심 둘레 +-84 를 12 씩 (g1 / g4: 밝기와 무관하고 봉우리가 좁다). 이 구간에서 g1 / g4 가 1.2 배,
 *        대비가 1.3 배도 안 변하면 실패 (무늬가 없는 대상).
 *     4) 그 곡선 위쪽 절반의 무게중심에 아래쪽에서 올라가 세운다.
 *     무게중심을 쓰는 이유: 화면에 작은 불빛이 있으면 초점이 맞는 자리에서 값이 오히려 꺼지고 양옆이 솟는 쌍봉이 된다 (불빛이 번지면
 *     기울기가 커짐). 가장 큰 점이나 포물선은 15 넘게 틀렸고, 무게중심은 사진으로 잰 실제 봉우리 (1021) 와 3 안이었다.
 *     출력: 잰 점마다 한 줄, 마지막 줄 "RESULT ok pos=<위치> ..." 또는 "RESULT fail <이유> ...". 성공 0, 실패 2.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/mman.h>

#define FW 720
#define FH 480
#define NLV 4
static const off_t LV_ADDR[NLV] = { 0xbbaea500, 0xbbb68e00, 0xbbbe7700, 0xbba6bc00 };
static unsigned char *lv[NLV];

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static void nap(int ms) { struct timespec t = { 0, ms * 1000000L }; nanosleep(&t, NULL); }

static int rx0, ry0, rw, rh;
static unsigned hash(const unsigned char *f)
{
	unsigned h = 2166136261u; int x, y;
	for (y = ry0; y < ry0 + rh; y += 3) for (x = rx0 + (y % 7); x < rx0 + rw; x += 7) h = (h ^ f[y * FW + x]) * 16777619u;
	return h;
}

static uint32_t *sum; static unsigned char *tmp;
static unsigned last[NLV], cand[NLV]; static int stable[NLV], fresh[NLV];

static int lv_open(void)
{
	int i, fd = open("/dev/mem", O_RDONLY | O_SYNC);
	if (fd < 0) { perror("/dev/mem"); return 0; }
	for (i = 0; i < NLV; i++) {
		off_t pa = LV_ADDR[i] & ~(off_t)4095;
		void *p = mmap(NULL, FW * FH + 8192, PROT_READ, MAP_SHARED, fd, pa);
		if (p == MAP_FAILED) { perror("mmap"); return 0; }
		lv[i] = (unsigned char *)p + (LV_ADDR[i] - pa);
	}
	sum = calloc((size_t)rw * rh, sizeof *sum); tmp = malloc((size_t)rw * rh);
	return sum && tmp;
}

/* K 장을 더해 평균 밝기와 기울기 (d = 1, 2, 4) 를 낸다. 돌려주는 값: 더한 장수 */
static int measure(int want, double *bright, double g[3], int *ms)
{
	static const int D[3] = { 1, 2, 4 };
	int i, x, y, d, n = 0; double t0 = now(), b = 0;
	memset(sum, 0, (size_t)rw * rh * sizeof *sum);
	for (i = 0; i < NLV; i++) { last[i] = hash(lv[i]); cand[i] = last[i]; stable[i] = 0; fresh[i] = 0; }
	while (n < want && now() - t0 < 3.0) {
		nap(4);
		for (i = 0; i < NLV && n < want; i++) {
			unsigned h = hash(lv[i]);
			if (h != cand[i]) { cand[i] = h; stable[i] = 0; fresh[i] = h != last[i]; continue; }
			if (!fresh[i]) continue;
			if (++stable[i] < 3) continue;          /* 바뀐 뒤 12 ms 넘게 그대로: 다 쓴 프레임 */
			for (y = 0; y < rh; y++) memcpy(tmp + y * rw, lv[i] + (ry0 + y) * FW + rx0, rw);   /* 먼저 통째로 베낀다 (바이트 단위로 읽으면 느려서 그 사이에 바뀐다) */
			if (hash(lv[i]) != h) { cand[i] = hash(lv[i]); stable[i] = 0; continue; }           /* 베끼는 사이에 바뀌었으면 버린다 */
			for (x = 0; x < rw * rh; x++) sum[x] += tmp[x];
			last[i] = h; fresh[i] = 0; n++;
		}
	}
	if (ms) *ms = (int)((now() - t0) * 1000);
	if (n == 0) return 0;
	for (x = 0; x < rw * rh; x++) b += sum[x];
	*bright = b / ((double)rw * rh * n);
	for (d = 0; d < 3; d++) {
		double a = 0; long c = 0; int k = D[d];
		for (y = 0; y < rh - k; y++) for (x = 0; x < rw - k; x++) {
			double v = sum[y * rw + x], dx = sum[y * rw + x + k] - v, dy = sum[(y + k) * rw + x] - v;
			a += dx * dx + dy * dy; c++;
		}
		g[d] = a / c / ((double)n * n);
	}
	return n;
}

/* ---- 초점 모터 (st cap iq af) ----
 * st cap iq af mv 255 <걸음> 255 는 "cur_pos <옮기기 전> tar_pos <목표>" 를 찍고 0.35초쯤 걸린다. st cap iq af pos 는 0.57초라
 * 훑는 동안에는 쓰지 않고, 다음 이동이 찍는 cur_pos 로 방금 잰 점의 위치를 안다 (2026-12-05 실기).
 * 가까운 쪽 한계 밖으로 가는 이동은 통째로 거부되고 (제자리), 먼 쪽은 한계에서 멈춘다. 올라가는 이동은 3 쯤 더 간다. */
static int st_out(const char *cmd, char *buf, size_t cap)
{
	FILE *f = popen(cmd, "r"); size_t n, k;
	if (!f) return 0;
	n = fread(buf, 1, cap - 1, f); pclose(f);
	for (k = 0; k < n; k++) if (!buf[k]) buf[k] = ' ';
	buf[n] = 0;
	return 1;
}
static int num_after(const char *buf, const char *key)
{
	const char *q = strstr(buf, key);
	if (!q) return -1;
	q += strlen(key);
	while (*q == ' ' || *q == ':') q++;
	return atoi(q);
}
static int get_pos(void) { char b[256]; return st_out("st cap iq af pos 2>/dev/null", b, sizeof b) ? num_after(b, "fcs_pos") : -1; }
/* d 만큼 옮기라고 하고, 옮기기 전의 위치를 돌려준다 (-1 은 실패) */
static int mv(int d)
{
	char cmd[96], b[256]; int cur;
	snprintf(cmd, sizeof cmd, "st cap iq af mv 255 %d 255 2>/dev/null", d);
	if (!st_out(cmd, b, sizeof b)) return -1;
	cur = num_after(b, "cur_pos");
	nap(150);
	return cur;
}
#define MAXP 64
struct pt { int pos; double c, r, bright; };
/* c: g2 / 밝기^2 (거친 훑기용, 넓은 봉우리). r: g1 / g4 (촘촘한 훑기용. 밝기와 무관하고 봉우리가 좁다) */
static int scan_pt(struct pt *p, int frames)
{
	double b, g[3]; int ms, n = measure(frames, &b, g, &ms);
	/* 프레임이 안 바뀌거나 (새까만 화면은 내용이 그대로다) 평균 밝기가 2/255 미만이면 못 잰다. M 모드에서 ISO 를 낮게 고정하면
	   라이브 뷰가 그렇게 된다 (2026-12-05 실기: 그 상태로 재면 노이즈를 봉우리로 잘못 봤다) */
	if (n < (frames + 1) / 2 || b < 2.0 || g[2] <= 0) return 0;
	p->bright = b; p->c = g[1] / (b * b) * 1000.0; p->r = g[0] / g[2];
	return 1;
}
/* 곡선 위쪽 절반의 무게중심. edge: 가장 큰 점이 끝점이면 -1 (아래 끝), 1 (위 끝), 아니면 0 */
static double centroid(const struct pt *p, int n, int use_r, int *edge, double *ratio)
{
	int i, im = 0; double v, mn, mx, thr, sw = 0, sp = 0;
	mn = mx = use_r ? p[0].r : p[0].c;
	for (i = 1; i < n; i++) { v = use_r ? p[i].r : p[i].c; if (v > mx) { mx = v; im = i; } if (v < mn) mn = v; }
	thr = mn + 0.5 * (mx - mn);
	for (i = 0; i < n; i++) { v = use_r ? p[i].r : p[i].c; if (v > thr) { sw += v - thr; sp += (v - thr) * p[i].pos; } }
	*edge = im == 0 ? -1 : im == n - 1 ? 1 : 0;
	if (ratio) *ratio = mn > 0 ? mx / mn : 99.0;
	return sw > 0 ? sp / sw : p[im].pos;
}
/* cur (아는 위치) 에서 target 으로. 늘 아래쪽에서 올라가 선다 (기어 유격) */
static void go_to(int cur, int target, int lo)
{
	int under = target - 48 < lo ? lo : target - 48;
	if (cur > under) { mv(under - cur); cur = under; }
	if (target != cur) mv(target - cur);
}
static int do_af(void)
{
	static const int DOWN[] = { 512, 512, 512, 256, 128, 64, 32, 16 };
	struct pt co[MAXP], fi[MAXP], fin; int nc = 0, nf = 0, p0 = -1, pos, lo, hi, i, edge, target, tries, use_r; double est, ratio, rr = 0, rc = 0, t0 = now();
	/* 1) 가까운 끝: 큰 걸음부터 반씩 줄여 내려간다. 한계 밖으로 가는 걸음은 거부되어 제자리이므로 다 돌면 한계에서 16 안쪽이다 */
	for (i = 0; i < 8; i++) { int b = mv(-DOWN[i]); if (b < 0) { printf("RESULT fail nopos\n"); return 2; } if (i == 0) p0 = b; }
	/* 2) 거칠게: 80 씩 올라가며 끝까지 */
	for (;;) {
		int b;
		if (!scan_pt(&co[nc], 4)) { b = get_pos(); if (b >= 0 && b != p0) mv(p0 - b); printf("RESULT fail dark\n"); return 2; }   /* 프레임이 없거나 새까맘: 처음 위치로 */
		b = mv(80);
		if (b < 0) { printf("RESULT fail nopos\n"); return 2; }
		if (nc > 0 && b - co[nc - 1].pos < 8) break;       /* 앞의 이동이 안 됐다: 먼 끝. 방금 잰 것은 같은 자리라 버린다 */
		co[nc].pos = b; printf("coarse pos=%d bright=%.1f c=%.2f\n", b, co[nc].bright, co[nc].c);
		if (++nc >= MAXP) break;
	}
	lo = co[0].pos; hi = co[nc - 1].pos; pos = hi;
	est = centroid(co, nc, 0, &edge, &ratio);
	printf("coarse n=%d lo=%d hi=%d est=%.0f edge=%d ratio=%.2f (%d ms)\n", nc, lo, hi, est, edge, ratio, (int)((now() - t0) * 1000)); fflush(stdout);
	if (nc < 4 || ratio < 1.6) { go_to(pos, p0 < lo ? lo : p0 > hi ? hi : p0, lo); printf("RESULT fail flat ratio=%.2f ms=%d\n", ratio, (int)((now() - t0) * 1000)); return 2; }
	/* 3) 촘촘히: 무게중심 둘레 +-84 를 12 씩 (봉우리가 창의 끝에 걸리면 창을 옮겨 한 번 더) */
	for (tries = 0; ; tries++) {
		int a = (int)est - 84, b = (int)est + 84, e2;
		if (a < lo) a = lo;
		if (b > hi) b = hi;
		go_to(pos, a, lo); nf = 0;
		for (;;) {
			int q;
			if (!scan_pt(&fi[nf], 6)) break;
			q = mv(12);
			if (q < 0 || (nf > 0 && q - fi[nf - 1].pos < 4)) { pos = q < 0 ? b : q; break; }
			fi[nf].pos = q; pos = q + 12; printf("fine pos=%d bright=%.1f c=%.2f r=%.4f\n", q, fi[nf].bright, fi[nf].c, fi[nf].r);
			if (++nf >= MAXP || q >= b) break;
		}
		if (nf < 4) { go_to(pos, p0 < lo ? lo : p0 > hi ? hi : p0, lo); printf("RESULT fail fine\n"); return 2; }
		centroid(fi, nf, 1, &e2, &rr); centroid(fi, nf, 0, &e2, &rc);
		use_r = rr >= 1.2;                                  /* r 이 밋밋하면 c 로 */
		if (!use_r && rc < 1.3) {
			/* 촘촘한 구간 안에서 봉우리가 안 보인다: 무늬가 없는 대상. 거친 곡선만으로 세우면 엉뚱한 끝에 서고도 성공이라 했다 (2026-12-05 실기) */
			go_to(pos, p0 < lo ? lo : p0 > hi ? hi : p0, lo);
			printf("RESULT fail flat ratio=%.2f fine_r=%.2f fine_c=%.2f ms=%d\n", ratio, rr, rc, (int)((now() - t0) * 1000)); return 2;
		}
		est = centroid(fi, nf, use_r, &edge, NULL);
		if (edge == 0 || tries >= 1) break;
		if ((edge < 0 && fi[0].pos <= lo + 8) || (edge > 0 && fi[nf - 1].pos >= hi - 8)) break;   /* 봉우리가 범위의 끝 */
		est = edge < 0 ? fi[0].pos - 50 : fi[nf - 1].pos + 50;
		printf("fine window moved to %.0f\n", est);
	}
	if (edge != 0) est = edge < 0 ? fi[0].pos : fi[nf - 1].pos;
	target = (int)(est + 0.5);
	if (target < lo) target = lo;
	if (target > hi) target = hi;
	/* 4) 세우고 확인 */
	{
		int under = target - 48 < lo ? lo : target - 48, t;
		if (pos > under) mv(under - pos);
		t = get_pos();                                      /* 훑는 동안의 위치는 어림이라 여기서 한 번 제대로 읽는다 */
		if (t >= 0 && target - t > 3) mv(target - t - 3);   /* 올라가는 이동은 3 쯤 더 간다 (훑을 때의 위치도 그렇게 잰 것) */
		else if (t >= 0 && target != t) mv(target - t);
	}
	pos = get_pos();
	if (!scan_pt(&fin, 6)) { fin.c = 0; fin.r = 0; }
	printf("RESULT ok pos=%d target=%d lo=%d hi=%d ratio=%.2f fine=%s%.2f c=%.2f r=%.4f edge=%d start=%d ms=%d\n", pos, target, lo, hi, ratio, use_r ? "r" : "c", use_r ? rr : rc, fin.c, fin.r, edge, p0, (int)((now() - t0) * 1000));
	return 0;
}

int main(int argc, char **argv)
{
	int af = argc > 1 && !strcmp(argv[1], "af"), me = argc > 1 && !strcmp(argv[1], "measure"), o = af ? 2 : 3;   /* o: 가로 인자의 자리 */
	if (!af && !me) { fprintf(stderr, "usage: nxfocus measure [frames] [w] [h] [cx] [cy] | af [w] [h] [cx] [cy]\n"); return 1; }
	rw = argc > o ? atoi(argv[o]) : 240; rh = argc > o + 1 ? atoi(argv[o + 1]) : 160;
	rx0 = (argc > o + 2 ? atoi(argv[o + 2]) : FW / 2) - rw / 2; ry0 = (argc > o + 3 ? atoi(argv[o + 3]) : FH / 2) - rh / 2;
	if (rw < 16 || rh < 16 || rx0 < 0 || ry0 < 0 || rx0 + rw > FW || ry0 + rh > FH) { fprintf(stderr, "nxfocus: bad region\n"); return 1; }
	if (!lv_open()) return 1;
	if (af) return do_af();
	{
		int want = argc > 2 ? atoi(argv[2]) : 8, n, ms; double b, g[3];
		if (want < 1) want = 1;
		if (want > 64) want = 64;
		n = measure(want, &b, g, &ms);
		if (n == 0) { printf("n=0\n"); return 1; }
		printf("n=%d ms=%d bright=%d g1=%d g2=%d g4=%d\n", n, ms, (int)(b * 10 + 0.5), (int)(g[0] * 100 + 0.5), (int)(g[1] * 100 + 0.5), (int)(g[2] * 100 + 0.5));
	}
	return 0;
}
