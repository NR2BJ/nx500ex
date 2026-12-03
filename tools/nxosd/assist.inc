/* nxosd 의 화면 보조 (assist) 모드. nxosd.c 가 main 앞에서 include 한다. */

struct flags { int zebra, peak, falsec, grid, crop, rgb, wave, neg, spot, level, lzero, pzero, any; };

static void flags_parse(const char *line, struct flags *f)
{
	char buf[256], *t, *save;
	memset(f, 0, sizeof *f);
	snprintf(buf, sizeof buf, "%s", line);
	for (t = strtok_r(buf, ", \t\r\n", &save); t; t = strtok_r(NULL, ", \t\r\n", &save)) {
		char *eq = strchr(t, '=');
		int v = eq ? atoi(eq + 1) : 0;
		if (eq) *eq = 0;
		if (!strcmp(t, "zebra")) f->zebra = v > 0 && v < 256 ? v : 235;
		else if (!strcmp(t, "peak")) f->peak = 1;
		else if (!strcmp(t, "false")) f->falsec = 1;
		else if (!strcmp(t, "grid")) f->grid = 1;
		else if (!strcmp(t, "crop")) f->crop = v > 0 ? v : 2390;
		else if (!strcmp(t, "rgb")) f->rgb = 1;
		else if (!strcmp(t, "wave")) f->wave = 1;
		else if (!strcmp(t, "neg")) f->neg = 1;
		else if (!strcmp(t, "spot")) f->spot = 1;
		else if (!strcmp(t, "level")) {   /* level=<방향>:<좌우 영점 x10 + 1000>:<앞뒤 영점 x10 + 1000> */
			const char *z = eq ? strchr(eq + 1, ':') : NULL, *z2 = z ? strchr(z + 1, ':') : NULL;
			f->level = v == 2 ? 2 : 1; f->lzero = z ? atoi(z + 1) - 1000 : 0; f->pzero = z2 ? atoi(z2 + 1) - 1000 : 0;
		}
		else continue;
		f->any = 1;
	}
}

static int flags_load(const char *path, struct flags *f)
{
	char line[256] = "";
	FILE *fp = fopen(path, "r");
	if (fp) { if (!fgets(line, sizeof line, fp)) line[0] = 0; fclose(fp); }
	flags_parse(line, f);
	return f->any;
}

#define VH (win_h < FRAME_H ? win_h : FRAME_H)   /* 그릴 수 있는 줄 수 (창이 화면보다 2줄 낮다) */

static inline void px(int x, int y, uint32_t c) { if (x >= 0 && x < win_w && y >= 0 && y < win_h) pix[(size_t)y * win_w + x] = c; }

static void line(int x0, int y0, int x1, int y1, uint32_t c, int thick)
{
	/* 브레젠험. 예전에는 2*err 를 한 번만 구해 두지 않고 두 번째 비교에서 바뀐 err 를 써서, 기울기에 따라 끝점을 지나쳐 영영 안 끝났다
	 * (2026-12-02 사용자 실기: 수평계를 크게 기울이면 멈추고, 끄고 켜면 멈춘 창 위에 새 것이 겹침). 만약을 위해 걸음 수도 막는다 */
	int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy, i, j, guard = 4000;
	while (guard-- > 0) {
		int e2;
		for (j = 0; j < thick; j++) for (i = 0; i < thick; i++) px(x0 + i, y0 + j, c);
		if (x0 == x1 && y0 == y1) break;
		e2 = 2 * err;
		if (e2 >= dy) { err += dy; x0 += sx; }
		if (e2 <= dx) { err += dx; y0 += sy; }
	}
}

static inline void yuv_rgb(const unsigned char *f, int x, int y, int *v)
{
	const unsigned char *uv = f + (size_t)FRAME_W * FRAME_H + (size_t)(y / 2) * FRAME_W + (x & ~1);
	int Y = f[(size_t)y * FRAME_W + x], U = uv[0] - 128, V = uv[1] - 128, c;
	v[0] = Y + ((359 * V) >> 8);
	v[1] = Y - ((88 * U + 183 * V) >> 8);
	v[2] = Y + ((454 * U) >> 8);
	for (c = 0; c < 3; c++) v[c] = v[c] < 0 ? 0 : v[c] > 255 ? 255 : v[c];
}

