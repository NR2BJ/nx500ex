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
 *     멈추지 않고 훑는다: st 명령 한 번이 0.35 ~ 0.8초라 "옮기고 멈춰서 재기" 를 60번 하던 판은 75초가 걸렸다. 모터 명령의 셋째 인자가
 *     속도 (초당 100 x 값) 라서, 느린 속도로 긴 이동을 걸어 놓고 그동안 프레임을 계속 재서 프레임의 시각으로 위치를 셈한다.
 *     1) 초점 범위: 처음에는 큰 걸음부터 반씩 줄여 가며 양쪽 끝을 찾고 (11초) /tmp 에 적어 둔다. 다음부터는 맞는지만 본다.
 *     2) 빠르게: 가까운 끝에서 먼 끝까지 한 번의 이동으로 3.5초쯤에 훑으며 한 장씩 잰다. 영역마다 g2 / 밝기^2 와 b8 / 밝기^2 가운데
 *        더 크게 변한 쪽으로 봉우리를 어림한다. 가장 큰 값이 가장 작은 값의 1.6 배가 안 되는 영역은 안 쓴다 (둘 다 그러면 실패, 처음 위치로).
 *     3) 촘촘히: 어림 둘레 +-110 을 초당 100 걸음으로 올라가며 한 번, 내려가며 한 번 훑는다 (3장씩 더해 g1 / g4). 프레임은 0.05 ~ 0.1초
 *        늦게 보여서 두 방향의 봉우리가 서로 반대로 밀리므로 둘의 평균을 쓴다. g1 / g4 가 1.2 배, 대비가 1.3 배도 안 변하면
 *        그 영역은 밋밋한 것 (무늬가 없는 대상) 이다.
 *     4) 그 자리에 아래쪽에서 올라가 세우고 위치를 읽어 확인한다.
 *     봉우리는 곡선 위쪽 절반의 무게중심으로 잡는다: 화면에 작은 불빛이 있으면 초점이 맞는 자리에서 값이 오히려 꺼지고 양옆이 솟는
 *     쌍봉이 된다 (불빛이 번지면 기울기가 커짐). 가장 큰 점이나 포물선은 15 넘게 틀렸고, 무게중심은 사진으로 잰 실제 봉우리와 3 안이었다.
 *     출력: 단계마다 한 줄, 마지막 줄 "RESULT ok pos=<위치> target=.. rect=<0 고른 영역, 1 넓은 영역> ..." 또는 "RESULT fail <이유> ...".
 *     성공 0, 실패 2. 걸리는 시간: 처음 27초쯤, 범위를 적어 둔 뒤로는 19초쯤. NXFOCUS_DEBUG 를 주면 빠른 훑기의 점을 다 찍는다.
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
#include <sys/wait.h>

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

static uint16_t *sum; static unsigned char *tmp;   /* 더한 값은 64장 x 255 이하라 16비트에 든다 (버퍼가 작을수록 빠르다) */
static double m_tmean;                 /* measure 가 더한 프레임들을 베낀 시각의 평균 */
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
   넓은 영역 한 번에 1초 넘게 걸렸다. 2026-12-05 실기). calc_mask: 낼 값 (1 g1, 2 g2, 4 g4, 8 b8). 움직이며 한 장씩 잴 때는 계산이
   프레임 간격보다 길면 프레임을 놓치므로 필요한 것만 내고, 넓은 영역은 줄을 하나 걸러 본다 */
