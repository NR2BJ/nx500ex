/*
 * nxfocus: 라이브 뷰 버퍼에서 선명도를 잰다 (어두운 곳 AF 도우미 scripts/dark_af.sh 가 쓴다).
 *
 * 라이브 뷰: 표시용 NV12 720x480 버퍼 네 곳 (/dev/mem, nxosd, nxweb 와 같은 주소). 카메라가 번갈아 쓰므로 내용이 바뀐 뒤
 * 잠깐 그대로인 버퍼 (다 쓴 프레임) 만 골라 K 장을 화소마다 더한다. 어두운 화면은 노이즈가 선명도 값을 올리므로
 * 평균을 낸 뒤에 기울기를 잰다 (노이즈의 몫이 1/K 로 준다).
 *
 * 선명도: 평균 낸 Y 에서 d 화소 떨어진 값의 차를 제곱해 평균 (가로와 세로). d 가 1, 2, 4 인 셋 (g1, g2, g4) 과,
 * 8x8 로 묶은 뒤 이웃 묶음끼리의 차 (b8) 를 낸다. d 가 크거나 묶을수록 굵은 무늬, 흐린 상태에서도 반응하고 작으면 초점이 맞을 때만 크다.
 * b8 은 노이즈의 몫이 1/64 라 한 장으로는 노이즈만 보이는 화면 (평균 밝기 2/255) 에서도 봉우리가 바닥의 20배로 보였다.
 *
 * 초점 찾기에는 g2 나 b8 을 밝기의 제곱으로 나눈 값 (대비) 과 g1 / g4 를 쓴다. 방 밝기가 흔들리면 g 가 밝기의 제곱에 비례해 따라
 * 흔들리기 때문이다 (2026-12-05 실기: 나누기 전에는 봉우리가 둘로 보였고 나눈 뒤에는 하나의 대칭 봉우리).
 *
 * 사용:
 *   nxfocus measure [장수 8] [가로 240] [세로 160] [가운데 x 360] [가운데 y 240]
 *     출력 한 줄: n=<더한 장수> ms=<걸린 시간> bright=<평균 밝기 x10> g1=<..> g2=<..> g4=<..> b8=<..>   (g 와 b8 은 x100)
 *     장수를 못 채우면 (3초) 모은 만큼으로 계산한다. 한 장도 못 얻으면 1 로 끝난다.
 *   nxfocus dump <장수> <파일>
 *     조사용: 화면 전체 (720x480) 를 더한 값을 16비트로 파일에 쓴다 (PC 에서 지표를 비교할 때).
 *   nxfocus af [가로 240] [세로 160] [가운데 x 360] [가운데 y 240]
 *     초점 모터를 직접 옮기며 (st cap iq af mv) 가장 선명한 위치를 찾아 거기에 세운다. 렌즈 스위치가 AF 일 때만 부를 것
 *     (MF 에서 st cap iq af mv 는 촬영 서비스를 죽인다. scripts/dark_af.sh 가 확인하고 부른다).
 *     재는 영역은 둘이다: 고른 영역 (인자) 과 넓은 영역 (화면의 90%). 같은 프레임에서 같이 재고, 고른 영역이 밋밋하면 넓은 영역으로 맞춘다
 *     (2026-12-05 실기: 어두운 곳을 줌으로 당긴 장면에서 가운데 33% 는 초점을 끝에서 끝까지 옮겨도 값이 안 변했고 넓은 영역에는 봉우리가 있었다).
 *     1) 초점 범위: 한계 밖으로 가는 이동은 통째로 거부되므로 걸음을 반씩 줄여 가며 먼 끝으로, 다시 가까운 끝으로 간다
 *        (범위는 렌즈마다 다르다: 797 ~ 1480 인 것과 807 ~ 4727 인 것을 봤다).
 *     2) 거칠게: 범위의 1/16 (80 이상) 씩 올라가며 끝까지 잰다. 영역마다 g2 / 밝기^2 와 b8 / 밝기^2 가운데 더 크게 변한 쪽으로 봉우리를
 *        어림한다. 가장 큰 값이 가장 작은 값의 1.6 배가 안 되는 영역은 안 쓴다 (둘 다 그러면 실패, 처음 위치로 돌아감).
 *     3) 촘촘히: 어림 둘레를 다시 훑는다 (g1 / g4: 밝기와 무관하고 봉우리가 좁다). 걸음이 16 이하가 될 때까지 창을 좁혀 되풀이한다
 *        (좁은 렌즈는 +-84 를 12 씩 한 번, 넓은 렌즈는 36 씩 한 번 더). 이 구간에서 g1 / g4 가 1.2 배, 대비가 1.3 배도 안 변하면
 *        그 영역은 밋밋한 것 (무늬가 없는 대상) 이다.
 *     4) 그 곡선 위쪽 절반의 무게중심에 아래쪽에서 올라가 세운다.
 *     무게중심을 쓰는 이유: 화면에 작은 불빛이 있으면 초점이 맞는 자리에서 값이 오히려 꺼지고 양옆이 솟는 쌍봉이 된다 (불빛이 번지면
 *     기울기가 커짐). 가장 큰 점이나 포물선은 15 넘게 틀렸고, 무게중심은 사진으로 잰 실제 봉우리 (1021) 와 3 안이었다.
 *     출력: 잰 점마다 한 줄, 마지막 줄 "RESULT ok pos=<위치> target=.. rect=<0 고른 영역, 1 넓은 영역> ..." 또는 "RESULT fail <이유> ...".
 *     성공 0, 실패 2. 걸리는 시간: 좁은 렌즈 45초쯤, 넓은 렌즈 75초쯤.
 *
 * 근거와 수치: docs/research/2026-12-05-dark-af.md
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

static int rx0, ry0, rw, rh;            /* 고른 영역 (화면 좌표) */
/* 더하는 버퍼는 영역 둘을 다 덮는 네모 (bx0, by0, bw, bh). 영역 0 은 고른 영역, 영역 1 은 넓은 영역 (af 에서만. 화면의 90%) */
#define OW 648
#define OH 432
static int bx0, by0, bw, bh, nrect = 1, qx[2], qy[2], qw[2], qh[2];
struct raw { double bright, g[4]; };    /* g: d = 1, 2, 4 화소 차 제곱 평균, 그리고 8x8 로 묶은 뒤의 이웃 차 제곱 평균 */