/* 폴스 컬러: 밝기 대역을 색으로 (나머지는 그대로 비침) */
static void draw_false(const unsigned char *f)
{
	int x, y;
	for (y = 0; y < VH; y++) for (x = 0; x < FRAME_W; x++) {
		int Y = f[(size_t)y * FRAME_W + x];
		uint32_t c = 0;
		if (Y <= 6) c = 0xe08000ff;            /* 암부 뭉개짐: 보라 */
		else if (Y <= 28) c = 0xe00050ff;      /* 어두움: 파랑 */
		else if (Y >= 110 && Y <= 124) c = 0xe020c040;   /* 중간 회색 근처: 초록 */
		else if (Y >= 150 && Y <= 164) c = 0xe0ff80b0;   /* 밝은 피부 근처: 분홍 */
		else if (Y >= 250) c = 0xe0ff2020;     /* 날아감: 빨강 */
		else if (Y >= 232) c = 0xe0ffe020;     /* 거의 날아감: 노랑 */
		if (c) pix[(size_t)y * win_w + x] = c;
	}
}

static void draw_zebra(const unsigned char *f, int thr)
{
	int x, y;
	for (y = 0; y < VH; y++) {
		const unsigned char *yp = f + (size_t)y * FRAME_W;
		for (x = 0; x < FRAME_W; x++) if (yp[x] >= thr && ((x + y) & 7) < 3) pix[(size_t)y * win_w + x] = 0xe0ff2020;
	}
}

/* 피킹: 밝기 경사가 큰 화소를 빨갛게. 문턱은 장면에 맞춰 (상위 약 1.5%, 최소 28) */
static void draw_peak(const unsigned char *f)
{
	static unsigned hist[512];
	unsigned total = 0, acc = 0;
	int x, y, thr = 511;
	memset(hist, 0, sizeof hist);
	for (y = 2; y < FRAME_H - 2; y += 2) {
		const unsigned char *p = f + (size_t)y * FRAME_W;
		for (x = 2; x < FRAME_W - 2; x += 2) { hist[abs(p[x + 1] - p[x - 1]) + abs(p[x + FRAME_W] - p[x - FRAME_W])]++; total++; }
	}
	while (thr > 28 && acc + hist[thr] <= total * 15 / 1000) acc += hist[thr--];
	for (y = 1; y < VH - 1; y++) {
		const unsigned char *p = f + (size_t)y * FRAME_W;
		for (x = 1; x < FRAME_W - 2; x++)
			if (abs(p[x + 1] - p[x - 1]) + abs(p[x + FRAME_W] - p[x - FRAME_W]) > thr) { pix[(size_t)y * win_w + x] = 0xffff3020; pix[(size_t)y * win_w + x + 1] = 0xffff3020; }
	}
}

static void draw_grid(void)
{
	int i;
	for (i = 1; i <= 2; i++) {
		fill(win_w * i / 3 - 1, 0, 1, win_h, 0x70000000); fill(win_w * i / 3, 0, 1, win_h, 0xa0ffffff);
		fill(0, win_h * i / 3 - 1, win_w, 1, 0x70000000); fill(0, win_h * i / 3, win_w, 1, 0xa0ffffff);
	}
}

/* 크롭 마크: 비율 r = 가로/세로 x 1000. 화면 (3:2) 안에 그 비율의 틀을 그리고 바깥을 어둡게 */
static void draw_crop(int r)
{
	if (r > 1500) {
		int h = win_w * 1000 / r, y0 = (win_h - h) / 2;
		fill(0, 0, win_w, y0, 0x90000000); fill(0, y0 + h, win_w, win_h - y0 - h, 0x90000000);
		fill(0, y0, win_w, 1, 0xd0ffffff); fill(0, y0 + h - 1, win_w, 1, 0xd0ffffff);
	} else if (r < 1500) {
		int w = win_h * r / 1000, x0 = (win_w - w) / 2;
		fill(0, 0, x0, win_h, 0x90000000); fill(x0 + w, 0, win_w - x0 - w, win_h, 0x90000000);
		fill(x0, 0, 1, win_h, 0xd0ffffff); fill(x0 + w - 1, 0, 1, win_h, 0xd0ffffff);
	}
}