static int calc_mask = 15;
static void rect_calc(int k, int n, struct raw *o)
{
	static uint32_t cell[(FW / 8) * (FH / 8)];
	const uint16_t *s = sum + qy[k] * bw + qx[k];
	int W = qw[k], H = qh[k], cw = W / 8, ch = H / 8, x, y, i, j, ys = (long)W * H > 100000 ? 3 : 1;   /* 걸러 볼 때는 홀수 간격으로 (짝수 간격은 줄의 짝홀 한쪽만 보게 된다) */
	uint64_t a = 0, a1 = 0, a2 = 0, a4 = 0; long c = 0, rows = 0;
	/* 8x8 묶음의 합 (밝기도 여기서) */
	for (j = 0; j < ch; j++) for (i = 0; i < cw; i++) {
		uint32_t v = 0;
		for (y = 0; y < 8; y++) { const uint16_t *r = s + (j * 8 + y) * bw + i * 8; for (x = 0; x < 8; x++) v += r[x]; }
		cell[j * cw + i] = v; a += v;
	}
	o->bright = cw * ch ? (double)a / ((double)cw * ch * 64 * n) : 0;
	o->g[0] = o->g[1] = o->g[2] = o->g[3] = 0;
	if (calc_mask & 7) {
		for (y = 0; y < H - 4; y += ys) {
			const uint16_t *r = s + y * bw; rows++;
			for (x = 0; x < W - 4; x++) {
				int32_t v = r[x], dx, dy;      /* 차는 64장 x 255 이하라 제곱 둘의 합이 32비트에 든다 */
				if (calc_mask & 1) { dx = r[x + 1] - v; dy = r[x + bw] - v; a1 += (uint32_t)(dx * dx + dy * dy); }
				if (calc_mask & 2) { dx = r[x + 2] - v; dy = r[x + 2 * bw] - v; a2 += (uint32_t)(dx * dx + dy * dy); }
				if (calc_mask & 4) { dx = r[x + 4] - v; dy = r[x + 4 * bw] - v; a4 += (uint32_t)(dx * dx + dy * dy); }
			}
		}
		c = rows * (W - 4);
		if (c > 0) { o->g[0] = (double)a1 / c / ((double)n * n); o->g[1] = (double)a2 / c / ((double)n * n); o->g[2] = (double)a4 / c / ((double)n * n); }
	}
	/* 8x8 로 묶은 뒤의 기울기: 노이즈의 몫이 1/64 로 줄어 어두운 화면에서도 굵은 무늬의 초점 변화가 보인다 (빠른 훑기용) */
	if (calc_mask & 8) {
		a = 0; c = 0;
		for (j = 0; j < ch - 1; j++) for (i = 0; i < cw - 1; i++) {
			int64_t v = cell[j * cw + i], dx = (int64_t)cell[j * cw + i + 1] - v, dy = (int64_t)cell[(j + 1) * cw + i] - v;
			a += (uint64_t)(dx * dx + dy * dy); c++;
		}
		o->g[3] = c ? (double)a / c / (64.0 * 64.0 * n * n) : 0;
	}
}

/* K 장을 더해 영역마다 평균 밝기와 기울기를 낸다. 돌려주는 값: 더한 장수 */
static int measure(int want, struct raw *out, int *ms)
{
	int i, x, y, n = 0; double t0 = now(), ts = 0;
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
			last[i] = h; fresh[i] = 0; n++; ts += now();
		}
	}
	if (ms) *ms = (int)((now() - t0) * 1000);
	if (n == 0) return 0;
	m_tmean = ts / n;
	for (i = 0; i < nrect; i++) rect_calc(i, n, &out[i]);
	return n;
}

/* ---- 초점 모터 (st cap iq af) ----
 * st cap iq af mv 255 <걸음> <속도> 는 "cur_pos <옮기기 전> tar_pos <목표>" 를 찍는다. 2026-12-05 실기:
 *   - st 명령은 무엇이든 한 번에 0.35 ~ 0.8초가 든다 (st 가 뜨는 시간. st cap iq af pos 도, 도움말도 같다). 모터 자체는 빠르다
 *     (속도 255 로 3000 걸음이 0.1초 남짓). 그래서 "조금 옮기고 멈춰서 재기" 를 되풀이하면 st 호출 수만큼 느리다 (한 번 찾는 데 75초였다).
 *   - 셋째 인자가 속도다: 1 ~ 48 은 초당 100 x 속도 걸음으로 고르게 움직이고 (1, 2, 3, 4, 6, 8, 12 에서 잼), 255 는 가장 빠르게.
 *     64, 100 은 안 움직였다. 명령은 움직임이 끝나기를 기다리지 않고 돌아오며, 움직임은 명령이 돌아온 때에 시작한다.
 *   - st cap iq af pos 가 주는 위치는 그 명령이 돌아온 때의 위치다 (속도 1 로 움직이는 동안 여섯 번 읽어 2 걸음 안으로 맞음).
 *   - 가까운 쪽 한계 밖으로 가는 이동은 통째로 거부되고 (제자리), 먼 쪽은 렌즈에 따라 한계에서 멈추거나 똑같이 거부된다.
 *     올라가는 이동은 3 쯤 더 간다. st 를 둘 동시에 부르면 서로 10초씩 막는다 (한 번에 하나만).
 * 그래서 멈추지 않고 훑는다: 느린 속도로 긴 이동을 걸어 놓고, 그동안 자식 프로세스가 프레임을 계속 재고, 프레임의 시각으로 위치를 셈한다. */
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
/* d 만큼 속도 speed 로 옮기라고 하고, 옮기기 전의 위치를 돌려준다 (-1 은 실패). *tend: 명령이 돌아온 시각 (움직임이 시작하는 때) */
static int mvs(int d, int speed, double *tend)
{
	char cmd[96], b[256];
	snprintf(cmd, sizeof cmd, "st cap iq af mv 255 %d %d 2>/dev/null", d, speed);
	if (!st_out(cmd, b, sizeof b)) return -1;
	if (tend) *tend = now();
	return num_after(b, "cur_pos");
}
static void sleep_until(double t)
{
	double d = t - now();
	if (d > 0) { struct timespec ts; ts.tv_sec = (time_t)d; ts.tv_nsec = (long)((d - (double)ts.tv_sec) * 1e9); nanosleep(&ts, NULL); }
}

