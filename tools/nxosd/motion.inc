/* 모션 감지 (nxosd motion): 창을 띄우지 않고 라이브 뷰만 본다. X 연결도 하지 않는다.
 * 라이브 뷰 버퍼 4곳의 밝기 평면을 90x60 칸 (칸마다 8x8 화소 중 16점 평균) 으로 줄여, 같은 버퍼의 0.1초 전 값과 비교한다.
 * 문턱 (thr) 넘게 바뀐 칸 수가 전체의 pm/1000 이상이면 "motion ..." 을 찍고 0 으로 끝난다. 시간 초과는 1, 라이브 뷰를 못 열면 2, 신호로 끝나면 3.
 * 시작할 때와 촬영 직후에는 화면이 흔들리므로 (촬영 확인 화면, 노출 변화) 먼저 1.5초 동안 조용한지 본 뒤에 감시를 시작한다.
 * 8초 안에 조용해지지 않으면 (어두운 곳의 잡음) 문턱을 4씩 올린다 (최대 28, 그래도 안 조용하면 그대로 시작).
 * flash=N: 평균 밝기가 느린 평균보다 N 넘게 올라가면 (번개, 불꽃, 플래시) 도 잡는다.
 * arm=0: 조용해지기를 기다리지 않고, 라이브 뷰가 다시 흐르기 시작해 0.5초 지나면 바로 감시한다 (문턱도 안 올림). motion.sh 가 두 번째 장부터 쓴다:
 *   찍은 뒤에도 대상이 계속 움직이면 조용해질 때가 없어 문턱만 48 까지 올라가 그 뒤로는 안 잡혔다 (2026-12-02 사용자 실기: 두 장 뒤 멈춤).
 *   처음 한 번 (arm=1) 만 잡음 크기를 재고 (문턱은 28 까지만 올림), 끝날 때 찍는 thr 값을 다음 번에 그대로 넘겨받는다.
 * 인자: pm=10 t=0 zone=0|1 thr=12 flash=0 arm=1 v=0   (zone 1 = 가운데 절반만)
 * 시험: NXOSD_LVFILE 이면 그 파일을 틱마다 다시 읽는다 (PC 에서 파일을 바꿔 가며 확인). */
#define MC_W 90
#define MC_H 60
#define MC_N (MC_W * MC_H)

static int m_grid(const unsigned char *y, unsigned char *g)
{
	/* /dev/mem 매핑은 캐시가 안 걸려 바이트마다 읽으면 느리다 (틱마다 70 ms, 2026-12-02 실기). 필요한 줄만 통째로 복사해 읽는다 */
	static unsigned char r[4][FRAME_W];
	int cx, cy, j, sum = 0;
	for (cy = 0; cy < MC_H; cy++) {
		for (j = 0; j < 4; j++) memcpy(r[j], y + (cy * 8 + 1 + j * 2) * FRAME_W, FRAME_W);
		for (cx = 0; cx < MC_W; cx++) {
			int x = cx * 8 + 1, s = 0;
			for (j = 0; j < 4; j++) s += r[j][x] + r[j][x + 2] + r[j][x + 4] + r[j][x + 6];
			g[cy * MC_W + cx] = (unsigned char)(s >> 4);
			sum += s >> 4;
		}
	}
	return sum / MC_N;
}