/* 채널별 히스토그램 패널 (오른쪽 아래) */
static void draw_rgb(const unsigned char *f)
{
	enum { BINS = 128, GH = 44, PAD = 6, LBL = 62 };
	const int W = PAD + BINS + PAD + LBL, H = PAD + 3 * (GH + PAD), X0 = win_w - W - 8, Y0 = win_h - H - 70;
	static const uint32_t COL[3] = { 0xffff4040, 0xff40e040, 0xff5080ff };
	static const char NAME[3] = { 'R', 'G', 'B' };
	unsigned hist[3][BINS], clip[3] = { 0, 0, 0 }, total = 0, peak;
	int mx[3] = { 0, 0, 0 }, c, i, x, y, v[3];
	memset(hist, 0, sizeof hist);
	for (y = 0; y < FRAME_H; y += 4) for (x = 0; x < FRAME_W; x += 4) {
		yuv_rgb(f, x, y, v);
		for (c = 0; c < 3; c++) { hist[c][v[c] >> 1]++; if (v[c] >= 250) clip[c]++; if (v[c] > mx[c]) mx[c] = v[c]; }
		total++;
	}
	fill(X0, Y0, W, H, 0xa0000000);
	for (c = 0; c < 3; c++) {
		int gy = Y0 + PAD + c * (GH + PAD);
		char t[16];
		unsigned pct10 = total ? clip[c] * 1000 / total : 0;
		peak = 1;
		for (i = 1; i < BINS - 1; i++) if (hist[c][i] > peak) peak = hist[c][i];
		fill(X0 + PAD, gy + GH, BINS, 1, 0xff808080);
		for (i = 0; i < BINS; i++) {
			int hgt = (int)((unsigned long long)hist[c][i] * GH / peak);
			if (hgt > GH) hgt = GH;
			fill(X0 + PAD + i, gy + GH - hgt, 1, hgt, COL[c]);
		}
		if (pct10 >= 5) fill(X0 + PAD + BINS - 3, gy, 3, GH, 0xffffffff);
		snprintf(t, sizeof t, "%c %d", NAME[c], mx[c]);
		text(X0 + PAD + BINS + PAD, gy + 2, t, 2, COL[c]);
		snprintf(t, sizeof t, "%u.%u%%", pct10 / 10, pct10 % 10);
		text(X0 + PAD + BINS + PAD, gy + 22, t, 2, pct10 >= 5 ? 0xffffffff : 0xffa0a0a0);
	}
}

/* 밝기 웨이브폼 패널 (왼쪽 아래): 가로는 화면 위치, 세로는 밝기 */
static void draw_wave(const unsigned char *f)
{
	enum { COLS = 180, ROWS = 100 };
	const int X0 = 8, Y0 = win_h - ROWS - 76;
	static unsigned short cnt[COLS][ROWS];
	int x, y, c, r;
	memset(cnt, 0, sizeof cnt);
	for (y = 0; y < FRAME_H; y += 2) {
		const unsigned char *p = f + (size_t)y * FRAME_W;
		for (x = 0; x < FRAME_W; x += 2) cnt[x / 4][p[x] * ROWS / 256]++;
	}
	fill(X0 - 2, Y0 - 2, COLS + 4, ROWS + 4, 0xa0000000);
	for (r = 0; r <= 4; r++) fill(X0, Y0 + (ROWS - 1) * r / 4, COLS, 1, r == 0 || r == 4 ? 0xff707070 : 0xff404040);
	for (c = 0; c < COLS; c++) for (r = 0; r < ROWS; r++) {
		unsigned n = cnt[c][r];
		if (n) { unsigned a = 70 + n * 12; if (a > 255) a = 255; px(X0 + c, Y0 + ROWS - 1 - r, 0xff000000 | (a * 0x60 / 255) << 16 | a << 8 | (a * 0x60 / 255)); }
	}
}