/* c: g2 / 밝기^2 (넓은 봉우리). r: g1 / g4 (밝기와 무관하고 봉우리가 좁다. 노이즈뿐인 화면에서는 값이 거의 안 변해 밋밋한지 가리기에도 좋다).
   b: 8x8 묶음 기울기 / 밝기^2 (아주 넓은 봉우리. 빠른 훑기용).
   밝기로 나눌 때 5/255 아래는 5 로 본다: 그렇게 어두우면 값의 대부분이 노이즈인데 노이즈는 밝기의 제곱을 따라 변하지 않아서,
   나누면 밝기의 작은 흔들림이 그대로 값의 흔들림이 된다 (2026-12-05 실기: 밝기 1.9 ~ 2.3 에서 1.7 배 흔들림) */
struct met { double c, r, b, bright; };
struct pt { double pos; struct met m[2]; };
static double val(const struct pt *p, int k, int which) { return which == 1 ? p->m[k].r : which == 2 ? p->m[k].b : p->m[k].c; }
static void to_met(const struct raw *r, struct met *m)
{
	double nb = r->bright < 5.0 ? 5.0 : r->bright;
	m->bright = r->bright; m->c = r->g[1] / (nb * nb) * 1000.0; m->b = r->g[3] / (nb * nb) * 1000.0;
	m->r = r->g[2] > 0 ? r->g[0] / r->g[2] : 0;
}

/* ---- 움직이는 동안 재기 ----
 * 자식 프로세스가 k 장씩 더해 잰 값을 시각과 함께 공유 메모리에 쌓는다 (부모는 그동안 st 를 부른다: 한 번에 0.5초씩 막히므로 따로 돈다). */
#define MAXS 600
struct samp { double t; struct met m[2]; };
struct shared { volatile int run, count, k, mask; struct samp s[MAXS]; };
static struct shared *sh;
static pid_t sampler_start(int k, int mask)
{
	pid_t pid;
	sh->run = 1; sh->count = 0; sh->k = k; sh->mask = mask;
	fflush(stdout);
	pid = fork();
	if (pid == 0) {
		calc_mask = sh->mask;
		while (sh->run && sh->count < MAXS && getppid() != 1) {      /* 부모가 죽으면 (작업 중단) 같이 끝난다 */
			struct raw r[2]; int ms, c = sh->count, q, n = measure(sh->k, r, &ms);
			if (n < sh->k) continue;                       /* 프레임이 안 온다 (새까만 화면) */
			sh->s[c].t = m_tmean;
			for (q = 0; q < nrect; q++) to_met(&r[q], &sh->s[c].m[q]);
			sh->count = c + 1;
		}
		_exit(0);
	}
	return pid;
}
static void sampler_stop(pid_t pid) { sh->run = 0; if (pid > 0) waitpid(pid, NULL, 0); }