/* 프레임이 바뀌었는지 보는 값. 영역이 넓어도 읽는 점의 수는 1800 개쯤으로 둔다 (넓은 영역에서 점이 많으면 버퍼 넷을 한 바퀴 도는 데
   한 프레임 시간이 넘게 걸려 "그대로인 버퍼" 를 한 장도 못 골랐다. 2026-12-05 실기: 640x400 에서 n=0) */
static unsigned hash(const unsigned char *f)
{
	unsigned h = 2166136261u; int x, y, sy = 3, sx = 7;
	while ((bw / sx) * (bh / sy) > 1800) { if (sx <= sy * 2) sx += 6; else sy += 2; }
	for (y = by0; y < by0 + bh; y += sy) for (x = bx0 + (y % sx); x < bx0 + bw; x += sx) h = (h ^ f[y * FW + x]) * 16777619u;
	return h;
}

static uint32_t *sum; static unsigned char *tmp;
static unsigned last[NLV], cand[NLV]; static int stable[NLV], fresh[NLV];

/* 영역을 정한다: 고른 영역 하나, wide 면 넓은 영역도 (고른 영역이 이미 그만큼 넓으면 하나만) */
static void set_rects(int wide)
{
	int x1, y1;
	bx0 = rx0; by0 = ry0; x1 = rx0 + rw; y1 = ry0 + rh; nrect = 1;
	if (wide && rw * rh * 10 < OW * OH * 8) {
		int ox = (FW - OW) / 2, oy = (FH - OH) / 2;
		nrect = 2;
		if (ox < bx0) bx0 = ox;
		if (oy < by0) by0 = oy;
		if (ox + OW > x1) x1 = ox + OW;
		if (oy + OH > y1) y1 = oy + OH;
		qx[1] = ox - bx0; qy[1] = oy - by0; qw[1] = OW; qh[1] = OH;
	}
	bw = x1 - bx0; bh = y1 - by0;
	qx[0] = rx0 - bx0; qy[0] = ry0 - by0; qw[0] = rw; qh[0] = rh;
}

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
	sum = calloc((size_t)bw * bh, sizeof *sum); tmp = malloc((size_t)bw * bh);
	return sum && tmp;
}

/* 더한 버퍼에서 영역 k 의 평균 밝기와 기울기. 화소 루프는 정수로만 돈다 (이 빌드는 소프트웨어 부동소수점이라 double 로 돌리면
   넓은 영역 한 번에 1초 넘게 걸렸다. 2026-12-05 실기) */