/* 네거티브 반전 미리보기 (오른쪽 위): 채널마다 범위를 펴서 뒤집는다. 필름 스캔 때 양화가 어떻게 나올지 대략 보는 용도 */
static void draw_neg(const unsigned char *f)
{
	enum { W = 240, H = 160 };
	const int X0 = win_w - W - 8, Y0 = 44;
	static unsigned hist[3][256];
	int lo[3], hi[3], x, y, c, v[3];
	unsigned total = 0;
	memset(hist, 0, sizeof hist);
	for (y = 24; y < FRAME_H - 24; y += 6) for (x = 36; x < FRAME_W - 36; x += 6) { yuv_rgb(f, x, y, v); for (c = 0; c < 3; c++) hist[c][v[c]]++; total++; }
	for (c = 0; c < 3; c++) {
		unsigned acc = 0;
		for (lo[c] = 0; lo[c] < 255 && acc + hist[c][lo[c]] < total / 200; lo[c]++) acc += hist[c][lo[c]];
		acc = 0;
		for (hi[c] = 255; hi[c] > lo[c] + 1 && acc + hist[c][hi[c]] < total / 200; hi[c]--) acc += hist[c][hi[c]];
	}
	fill(X0 - 2, Y0 - 2, W + 4, H + 4, 0xff202020);
	for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
		int o[3];
		yuv_rgb(f, x * 3, y * 3, v);
		for (c = 0; c < 3; c++) { o[c] = 255 - (v[c] - lo[c]) * 255 / (hi[c] - lo[c]); o[c] = o[c] < 0 ? 0 : o[c] > 255 ? 255 : o[c]; }
		pix[(size_t)(Y0 + y) * win_w + X0 + x] = 0xff000000 | (uint32_t)o[0] << 16 | (uint32_t)o[1] << 8 | (uint32_t)o[2];
	}
}

/* 스팟 미터: 가운데 작은 상자의 평균 밝기와 R, G, B */
static void draw_spot(const unsigned char *f)
{
	enum { B = 36 };
	const int X0 = (FRAME_W - B) / 2, Y0 = (FRAME_H - B) / 2;
	long sum[4] = { 0, 0, 0, 0 };
	int x, y, v[3], n = 0;
	char t[40];
	for (y = Y0; y < Y0 + B; y += 2) for (x = X0; x < X0 + B; x += 2) { yuv_rgb(f, x, y, v); sum[0] += f[(size_t)y * FRAME_W + x]; sum[1] += v[0]; sum[2] += v[1]; sum[3] += v[2]; n++; }
	fill(X0 - 1, Y0 - 1, B + 2, 1, 0xffffffff); fill(X0 - 1, Y0 + B, B + 2, 1, 0xffffffff);
	fill(X0 - 1, Y0 - 1, 1, B + 2, 0xffffffff); fill(X0 + B, Y0 - 1, 1, B + 2, 0xffffffff);
	snprintf(t, sizeof t, "Y %ld  %ld%%", sum[0] / n, sum[0] * 100 / n / 255);
	text_outline(X0 - 40, Y0 + B + 8, t, 2, 0xffffffff, 0xc0000000, 1);
	snprintf(t, sizeof t, "%ld %ld %ld", sum[1] / n, sum[2] / n, sum[3] / n);
	text_outline(X0 - 40, Y0 + B + 28, t, 2, 0xffe0e0e0, 0xc0000000, 1);
}

/* 전자 수평계: 가속도계 (bma_2XX accel_data "x, y, z", mg).
 * 2026-12-02 실기: 카메라를 가로로 바로 세웠을 때 (라이브 뷰에 방이 바로 선 모습) 값이 (-2, 4, -1035), 눕혀 두었을 때 (-17, 1033, -24).
 * 그래서 z 가 위아래 (바로 세우면 -1g), y 가 렌즈 축, x 가 좌우. 좌우 기울기는 x 와 z 로, 앞뒤 기울기는 y 로 본다.
 * ang = 좌우로 돌아간 각 전체 (도, 센서 값 그대로. 가로로 바로 세우면 0, 세로로 세우면 ±90, 거꾸로면 ±180), pitch = 앞뒤 (렌즈가 위를 보면 +) */