/* 걸어 놓은 이동들: t0 에 from 에서 출발해 초당 v 걸음으로 to 까지. 거부된 이동은 v = 0, to = from */
struct seg { double t0, v; int from, to; };
static struct seg segs[40]; static int nseg;
static void seg_add(double t0, int from, int d, int speed) { segs[nseg].t0 = t0; segs[nseg].from = from; segs[nseg].to = from + d + (d > 0 ? 3 : 0); segs[nseg].v = (d > 0 ? 100.0 : -100.0) * speed; nseg++; }
/* 이동 i 가 실제로 끝난 자리 (다음 명령이 알려 준다). 제자리면 거부된 것 */
static void seg_end(int i, int actual)
{
	if (actual < 0) return;
	if (abs(actual - segs[i].from) < 4) { segs[i].v = 0; segs[i].to = segs[i].from; } else segs[i].to = actual;
}
/* 시각 t 의 위치. *si: 그때의 이동 번호 (-1 이면 첫 이동 전) */
static double pos_at(double t, int *si)
{
	int i, k = -1; double p;
	for (i = 0; i < nseg; i++) if (segs[i].t0 <= t) k = i;
	if (si) *si = k;
	if (k < 0) return -1;
	p = segs[k].from + segs[k].v * (t - segs[k].t0);
	if (segs[k].v >= 0) { if (p > segs[k].to) p = segs[k].to; } else if (p < segs[k].to) p = segs[k].to;
	return p;
}
/* 이동 s0 ~ s1 동안의 표본을 위치 순서 (오름차순) 의 점으로 만든다. 같은 자리 (2 걸음 안) 의 표본은 평균한다. lag: 프레임이 늦게 보이는 시간 */
static int collect(struct pt *out, int s0, int s1, double lag)
{
	int i, n = 0, cnt = 0, k, q, si, rev = segs[s0].v < 0;
	for (i = 0; i < sh->count; i++) {
		double p = pos_at(sh->s[i].t - lag, &si);
		if (si < s0 || si > s1) continue;
		if (n > 0 && p - out[n - 1].pos < 2.0 && p - out[n - 1].pos > -2.0) {
			for (k = 0; k < nrect; k++) { struct met *a = &out[n - 1].m[k]; const struct met *b = &sh->s[i].m[k];
				a->c = (a->c * cnt + b->c) / (cnt + 1); a->r = (a->r * cnt + b->r) / (cnt + 1); a->b = (a->b * cnt + b->b) / (cnt + 1); a->bright = (a->bright * cnt + b->bright) / (cnt + 1); }
			cnt++;
		} else { out[n].pos = p; for (k = 0; k < nrect; k++) out[n].m[k] = sh->s[i].m[k]; n++; cnt = 1; }
	}
	if (rev) for (i = 0, q = n - 1; i < q; i++, q--) { struct pt t = out[i]; out[i] = out[q]; out[q] = t; }
	return n;
}
/* 이웃 셋의 평균으로 고른다 (한 장씩 잰 값은 노이즈가 커서) */
static void smooth3(struct pt *p, int n)
{
	static struct pt tmp[MAXS]; int i, k;
	if (n < 3) return;
	memcpy(tmp, p, (size_t)n * sizeof *p);
	for (i = 1; i < n - 1; i++) for (k = 0; k < nrect; k++) {
		p[i].m[k].c = (tmp[i - 1].m[k].c + tmp[i].m[k].c + tmp[i + 1].m[k].c) / 3;
		p[i].m[k].b = (tmp[i - 1].m[k].b + tmp[i].m[k].b + tmp[i + 1].m[k].b) / 3;
		p[i].m[k].r = (tmp[i - 1].m[k].r + tmp[i].m[k].r + tmp[i + 1].m[k].r) / 3;
	}
}
/* 곡선 위쪽 절반의 무게중심 (점 사이 간격이 고르지 않으므로 간격으로 무게를 준다). edge: 가장 큰 점이 끝점이면 -1 (아래 끝), 1 (위 끝), 아니면 0.
   무게중심을 쓰는 이유: 화면에 작은 불빛이 있으면 초점이 맞는 자리에서 값이 오히려 꺼지고 양옆이 솟는 쌍봉이 된다 (가장 큰 점은 15 넘게 틀렸다) */
static double centroid(const struct pt *p, int n, int k, int which, int *edge, double *ratio)
{
	int i, im = 0; double v, mn, mx, thr, sw = 0, sp = 0;
	mn = mx = val(&p[0], k, which);
	for (i = 1; i < n; i++) { v = val(&p[i], k, which); if (v > mx) { mx = v; im = i; } if (v < mn) mn = v; }
	thr = mn + 0.5 * (mx - mn);
	for (i = 0; i < n; i++) {
		double w = ((i + 1 < n ? p[i + 1].pos : p[i].pos) - (i > 0 ? p[i - 1].pos : p[i].pos)) / 2;
		v = val(&p[i], k, which);
		if (v > thr && w > 0) { sw += (v - thr) * w; sp += (v - thr) * w * p[i].pos; }
	}
	if (edge) *edge = im == 0 ? -1 : im == n - 1 ? 1 : 0;
	if (ratio) *ratio = mn > 0 ? mx / mn : 99.0;
	return sw > 0 ? sp / sw : p[im].pos;
}