static int mode_motion(int argc, char **argv)
{
	static unsigned char g[NLV][MC_N], p[NLV][MC_N];
	int have[NLV] = { 0 };
	int pm = 10, zone = 0, thr = 12, flash = 0, verbose = 0, arm = 1, i, armed = 0, quiet = 0, ticks = 0, cells, trig, nbuf = 0;
	double tmo = 0, t0, tarm, ema = -1;
	const char *lvf = getenv("NXOSD_LVFILE");
	for (i = 2; i < argc; i++) {
		if (!strncmp(argv[i], "pm=", 3)) pm = atoi(argv[i] + 3);
		else if (!strncmp(argv[i], "t=", 2)) tmo = atof(argv[i] + 2);
		else if (!strncmp(argv[i], "zone=", 5)) zone = atoi(argv[i] + 5);
		else if (!strncmp(argv[i], "thr=", 4)) thr = atoi(argv[i] + 4);
		else if (!strncmp(argv[i], "flash=", 6)) flash = atoi(argv[i] + 6);
		else if (!strncmp(argv[i], "v=", 2)) verbose = atoi(argv[i] + 2);
		else if (!strncmp(argv[i], "arm=", 4)) arm = atoi(argv[i] + 4);
	}
	if (pm < 1) pm = 1;
	if (thr < 4) thr = 4;
	lv_init();
	for (i = 0; i < NLV; i++) if (lv_file ? i == 0 : lv_map[i] != NULL) nbuf++;
	if (!nbuf) return 2;
	cells = zone ? (MC_W / 2) * (MC_H / 2) : MC_N;
	trig = (cells * pm + 999) / 1000; if (trig < 3) trig = 3;
	t0 = tarm = now();
	while (!stop) {
		int changed = 0, mean = 0, nm = 0, live = 0;
		if (lvf && lv_file) { FILE *f = fopen(lvf, "rb"); if (f) { if (fread(lv_file, 1, FRAME_SIZE, f) != FRAME_SIZE) { /* 쓰는 중이면 이번 틱은 앞의 것 */ } fclose(f); } }
		for (i = 0; i < NLV; i++) {
			const unsigned char *src = lv_file ? (i == 0 ? lv_file : NULL) : lv_map[i];
			int c = 0, x, y;
			if (!src) continue;
			mean += m_grid(src, g[i]); nm++;
			if (have[i]) {
				int x0 = zone ? MC_W / 4 : 0, x1 = zone ? MC_W * 3 / 4 : MC_W, y0 = zone ? MC_H / 4 : 0, y1 = zone ? MC_H * 3 / 4 : MC_H;
				for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) {
					int d = g[i][y * MC_W + x] - p[i][y * MC_W + x];
					if (d > thr || d < -thr) c++;
					if (d) live = 1;
				}
			}
			memcpy(p[i], g[i], MC_N); have[i] = 1;
			if (c > changed) changed = c;
		}
		if (nm) mean /= nm;
		ticks++;
		if (verbose) fprintf(stderr, "tick %d changed %d/%d mean %d ema %.1f thr %d %s\n", ticks, changed, trig, mean, ema, thr, armed ? "armed" : "wait");
		if (!armed) {
			ema = mean;
			if (!arm) {
				if (ticks > 1 && live) quiet++; else quiet = 0;      /* 여기서는 quiet = 라이브 뷰가 흐른 틱 수 */
				if (quiet >= 5 || now() - t0 > 10) { armed = 1; fprintf(stderr, "rearmed thr=%d trig=%d/%d mean=%d after %.1fs\n", thr, trig, cells, mean, now() - t0); fflush(stderr); }
			} else {
				if (ticks > 1 && changed * 2 < trig) quiet++; else quiet = 0;
				if (quiet >= 15) { armed = 1; fprintf(stderr, "armed thr=%d trig=%d/%d mean=%d after %.1fs\n", thr, trig, cells, mean, now() - t0); fflush(stderr); }
				else if (now() - tarm > 8 && thr < 28) { thr += 4; tarm = now(); quiet = 0; fprintf(stderr, "noisy, thr -> %d\n", thr); }
				else if (now() - tarm > 8 && thr >= 28) { armed = 1; fprintf(stderr, "armed anyway thr=%d (still busy)\n", thr); fflush(stderr); }
			}
		} else {
			if (changed >= trig) { printf("motion %d/%d thr %d\n", changed, cells, thr); return 0; }
			if (flash > 0 && mean - ema >= flash) { printf("flash %d -> %d thr %d\n", (int)ema, mean, thr); return 0; }
			ema += (mean - ema) * 0.05;
		}
		if (tmo > 0 && now() - t0 > tmo) return 1;
		usleep(100000);
	}
	return 3;
}