static int level_read(double *ang, double *pitch)
{
	const char *path = getenv("NXOSD_ACCEL");
	FILE *fp = fopen(path ? path : "/sys/devices/platform/bma_2XX/accel_data", "r");
	int ax, ay, az;
	double g;
	if (!fp) return -1;
	if (fscanf(fp, "%d, %d, %d", &ax, &ay, &az) != 3) { fclose(fp); return -1; }
	fclose(fp);
	g = sqrt((double)ax * ax + (double)ay * ay + (double)az * az);
	if (g < 100) return -1;
	*ang = atan2((double)ax, (double)-az) * 180.0 / M_PI;
	*pitch = -asin(ay / g) * 180.0 / M_PI;
	return 0;
}
/* 가장 가까운 90도 자세 (가로, 세로) 에서 벗어난 각 (-45 ~ +45) */
static double fold90(double a) { return a - 90.0 * floor(a / 90.0 + 0.5); }

/* nxosd level0: 지금 좌우, 앞뒤 기울기 (0.4초 평균) 를 "x10 + 1000" 두 개로 찍는다. 순정 수평계로 수평을 맞춘 채 부르면 그 값이 영점
 * (conf/osd_lzero, osd_pzero). 센서가 몸체에 붙은 오차라서 가로든 세로든 같은 값을 쓴다 */
static int mode_level0(void)
{
	double r, p, sr = 0, sp = 0;
	int i, n = 0;
	for (i = 0; i < 8; i++) { if (level_read(&r, &p) == 0) { sr += fold90(r); sp += p; n++; } usleep(50000); }
	if (!n) return 2;
	printf("%d %d\n", (int)floor(sr / n * 10.0 + 0.5) + 1000, (int)floor(sp / n * 10.0 + 0.5) + 1000);
	return 0;
}

/* 선은 실제 수평선을 따라간다: 카메라가 돌아간 각 전체만큼 반대로 돈다. 그래서 세로로 세우면 선이 화면에서 세로가 된다 (실제로는 수평).
 * 예전에는 가장 가까운 90도 자세에서 벗어난 각만 그려서, 45도를 넘는 순간 선이 반대로 뒤집히고 세로 촬영에서는 선이 실제로 수직이었다
 * (2026-12-02 사용자 실기). 숫자와 색, 기준 눈금은 가장 가까운 자세 기준 (가로면 좌우 눈금, 세로면 위아래 눈금).
 * mode 1: 카메라를 오른쪽으로 기울이면 선은 왼쪽이 내려감 (사용자 실기로 정한 부호), 2: 반대. zero10, pzero10: 영점 (도 x 10, 센서 값 기준) */