static void rect_calc(int k, int n, struct raw *o)
{
	static const int D[3] = { 1, 2, 4 };
	static uint32_t cell[(FW / 8) * (FH / 8)];
	const uint32_t *s = sum + qy[k] * bw + qx[k];
	int W = qw[k], H = qh[k], cw = W / 8, ch = H / 8, x, y, d, i, j; uint64_t a = 0; long c = 0;
	for (y = 0; y < H; y++) { const uint32_t *r = s + y * bw; uint32_t t = 0; for (x = 0; x < W; x++) t += r[x]; a += t; }
	o->bright = (double)a / ((double)W * H * n);
	for (d = 0; d < 3; d++) {
		int q = D[d];
		a = 0;
		for (y = 0; y < H - q; y++) {
			const uint32_t *r = s + y * bw, *r2 = r + q * bw;
			for (x = 0; x < W - q; x++) { int32_t v = (int32_t)r[x], dx = (int32_t)r[x + q] - v, dy = (int32_t)r2[x] - v; a += (uint32_t)(dx * dx + dy * dy); }   /* 차는 64장 x 255 이하라 제곱 둘의 합이 32비트에 든다 */
		}
		c = (long)(H - q) * (W - q);
		o->g[d] = (double)a / c / ((double)n * n);
	}
	/* 8x8 로 묶은 뒤의 기울기: 노이즈의 몫이 1/64 로 줄어 어두운 화면에서도 굵은 무늬의 초점 변화가 보인다 (거친 훑기용) */
	for (j = 0; j < ch; j++) for (i = 0; i < cw; i++) {
		uint32_t v = 0;
		for (y = 0; y < 8; y++) { const uint32_t *r = s + (j * 8 + y) * bw + i * 8; for (x = 0; x < 8; x++) v += r[x]; }
		cell[j * cw + i] = v;
	}
	a = 0; c = 0;
	for (j = 0; j < ch - 1; j++) for (i = 0; i < cw - 1; i++) {
		int64_t v = cell[j * cw + i], dx = (int64_t)cell[j * cw + i + 1] - v, dy = (int64_t)cell[(j + 1) * cw + i] - v;
		a += (uint64_t)(dx * dx + dy * dy); c++;
	}
	o->g[3] = c ? (double)a / c / (64.0 * 64.0 * n * n) : 0;
}