#define LAG0 0.085          /* 빠른 훑기에서 프레임이 늦게 보이는 시간의 어림 (촘촘한 훑기는 올라가며 한 번, 내려가며 한 번 재서 상쇄한다) */
#define FHW 110             /* 촘촘한 훑기의 반폭 */
#define FPRE 20             /* 올라가기 전에 더 내려가 있는 거리 (기어 유격을 먹는 구간) */
#define RANGE_FILE "/tmp/nx500ex-daf.range"
#define FSPEED 1            /* 촘촘한 훑기의 속도 (초당 100 걸음) */
#define FFRAMES 3           /* 촘촘한 훑기에서 한 점에 더하는 장수 */
static struct pt co[MAXS], fu[MAXS], fd[MAXS];
static int g_lo, g_hi, g_pos, g_nu, g_nd;
static double t_start;
static int ms_now(void) { return (int)((now() - t_start) * 1000); }

/* est 둘레를 속도 FSPEED 로 올라가며 한 번, 내려가며 한 번 훑어 fu[], fd[] 에 모은다. 1 성공, 0 이동 실패 */
static int fine_sweep(int est)
{
	int a = est - FHW - FPRE, b = est + FHW, len, q, q2; double t0, t1, dur; pid_t pid;
	if (b > g_hi - 4) b = g_hi - 4;
	if (a < g_lo) a = g_lo;
	len = b - a - 3;
	if (len < 40) return 0;
	if (abs(a - g_pos) > 2) mvs(a - g_pos - (a > g_pos ? 3 : 0), 255, NULL);
	nseg = 0; dur = len / (100.0 * FSPEED);
	pid = sampler_start(FFRAMES, 7);
	q = mvs(len, FSPEED, &t0);
	if (q < 0) { sampler_stop(pid); return 0; }
	seg_add(t0, q, len, FSPEED); sleep_until(t0 + dur + 0.12);
	q2 = mvs(-len, FSPEED, &t1);
	if (q2 < 0 || q2 - q < 8) { sampler_stop(pid); g_pos = q2 < 0 ? q : q2; return 0; }
	seg_end(0, q2); seg_add(t1, q2, -len, FSPEED); sleep_until(t1 + dur + 0.12);
	sampler_stop(pid);
	g_pos = q2 - len;                                   /* 내려가는 이동은 목표에 그대로 선다 (세운 뒤에 한 번 읽어 확인한다) */
	g_nu = collect(fu, 0, 0, 0); g_nd = collect(fd, 1, 1, 0);
	printf("fine sweep %d..%d up n=%d down n=%d (%d ms)\n", q, q2, g_nu, g_nd, ms_now());
	return g_nu >= 5 && g_nd >= 5;
}
/* fu[], fd[] 에서 영역 k 의 봉우리. r 이 1.2 배, c 가 1.3 배도 안 변하면 0 (무늬가 없는 대상: 거친 곡선만으로 세우면 엉뚱한 끝에 서고도
   성공이라 했다. 2026-12-05 실기). 올라갈 때와 내려갈 때의 무게중심을 평균한다 (프레임이 늦게 보이는 만큼 서로 반대로 밀린다) */