static void draw_level(int mode, int zero10, int pzero10)
{
	static double ang_s, pitch_s;
	static int have;
	int cx = win_w / 2, cy = win_h / 2, dx, dy, k, sign = mode == 2 ? 1 : -1;
	double ang, pitch, d, dev;
	char t[32];
	uint32_t c;
	if (level_read(&ang, &pitch) != 0) return;
	ang = (ang - zero10 / 10.0) * sign; pitch -= pzero10 / 10.0;
	if (!have) { ang_s = ang; pitch_s = pitch; have = 1; }
	d = ang - ang_s; d -= 360.0 * floor(d / 360.0 + 0.5);                      /* ±180 을 넘나들어도 가까운 쪽으로 */
	ang_s += d * 0.5; ang_s -= 360.0 * floor(ang_s / 360.0 + 0.5);            /* 떨림 줄이기 */
	pitch_s += (pitch - pitch_s) * 0.5;
	dev = fold90(ang_s);
	k = (int)floor(ang_s / 90.0 + 0.5);                                      /* 가장 가까운 자세: 짝수 = 가로, 홀수 = 세로 */
	c = fabs(dev) < 0.6 ? 0xff30ff50 : 0xffffffff;
	if (k & 1) { fill(cx, cy - 190, 2, 30, 0xc0ffffff); fill(cx, cy + 160, 2, 30, 0xc0ffffff); }   /* 기준 눈금 */
	else { fill(cx - 190, cy, 30, 2, 0xc0ffffff); fill(cx + 160, cy, 30, 2, 0xc0ffffff); }
	if (fabs(pitch_s) > 60) {   /* 렌즈가 거의 위나 아래를 보면 좌우 기울기는 뜻이 없다 */
		text_outline(cx + 196, cy - 6, pitch_s > 0 ? "P+90" : "P-90", 2, 0xffffffff, 0xc0000000, 1);
		return;
	}
	dx = (int)floor(150 * cos(ang_s * M_PI / 180.0) + 0.5); dy = (int)floor(150 * sin(ang_s * M_PI / 180.0) + 0.5);
	line(cx - dx, cy - dy, cx + dx, cy + dy, c, 2);
	snprintf(t, sizeof t, "%+.1f P%+.0f", dev, pitch_s);
	text_outline(cx + 196, cy - 6, t, 2, c, 0xc0000000, 1);
}
static int mode_assist(const char *flagfile)
{
	struct flags fl;
	static unsigned char fbuf[FRAME_SIZE];
	double next_load = 0, tp[3] = { 0, 0, 0 }, acc[4] = { 0, 0, 0, 0 }, tprof = now();
	double period = getenv("NXOSD_PERIOD") ? atof(getenv("NXOSD_PERIOD")) : 0.1;   /* 라이브 뷰를 따라가는 표시 (제브라, 피킹, 폴스 컬러) 의 갱신 간격 */
	int once = dump_path != NULL, prof = getenv("NXOSD_PROF") != NULL, nacc = 0;
	if (!flags_load(flagfile, &fl) && access(flagfile, F_OK) != 0) flags_parse(flagfile, &fl);   /* 파일이 아니면 깃발 문자열로 */
	if (!fl.any) return 0;
	lv_init();
	/* 화면을 다 덮지 않는다: 720x480 을 다 덮는 창을 띄웠을 때 창 관리자가 카메라 앱을 "완전히 가려짐" 으로 보고 멈춰 세운 적이 있다
	 * (nxmenu, 2026-10-19 실기. 그때는 Xorg 가 죽었다). 이 창은 override-redirect 에 투명이라 해당이 안 될 수도 있지만 확인하지 않고 아래 2줄을 남긴다 */
	win_create(0, 0, (int)x_w, (int)x_h - 2);
	while (!stop) {
		double t0 = now();
		unsigned char *f;
		int dynamic;
		if (!once && t0 >= next_load) {
			if (access(flagfile, F_OK) == 0 && !flags_load(flagfile, &fl)) break;
			next_load = t0 + 1.0;
		}
		memset(pix, 0, (size_t)win_w * win_h * 4);
		/* 화면 끄기 중에는 아무것도 안 그림. 끄는 대신 어둡게 (덮개가 반투명) 일 때는 화면이 보이므로 그대로 그린다 (덮개 아래에서 같이 어두워짐) */
		if (access("/tmp/nx500ex-blackout.pid", F_OK) == 0 && access("/tmp/nx500ex-blackout.dim", F_OK) != 0) { win_flush_dirty(); usleep(500000); continue; }
		f = lv_pick();
		dynamic = fl.zebra || fl.peak || fl.falsec || fl.rgb || fl.wave || fl.neg || fl.spot || fl.level;
		/* 라이브 뷰가 멈춰 있으면 (재생 화면, 노출 중) 아무것도 안 그린다. 전에는 마지막 프레임의 빗금이 재생 화면 위에 남았다 (2026-12-02 사용자 실기) */
		if (!once && !lv_file && t0 - lv_last_change > 0.8) { win_flush_dirty(); usleep(150000); continue; }
		tp[0] = now();
		if (f && !lv_file && (fl.zebra || fl.peak || fl.falsec || fl.rgb || fl.wave || fl.neg || fl.spot)) {
			/* /dev/mem 매핑은 캐시가 안 걸려 화소마다 읽으면 수십 ms 가 든다. 한 번 통째로 복사해 놓고 읽는다 (색이 필요 없으면 밝기 평면만) */
			memcpy(fbuf, f, (fl.rgb || fl.neg || fl.spot) ? FRAME_SIZE : FRAME_W * FRAME_H);
			f = fbuf;
		}
		tp[1] = now();
		if (f) {
			if (fl.falsec) draw_false(f);
			if (fl.zebra) draw_zebra(f, fl.zebra);
			if (fl.peak) draw_peak(f);
		}
		if (fl.crop) draw_crop(fl.crop);
		if (fl.grid) draw_grid();
		if (f) {
			if (fl.rgb) draw_rgb(f);
			if (fl.wave) draw_wave(f);
			if (fl.neg) draw_neg(f);
			if (fl.spot) draw_spot(f);
		}
		if (fl.level) draw_level(fl.level, fl.lzero, fl.pzero);
		if (once) {
			FILE *o = fopen(dump_path, "wb");
			if (!o) die("dump");
			fwrite(pix, 4, (size_t)win_w * win_h, o);
			{ static uint32_t z[FRAME_W]; int i; for (i = win_h; i < (int)x_h; i++) fwrite(z, 4, FRAME_W, o); }
			fclose(o);
			return 0;
		}
		tp[2] = now();
		win_flush_dirty();
		if (prof) {
			double t = now();
			acc[0] += tp[1] - tp[0]; acc[1] += tp[2] - tp[1]; acc[2] += t - tp[2]; acc[3] += t - t0; nacc++;
			if (t - tprof >= 2.0) { fprintf(stderr, "assist %.1f fps: copy %.1f draw %.1f flush %.1f total %.1f ms\n", nacc / (t - tprof), acc[0] * 1000 / nacc, acc[1] * 1000 / nacc, acc[2] * 1000 / nacc, acc[3] * 1000 / nacc); acc[0] = acc[1] = acc[2] = acc[3] = 0; nacc = 0; tprof = t; }
		}
		{ double left = ((fl.zebra || fl.peak || fl.falsec) ? period : dynamic ? 0.15 : 1.0) - (now() - t0); if (left < 0.03) left = 0.03; usleep((useconds_t)(left * 1e6)); }
	}
	return 0;
}