/* K 장을 더해 영역마다 평균 밝기와 기울기를 낸다. 돌려주는 값: 더한 장수 */
static int measure(int want, struct raw *out, int *ms)
{
	int i, x, y, n = 0; double t0 = now();
	memset(sum, 0, (size_t)bw * bh * sizeof *sum);
	for (i = 0; i < NLV; i++) { last[i] = hash(lv[i]); cand[i] = last[i]; stable[i] = 0; fresh[i] = 0; }
	while (n < want && now() - t0 < 3.0) {
		nap(4);
		for (i = 0; i < NLV && n < want; i++) {
			unsigned h = hash(lv[i]);
			if (h != cand[i]) { cand[i] = h; stable[i] = 0; fresh[i] = h != last[i]; continue; }
			if (!fresh[i]) continue;
			if (++stable[i] < 3) continue;          /* 바뀐 뒤 12 ms 넘게 그대로: 다 쓴 프레임 */
			for (y = 0; y < bh; y++) memcpy(tmp + y * bw, lv[i] + (by0 + y) * FW + bx0, bw);   /* 먼저 통째로 베낀다 (바이트 단위로 읽으면 느려서 그 사이에 바뀐다) */
			if (hash(lv[i]) != h) { cand[i] = hash(lv[i]); stable[i] = 0; continue; }           /* 베끼는 사이에 바뀌었으면 버린다 */
			for (x = 0; x < bw * bh; x++) sum[x] += tmp[x];
			last[i] = h; fresh[i] = 0; n++;
		}
	}
	if (ms) *ms = (int)((now() - t0) * 1000);
	if (n == 0) return 0;
	for (i = 0; i < nrect; i++) rect_calc(i, n, &out[i]);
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
/* c: g2 / 밝기^2 (넓은 봉우리). r: g1 / g4 (밝기와 무관하고 봉우리가 좁다. 노이즈뿐인 화면에서는 값이 거의 안 변해 밋밋한지 가리기에도 좋다).
   b: 8x8 묶음 기울기 / 밝기^2 (아주 넓은 봉우리. 걸음이 큰 거친 훑기용).
   밝기로 나눌 때 5/255 아래는 5 로 본다: 그렇게 어두우면 값의 대부분이 노이즈인데 노이즈는 밝기의 제곱을 따라 변하지 않아서,
   나누면 밝기의 작은 흔들림이 그대로 값의 흔들림이 된다 (2026-12-05 실기: 밝기 1.9 ~ 2.3 에서 1.7 배 흔들림) */
struct met { double c, r, b, bright; };
struct pt { int pos; struct met m[2]; };
static double val(const struct pt *p, int k, int which) { return which == 1 ? p->m[k].r : which == 2 ? p->m[k].b : p->m[k].c; }
static int scan_pt(struct pt *p, int frames)
{
	struct raw r[2]; int ms, k, n = measure(frames, r, &ms);
	/* 프레임이 안 바뀌거나 (새까만 화면은 내용이 그대로다) 넓은 쪽 평균 밝기가 1/255 미만이면 못 잰다. M 모드에서 ISO 를 낮게 고정하면
	   라이브 뷰가 그렇게 된다 (2026-12-05 실기: 그 상태로 재면 노이즈를 봉우리로 잘못 봤다) */
	if (n < (frames + 1) / 2 || r[nrect - 1].bright < 1.0) return 0;
	for (k = 0; k < nrect; k++) {
		double nb = r[k].bright < 5.0 ? 5.0 : r[k].bright;
		p->m[k].bright = r[k].bright; p->m[k].c = r[k].g[1] / (nb * nb) * 1000.0; p->m[k].b = r[k].g[3] / (nb * nb) * 1000.0;
		p->m[k].r = r[k].g[2] > 0 ? r[k].g[0] / r[k].g[2] : 0;
	}
	return 1;
}
/* 곡선 위쪽 절반의 무게중심. edge: 가장 큰 점이 끝점이면 -1 (아래 끝), 1 (위 끝), 아니면 0 */
static double centroid(const struct pt *p, int n, int k, int which, int *edge, double *ratio)
{
	int i, im = 0; double v, mn, mx, thr, sw = 0, sp = 0;
	mn = mx = val(&p[0], k, which);
	for (i = 1; i < n; i++) { v = val(&p[i], k, which); if (v > mx) { mx = v; im = i; } if (v < mn) mn = v; }
	thr = mn + 0.5 * (mx - mn);
	for (i = 0; i < n; i++) { v = val(&p[i], k, which); if (v > thr) { sw += v - thr; sp += (v - thr) * p[i].pos; } }
	if (edge) *edge = im == 0 ? -1 : im == n - 1 ? 1 : 0;
	if (ratio) *ratio = mn > 0 ? mx / mn : 99.0;
	return sw > 0 ? sp / sw : p[im].pos;
}
/* cur (아는 위치) 에서 target 으로. 늘 아래쪽에서 올라가 선다 (기어 유격) */
static void go_to(int cur, int target, int lo)
{
	int under = target - 48 < lo ? lo : target - 48;
	if (cur > under) { mv(under - cur); cur = under; }
	if (target - cur > 3) mv(target - cur - 3);
}

static struct pt co[MAXP], fi[MAXP];
static int g_lo, g_hi, g_pos, g_nf;        /* 초점 범위, 지금 위치 (어림), 촘촘한 훑기의 점 수 */
static double t_start;

/* est 둘레 +-hw 를 step 씩 올라가며 fi[] 에 잰다 (먼 끝 밖으로 가는 이동은 거부되므로 마지막 걸음은 끝에 맞춘다). 잰 점 수를 돌려준다 */
static int fine_scan(int est, int hw, int step, int frames)
{
	int a = est - hw, b = est + hw, nf = 0, cur;
	if (a < g_lo) a = g_lo;
	if (b > g_hi) b = g_hi;
	go_to(g_pos, a, g_lo); cur = a;
	for (;;) {
		int q, st, rem = g_hi - cur;
		if (!scan_pt(&fi[nf], frames)) break;
		if (rem < 8) { fi[nf].pos = cur; nf++; break; }                    /* 먼 끝에 닿았다 */
		st = rem < step + 8 ? rem - 3 : step;
		q = mv(st);
		if (q < 0 || (nf > 0 && q - fi[nf - 1].pos < 4)) { if (q >= 0) cur = q; break; }
		fi[nf].pos = q; cur = q + st + 3;
		printf("fine pos=%d bright=%.1f c=%.2f r=%.4f", q, fi[nf].m[0].bright, fi[nf].m[0].c, fi[nf].m[0].r);
		if (nrect == 2) printf(" | wide bright=%.1f c=%.2f r=%.4f", fi[nf].m[1].bright, fi[nf].m[1].c, fi[nf].m[1].r);
		printf("\n");
		if (++nf >= MAXP || q >= b) break;
	}
	g_pos = cur;
	return nf;
}
/* fi[] 에서 영역 k 의 봉우리. r 이 1.2 배, c 가 1.3 배도 안 변하면 0 (무늬가 없는 대상: 거친 곡선만으로 세우면 엉뚱한 끝에 서고도
   성공이라 했다. 2026-12-05 실기) */
static int fine_eval(int k, int *use_r, double *rr, double *rc, int *edge, double *est)
{
	centroid(fi, g_nf, k, 1, NULL, rr); centroid(fi, g_nf, k, 0, NULL, rc);
	*use_r = *rr >= 1.2;                                   /* r 이 밋밋하면 c 로 */
	if (!*use_r && *rc < 1.3) return 0;
	*est = centroid(fi, g_nf, k, *use_r ? 1 : 0, edge, NULL);
	return 1;
}
/* 영역 k 로 촘촘히 찾는다. 걸음이 16 이하가 될 때까지 창을 좁혀 가며 되풀이한다 (초점 범위가 넓은 렌즈는 두 번).
   alt: 영역 k 가 첫 창에서 밋밋하고 영역 alt 의 거친 추정 (alt_est) 이 같은 창 안이면 같은 점들로 영역 alt 를 본다 (-1 이면 안 한다).
   돌려주는 값: 1 성공 (*target, *rect), 0 밋밋함, -1 점을 못 잼 */
static int try_rect(int k, double est, int s1, int alt, double alt_est, int *target, int *rect, char *how, size_t hcap)
{
	int hw = s1 * 105 / 100, st, level, use_r = 0, edge = 0; double rr = 0, rc = 0, e = est;
	if (hw < 84) hw = 84;
	st = hw / 7; if (st < 12) st = 12;
	for (level = 0; level < 3; level++) {
		int tries;
		for (tries = 0; ; tries++) {
			g_nf = fine_scan((int)(e + 0.5), hw, st, 6);
			if (g_nf < 4) return -1;
			if (!fine_eval(k, &use_r, &rr, &rc, &edge, &e)) {
				printf("fine rect=%d flat r=%.2f c=%.2f (step %d)\n", k, rr, rc, st);
				if (level == 0 && tries == 0 && alt >= 0 && alt_est > fi[0].pos + hw / 4 && alt_est < fi[g_nf - 1].pos - hw / 4 &&
				    fine_eval(alt, &use_r, &rr, &rc, &edge, &e)) { k = alt; alt = -1; }
				else return 0;
			}
			printf("fine rect=%d step=%d n=%d est=%.0f edge=%d %s=%.2f (%d ms)\n", k, st, g_nf, e, edge, use_r ? "r" : "c", use_r ? rr : rc, (int)((now() - t_start) * 1000)); fflush(stdout);
			if (edge == 0 || tries >= 1) break;
			if ((edge < 0 && fi[0].pos <= g_lo + 8) || (edge > 0 && fi[g_nf - 1].pos >= g_hi - 8)) break;   /* 봉우리가 범위의 끝 */
			e = edge < 0 ? fi[0].pos - hw * 6 / 10 : fi[g_nf - 1].pos + hw * 6 / 10;                       /* 봉우리가 창의 끝: 창을 옮겨 한 번 더 */
			printf("fine window moved to %.0f\n", e);
		}
		if (edge != 0) e = edge < 0 ? fi[0].pos : fi[g_nf - 1].pos;
		if (st <= 16) break;
		hw = st * 5 / 2; if (hw < 84) hw = 84;
		st = hw / 7; if (st < 12) st = 12;
	}
	*target = (int)(e + 0.5); *rect = k;
	snprintf(how, hcap, "fine=%s%.2f edge=%d", use_r ? "r" : "c", use_r ? rr : rc, edge);
	return 1;
}
static int back_to(int p0) { int t = p0 < g_lo ? g_lo : p0 > g_hi ? g_hi : p0; go_to(g_pos, t, g_lo); return 2; }
static int do_af(void)
{
	static const int SEQ[] = { 2048, 2048, 1024, 512, 256, 128, 64, 32, 16 };
	int nc = 0, p0 = -1, i, k, s1, cur, target = 0, rect = 0, res = 0, ok[2] = { 0, 0 }; double est[2] = { 0, 0 }, ratio[2] = { 0, 0 }; char how[64] = "";
	struct pt fin;
	t_start = now();
	/* 1) 초점 범위: 큰 걸음부터 반씩 줄여 먼 끝으로, 다시 가까운 끝으로. 한계 밖으로 가는 걸음은 거부되어 제자리이므로 (렌즈에 따라 먼 쪽은
	      한계에서 멈추기도 한다) 다 돌면 한계에서 16 안쪽이다. 렌즈마다 범위가 다르다 (2026-12-05 실기: 797 ~ 1480 인 것과 799 ~ 4630 넘는 것) */
	for (i = 0; i < 9; i++) { int b = mv(SEQ[i]); if (b < 0) { printf("RESULT fail nopos\n"); return 2; } if (i == 0) p0 = b; }
	g_hi = get_pos();
	for (i = 0; i < 9; i++) mv(-SEQ[i]);
	g_lo = get_pos();
	if (g_lo < 0 || g_hi - g_lo < 64) { printf("RESULT fail nopos lo=%d hi=%d\n", g_lo, g_hi); return 2; }
	g_pos = g_lo;
	/* 2) 거칠게: 범위의 1/16 (80 이상) 씩 올라가며 끝까지 */
	s1 = (g_hi - g_lo) / 16; if (s1 < 80) s1 = 80;
	printf("range lo=%d hi=%d step=%d start=%d (%d ms)\n", g_lo, g_hi, s1, p0, (int)((now() - t_start) * 1000));
	for (cur = g_lo; nc < MAXP; ) {
		int b, st, rem = g_hi - cur;
		if (!scan_pt(&co[nc], 4)) { g_pos = cur; back_to(p0); printf("RESULT fail dark\n"); return 2; }   /* 프레임이 없거나 새까맘: 처음 위치로 */
		if (rem < 8) { co[nc].pos = cur; b = cur; st = 0; }
		else {
			st = rem < s1 + 8 ? rem - 3 : s1;
			b = mv(st);
			if (b < 0) { printf("RESULT fail nopos\n"); return 2; }
			if (nc > 0 && b - co[nc - 1].pos < 8) { cur = b; break; }      /* 앞의 이동이 안 됐다. 방금 잰 것은 같은 자리라 버린다 */
			co[nc].pos = b; cur = b + st + 3;
		}
		printf("coarse pos=%d bright=%.1f c=%.2f b=%.2f", b, co[nc].m[0].bright, co[nc].m[0].c, co[nc].m[0].b);
		if (nrect == 2) printf(" | wide bright=%.1f c=%.2f b=%.2f", co[nc].m[1].bright, co[nc].m[1].c, co[nc].m[1].b);
		printf("\n");
		nc++;
		if (st == 0) break;
	}
	g_pos = cur;
	/* 영역마다 c 와 b 가운데 더 크게 변한 쪽으로 봉우리를 어림한다. 가장 큰 값이 가장 작은 값의 1.6 배가 안 되면 그 영역은 못 쓴다 */
	for (k = 0; k < nrect; k++) {
		double rc, rb; int e;
		centroid(co, nc, k, 0, NULL, &rc); centroid(co, nc, k, 2, NULL, &rb);
		ratio[k] = rb > rc ? rb : rc; est[k] = centroid(co, nc, k, rb > rc ? 2 : 0, &e, NULL);
		ok[k] = nc >= 4 && ratio[k] >= 1.6;
		printf("coarse rect=%d n=%d est=%.0f edge=%d ratio c=%.2f b=%.2f %s (%d ms)\n", k, nc, est[k], e, rc, rb, ok[k] ? "ok" : "flat", (int)((now() - t_start) * 1000));
	}
	fflush(stdout);
	/* 3) 촘촘히: 고른 영역부터, 밋밋하면 넓은 영역으로 */
	if (ok[0]) res = try_rect(0, est[0], s1, nrect == 2 && ok[1] ? 1 : -1, est[1], &target, &rect, how, sizeof how);
	if (res == 0 && nrect == 2 && ok[1]) res = try_rect(1, est[1], s1, -1, 0, &target, &rect, how, sizeof how);
	if (res <= 0) {
		back_to(p0);
		printf("RESULT fail %s ratio=%.2f wide=%.2f ms=%d\n", res < 0 ? "fine" : "flat", ratio[0], ratio[nrect - 1], (int)((now() - t_start) * 1000));
		return 2;
	}
	if (target < g_lo) target = g_lo;
	if (target > g_hi) target = g_hi;
	/* 4) 세우고 확인 */
	{
		int under = target - 48 < g_lo ? g_lo : target - 48, t;
		if (g_pos > under) mv(under - g_pos);
		t = get_pos();                                      /* 훑는 동안의 위치는 어림이라 여기서 한 번 제대로 읽는다 */
		if (t >= 0 && target - t > 3) mv(target - t - 3);   /* 올라가는 이동은 3 쯤 더 간다 (훑을 때의 위치도 그렇게 잰 것) */
		else if (t >= 0 && target != t) mv(target - t);
	}
	i = get_pos();
	if (!scan_pt(&fin, 6)) { fin.m[rect].c = 0; fin.m[rect].r = 0; }
	printf("RESULT ok pos=%d target=%d rect=%d lo=%d hi=%d ratio=%.2f %s c=%.2f r=%.4f start=%d ms=%d\n", i, target, rect, g_lo, g_hi, ratio[rect], how,
	       fin.m[rect].c, fin.m[rect].r, p0, (int)((now() - t_start) * 1000));
	return 0;
}

int main(int argc, char **argv)
{
	int af = argc > 1 && !strcmp(argv[1], "af"), me = argc > 1 && !strcmp(argv[1], "measure"), o = af ? 2 : 3;   /* o: 가로 인자의 자리 */
	if (argc == 4 && !strcmp(argv[1], "dump")) {
		/* 조사용: 화면 전체를 <장수> 장 더해 16비트 (720x480, 작은 끝 먼저) 로 파일에 쓴다 */
		int want = atoi(argv[2]), n, ms, x; struct raw r[2]; FILE *f; uint16_t *o16;
		rw = FW; rh = FH; rx0 = 0; ry0 = 0; set_rects(0);
		if (want < 1) want = 1;
		if (want > 64) want = 64;
		if (!lv_open()) return 1;
		n = measure(want, r, &ms);
		if (n == 0) { printf("n=0\n"); return 1; }
		o16 = malloc(FW * FH * 2); f = fopen(argv[3], "wb");
		if (!o16 || !f) { perror(argv[3]); return 1; }
		for (x = 0; x < FW * FH; x++) o16[x] = (uint16_t)sum[x];
		fwrite(o16, 2, FW * FH, f); fclose(f);
		printf("n=%d ms=%d bright=%d\n", n, ms, (int)(r[0].bright * 10 + 0.5));
		return 0;
	}
	if (!af && !me) { fprintf(stderr, "usage: nxfocus measure [frames] [w] [h] [cx] [cy] | af [w] [h] [cx] [cy] | dump <frames> <file>\n"); return 1; }
	rw = argc > o ? atoi(argv[o]) : 240; rh = argc > o + 1 ? atoi(argv[o + 1]) : 160;
	rx0 = (argc > o + 2 ? atoi(argv[o + 2]) : FW / 2) - rw / 2; ry0 = (argc > o + 3 ? atoi(argv[o + 3]) : FH / 2) - rh / 2;
	if (rw < 16 || rh < 16 || rx0 < 0 || ry0 < 0 || rx0 + rw > FW || ry0 + rh > FH) { fprintf(stderr, "nxfocus: bad region\n"); return 1; }
	set_rects(af);
	if (!lv_open()) return 1;
	if (af) return do_af();
	{
		int want = argc > 2 ? atoi(argv[2]) : 8, n, ms; struct raw r[2];
		if (want < 1) want = 1;
		if (want > 64) want = 64;
		n = measure(want, r, &ms);
		if (n == 0) { printf("n=0\n"); return 1; }
		printf("n=%d ms=%d bright=%d g1=%d g2=%d g4=%d b8=%d\n", n, ms, (int)(r[0].bright * 10 + 0.5), (int)(r[0].g[0] * 100 + 0.5), (int)(r[0].g[1] * 100 + 0.5),
		       (int)(r[0].g[2] * 100 + 0.5), (int)(r[0].g[3] * 100 + 0.5));
	}
	return 0;
}