static int fine_eval(int k, double *est, int *edge, char *how, size_t hcap)
{
	double ru, rd, cu, cd, eu, ed; int which, e1, e2;
	centroid(fu, g_nu, k, 1, NULL, &ru); centroid(fd, g_nd, k, 1, NULL, &rd);
	centroid(fu, g_nu, k, 0, NULL, &cu); centroid(fd, g_nd, k, 0, NULL, &cd);
	if (ru >= 1.2 && rd >= 1.2) which = 1;
	else if (cu >= 1.3 && cd >= 1.3) which = 0;
	else { printf("fine rect=%d flat r=%.2f/%.2f c=%.2f/%.2f\n", k, ru, rd, cu, cd); return 0; }
	eu = centroid(fu, g_nu, k, which, &e1, NULL); ed = centroid(fd, g_nd, k, which, &e2, NULL);
	*est = (eu + ed) / 2; *edge = (e1 < 0 && e2 < 0) ? -1 : (e1 > 0 && e2 > 0) ? 1 : 0;
	snprintf(how, hcap, "fine=%s%.2f/%.2f up=%.0f down=%.0f", which ? "r" : "c", which ? ru : cu, which ? rd : cd, eu, ed);
	printf("fine rect=%d %s est=%.1f edge=%d lag=%.0fms (%d ms)\n", k, how, *est, *edge, (eu - ed) / 2 / (100.0 * FSPEED) * 1000, ms_now());
	return 1;
}
/* 영역 k 로 est 둘레를 촘촘히. 봉우리가 창의 끝이면 창을 한 번 옮긴다. 1 성공, 0 밋밋함, -1 이동이나 표본 실패 */
static int try_rect(int k, double est, double *out, char *how, size_t hcap)
{
	int tries, edge = 0; double e = est;
	for (tries = 0; tries < 2; tries++) {
		if (!fine_sweep((int)(e + 0.5))) return -1;
		if (!fine_eval(k, &e, &edge, how, hcap)) return 0;
		if (edge == 0) break;
		if ((edge < 0 && fu[0].pos <= g_lo + 8) || (edge > 0 && fu[g_nu - 1].pos >= g_hi - 12)) break;   /* 봉우리가 범위의 끝 */
		e = edge < 0 ? fu[0].pos - FHW * 6 / 10 : fu[g_nu - 1].pos + FHW * 6 / 10;
		printf("fine window moved to %.0f\n", e);
	}
	if (edge != 0) e = edge < 0 ? fu[0].pos : fu[g_nu - 1].pos;
	*out = e;
	return 1;
}
static void back_to(int p0)
{
	int t = p0 < g_lo ? g_lo : p0 > g_hi ? g_hi : p0, cur = get_pos();
	if (cur >= 0 && abs(t - cur) > 3) mvs(t - cur - (t > cur ? 3 : 0), 255, NULL);
}
/* ---- 초점 범위 ----
 * 범위는 렌즈마다 다르고 (797 ~ 1480 인 것과 807 ~ 4727 인 것을 봤다) 물어볼 명령을 모른다. 한계 밖으로 가는 이동이 거부되는 것을 써서
 * 큰 걸음부터 반씩 줄여 가며 양쪽 끝을 찾는다 (st 를 20번쯤 불러 11초). 그래서 한 번 찾은 범위는 /tmp 에 적어 두고 (전원을 끄면 지워진다)
 * 다음에는 맞는지만 본다: 끝보다 40 더 가는 이동이 거부되는지 (범위가 넓어지지 않았는지), 끝까지 가는 이동이 되는지 (좁아지지 않았는지). */