/* 시험: 창이 입력 (터치) 을 막는지. 창을 만든 뒤 포인터가 지금 어느 창 위에 있다고 X 서버가 보는지 (QueryPointer 의 child) 를 묻는다.
 * 입력 영역을 비운 창이면 child 가 우리 창이 아니어야 한다. noshape = 1 이면 입력 영역을 비우지 않고 만들어 (대조용) child 가 우리 창이어야 한다.
 * 포인터 위치가 창 밖이면 판단할 수 없다 (그때는 창을 포인터 자리에 다시 만든다) */
static int mode_probe(int noshape)
{
	unsigned char r[32];
	uint32_t b[4], child;
	int px_, py_;
	b[0] = x_root; xreq(38, 0, b, 2, NULL, 0); xreply(r);
	px_ = (int16_t)(r[16] | (r[17] << 8)); py_ = (int16_t)(r[18] | (r[19] << 8));
	memcpy(&child, r + 12, 4);
	printf("PROBE pointer %d,%d child before 0x%x\n", px_, py_, child);
	if (px_ < 4) px_ = 4; if (py_ < 4) py_ = 4;
	win_create(px_ - 4, py_ - 4, 40, 40);
	if (noshape && shape_major >= 0) {   /* 입력 영역을 창 전체로 되돌림 (ShapeMask, 원본 None) */
		b[0] = 0 | (2u << 8); b[1] = win; b[2] = 0; b[3] = 0;
		xreq((unsigned char)shape_major, 2, b, 5, NULL, 0);
	}
	fill(0, 0, 40, 40, 0x60ff0000); win_flush();
	b[0] = x_root; xreq(38, 0, b, 2, NULL, 0); xreply(r);
	memcpy(&child, r + 12, 4);
	printf("PROBE win 0x%x noshape %d child after 0x%x -> %s\n", win, noshape, child, child == win ? "BLOCKS input" : "passes input");
	return 0;
}