static const int SEQ[] = { 2048, 2048, 1024, 512, 256, 128, 64, 32, 16 };
static int range_load(int *lo, int *hi)
{
	FILE *f = fopen(RANGE_FILE, "r"); int ok;
	if (!f) return 0;
	ok = fscanf(f, "%d %d", lo, hi) == 2 && *hi - *lo >= 64;
	fclose(f);
	return ok;
}
static void range_save(int lo, int hi) { FILE *f = fopen(RANGE_FILE, "w"); if (f) { fprintf(f, "%d %d\n", lo, hi); fclose(f); } }
/* 적어 둔 범위의 가까운 끝으로 간다. 1 이면 g_lo, g_hi 를 채우고 가까운 끝에 있다 (먼 끝은 훑은 뒤에 본다) */
static int range_cached(int *p0)
{
	int lo, hi, cur, b;
	if (!range_load(&lo, &hi)) return 0;
	cur = get_pos();
	if (cur < 0) return 0;
	*p0 = cur;
	if (cur < lo - 6 || cur > hi + 22) { printf("range cache: at %d, outside %d..%d\n", cur, lo, hi); return 0; }   /* 적어 둔 범위 밖에 서 있다: 렌즈가 바뀐 것 */
	mvs(lo - 40 - cur, 255, NULL);                              /* 한계 밖: 거부되어야 한다 */
	b = mvs(lo - cur - (lo > cur ? 3 : 0), 255, NULL);
	if (b < 0 || abs(b - cur) > 3) { printf("range cache: low probe moved %d -> %d\n", cur, b); return 0; }   /* 앞의 이동이 됐다: 범위가 아래로 더 있다 */
	g_lo = lo; g_hi = hi;
	return 1;
}
/* 양쪽 끝을 빠른 걸음으로 찾는다. 끝나면 가까운 끝에 있다 */
static int range_full(int *p0)
{
	int i, b;
	for (i = 0; i < 9; i++) { b = mvs(SEQ[i], 255, NULL); if (b < 0) return 0; if (i == 0 && *p0 < 0) *p0 = b; }
	g_hi = get_pos();
	for (i = 0; i < 9; i++) mvs(-SEQ[i], 255, NULL);
	g_lo = get_pos();
	return g_lo >= 0 && g_hi - g_lo >= 64;
}
/* 가까운 끝에서 먼 끝까지 한 번의 이동으로 훑으며 한 장씩 잰다 (3.5초쯤 걸리게 속도를 고른다). 1 성공, 0 이동이 예상과 다름 (범위가 틀림) */
static int coarse_sweep(void)
{
	int len = g_hi - g_lo - 3, sp = (g_hi - g_lo) / 350, b, p; double t0, tp; pid_t pid;
	if (sp < 2) sp = 2;
	if (sp > 12) sp = 12;
	nseg = 0; pid = sampler_start(1, 2 | 8);
	b = mvs(len, sp, &t0);
	if (b < 0 || abs(b - g_lo) > 6) { sampler_stop(pid); printf("sweep: started at %d, not %d\n", b, g_lo); return 0; }
	seg_add(t0, b, len, sp);
	/* 움직이는 도중에 위치를 한 번 읽어 출발 시각을 맞춘다 (읽은 위치는 그 명령이 돌아온 때의 위치다). 명령이 돌아온 때를 출발로만 보면
	   0.1초쯤 어긋날 때가 있었고, 초당 1100 걸음에서는 그것이 100 걸음이다 (2026-12-05 실기: 어림이 105 틀려 촘촘한 창을 옮겨야 했다) */
	p = get_pos(); tp = now();
	if (p >= 0 && p - b < 4) { sampler_stop(pid); printf("sweep: refused at %d\n", b); return 0; }       /* 안 움직였다: 범위가 틀림 */
	if (p > b + 20 && p < g_hi - 20) segs[0].t0 = tp - (p - b) / segs[0].v;
	sleep_until(segs[0].t0 + len / (100.0 * sp) + 0.08);
	p = get_pos(); sampler_stop(pid);
	if (p < 0 || abs(p - g_hi) > 6) { printf("sweep: ended at %d, not %d\n", p, g_hi); return 0; }
	seg_end(0, p); g_pos = p;
	return 1;
}
static int do_af(void)
{
	int nc, p0 = -1, i, k, target, rect = 0, res = 0, cached, ok[2] = { 0, 0 }, dbg = getenv("NXFOCUS_DEBUG") != NULL;
	double est[2] = { 0, 0 }, ratio[2] = { 0, 0 }, e = 0, bsum = 0; char how[80] = "";
	struct raw fr[2]; struct met fm; int fms;
	t_start = now();
	sh = mmap(NULL, sizeof *sh, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (sh == MAP_FAILED) { printf("RESULT fail nomem\n"); return 2; }
	/* 1) 초점 범위 (적어 둔 것이 맞으면 그것으로) 와 2) 빠른 훑기: 가까운 끝에서 먼 끝까지 멈추지 않고 */
	cached = range_cached(&p0);
	if (cached) {
		cached = coarse_sweep();
		if (cached) {                                           /* 먼 끝보다 40 더: 거부되거나 (렌즈에 따라) 한계에서 멈춰야 한다 */
			int p;
			mvs(40, 255, NULL); p = get_pos();
			if (p < 0 || p - g_hi > 24) { printf("range cache: high probe moved to %d\n", p); cached = 0; } else g_pos = p;
		}
		if (!cached) printf("range cache stale\n");
	}
	if (!cached) {
		unlink(RANGE_FILE);
		if (!range_full(&p0)) { printf("RESULT fail nopos lo=%d hi=%d\n", g_lo, g_hi); return 2; }
		if (!coarse_sweep()) { printf("RESULT fail nopos sweep lo=%d hi=%d\n", g_lo, g_hi); return 2; }
		range_save(g_lo, g_hi);
	}
	nc = collect(co, 0, 0, LAG0);
	for (i = 0; i < nc; i++) bsum += co[i].m[nrect - 1].bright;
	printf("range lo=%d hi=%d %s start=%d samples=%d points=%d bright=%.1f (%d ms)\n", g_lo, g_hi, cached ? "cached" : "found", p0, sh->count, nc, nc ? bsum / nc : 0, ms_now());
	/* 프레임이 안 바뀌거나 (새까만 화면은 내용이 그대로다) 넓은 쪽 평균 밝기가 1/255 미만이면 못 잰다. M 모드에서 ISO 를 낮게 고정하면
	   라이브 뷰가 그렇게 된다 (2026-12-05 실기: 그 상태로 재면 노이즈를 봉우리로 잘못 봤다) */
	if (nc < 8 || bsum / nc < 1.0) { back_to(p0); printf("RESULT fail dark\n"); return 2; }
	smooth3(co, nc);
	if (dbg) for (i = 0; i < nc; i++) printf("coarse pos=%.0f c=%.2f b=%.2f | wide c=%.2f b=%.2f\n", co[i].pos, co[i].m[0].c, co[i].m[0].b, co[i].m[nrect - 1].c, co[i].m[nrect - 1].b);
	/* 영역마다 c 와 b 가운데 더 크게 변한 쪽으로 봉우리를 어림한다. 가장 큰 값이 가장 작은 값의 1.6 배가 안 되면 그 영역은 못 쓴다 */
	for (k = 0; k < nrect; k++) {
		double rc, rb; int ed;
		centroid(co, nc, k, 0, NULL, &rc); centroid(co, nc, k, 2, NULL, &rb);
		ratio[k] = rb > rc ? rb : rc; est[k] = centroid(co, nc, k, rb > rc ? 2 : 0, &ed, NULL);
		ok[k] = ratio[k] >= 1.6;
		printf("coarse rect=%d est=%.0f edge=%d ratio c=%.2f b=%.2f %s\n", k, est[k], ed, rc, rb, ok[k] ? "ok" : "flat");
	}
	fflush(stdout);
	/* 3) 촘촘히: 고른 영역부터, 밋밋하면 넓은 영역으로 (넓은 영역의 어림이 같은 창 안이면 훑은 것을 그대로 쓴다) */
	if (ok[0]) { res = try_rect(0, est[0], &e, how, sizeof how); rect = 0; }
	if (res == 0 && nrect == 2 && ok[1]) {
		int edge;
		rect = 1;
		if (ok[0] && est[1] > fu[0].pos + FHW / 2 && est[1] < fu[g_nu - 1].pos - FHW / 2 && fine_eval(1, &e, &edge, how, sizeof how) && edge == 0) res = 1;
		else res = try_rect(1, est[1], &e, how, sizeof how);
	}
	if (res <= 0) {
		back_to(p0);
		printf("RESULT fail %s ratio=%.2f wide=%.2f ms=%d\n", res < 0 ? "fine" : "flat", ratio[0], ratio[nrect - 1], ms_now());
		return 2;
	}
	target = (int)(e + 0.5);
	if (target < g_lo) target = g_lo;
	if (target > g_hi) target = g_hi;
	/* 4) 세우기: 촘촘한 훑기가 창의 아래 끝에서 끝났으므로 아래쪽에서 올라가 선다 (올라가는 이동은 3 쯤 더 간다). 읽어 보고 어긋났으면 한 번 더 */
	if (target - g_pos > 3) mvs(target - g_pos - 3, 255, NULL);
	else { mvs(target - 48 - g_pos, 255, NULL); mvs(48 - 3, 255, NULL); }
	i = get_pos();
	if (i >= 0 && abs(i - target) > 2) { mvs(target - 48 - i, 255, NULL); mvs(48 - 3, 255, NULL); i = get_pos(); }
	if (measure(FFRAMES, fr, &fms) > 0) to_met(&fr[rect], &fm); else { fm.c = 0; fm.r = 0; }
	printf("RESULT ok pos=%d target=%d rect=%d lo=%d hi=%d ratio=%.2f %s c=%.2f r=%.4f start=%d ms=%d\n", i, target, rect, g_lo, g_hi, ratio[rect], how, fm.c, fm.r, p0, ms_now());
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
		for (x = 0; x < FW * FH; x++) o16[x] = sum[x];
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
