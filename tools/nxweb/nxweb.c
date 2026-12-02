/*
 * nxweb: nx500ex 웹 원격 (브라우저에서 라이브 뷰, 키 조작, 상태, 사진 보기). 포트 80.
 *   nxweb [-p 포트] [-r 웹 루트] [-s scripts 폴더] [-d]
 *
 * 정적 파일: <웹 루트>/ (index.html, app.js ...). 경로에 .. 은 거부.
 * API (모두 GET, 응답에 Access-Control-Allow-Origin: *):
 *   /lv            라이브 뷰 한 장, NV12 원본 720x480 (518400 바이트). /lv?low=1 은 Y 를 가로세로 반으로 줄인 259200 바이트
 *                  (Y 360x240 + 원래 UV 360x240). 헤더 X-Width, X-Height. 라이브 뷰가 없으면 204.
 *   /lv.jpg[?s=2][&q=60]   라이브 뷰 한 장을 JPEG 으로 (s=2 는 360x240). 원본의 1/10 ~ 1/30 크기. 헤더 X-Ms 는 만드는 데 걸린 시간
 *   /lv.mjpg[?s=2][&q=60][&fps=8]   라이브 뷰를 JPEG 스트림 (multipart/x-mixed-replace) 으로. <img> 에 그대로 넣으면 된다.
 *                  스트림은 자식 프로세스가 보낸다 (그동안 다른 요청을 받으려고). 한 번에 하나: 새 스트림이 오면 앞의 것을 끝낸다.
 *                  자식은 nice 0 으로 돈다 (&nice=N 으로 바꿈. 서버 자신은 nice 10 인데 그대로면 초당 장수가 2/3 로 떨어진다).
 *                  2026-12-02 실기 (카메라 CPU 는 코어 하나): 720x480 q60 한 장에 CPU 21 ms, 18 KB. nice 0 에서 초당 12 장 이상,
 *                  360x240 은 한 장 8 ms, 6 KB, 초당 20 장 이상. 원본 NV12 (/lv) 는 한 장 518 KB 라 초당 3~5 장이었다
 *                  보내는 동안 /tmp/nx500ex-webstream.pid 가 있다 (자동 화면 끄기가 이것으로 보는 중인지 안다)
 *   /osd           카메라 화면 (X 루트 창, xwd) 의 UI 겹침. 투명 픽셀을 건너뛰는 RLE: [u32 건너뛸 픽셀 수][u32 픽셀 수][BGRA...] 반복.
 *                  헤더 X-Width, X-Height. 카메라 UI 는 투명 바탕 위에 그려져 있어 (실기: 345600 중 불투명 5천~2만) 수십 KB 로 줄어든다.
 *                  화면 끄기 (검은 창) 중에는 204.
 *   /fb            /dev/fb0 원본 (64x64 라 OSD 아님, 시험용). 헤더 X-Width, X-Height, X-Bpp, X-Stride
 *   /key?k=이름[&a=click|push|release]   카메라 키 (st key <a> <이름>). 기본 click
 *   /touch?x=&y=[&a=click|push|release]   화면 터치 (st key touch <a> x y). 좌표는 카메라 화면 720x480 기준
 *   /run?s=이름    <scripts>/<이름>.sh 를 뒤에서 실행 (메뉴 동작과 같음)
 *   /status        JSON: 다이얼, 드라이브, 배터리, 동영상, IP, 가동 시간, 부하
 *   /actions       <scripts>/actions.list 그대로 (웹 화면의 동작 버튼 목록)
 *   /dcim          JSON: /mnt/mmc/DCIM 의 파일 (이름 내림차순 = 새 것부터, 최대 200). o 는 EXIF 방향 (1, 3, 6, 8)
 *   /dcim/<폴더>/<파일>          그 파일 (JPG, SRW, MP4).
 *                  ?thumb=1 이면 안에 든 작은 미리보기 (JPG 는 EXIF 것, SRW 는 320x216 내장 JPEG. 몇 KB)
 *                  ?preview=2 는 같은 것을 1/4 크기로 (1620x1080, DC 와 낮은 AC 셋).
 *                  ?preview=1 이면 큰 그림 (JPG 는 자신, SRW 는 6480x4320 내장 JPEG) 의 DC 계수만 풀어 만든 1/8 크기 JPEG (810x540, 방향대로 돌림).
 *                  풀 수 없으면 큰 그림을 그대로 보낸다
 *   /tar?f=<폴더/파일>,<폴더/파일>,...   고른 파일들을 tar 하나로 (압축 없음, 브라우저에서 한 번에 내려받기). 최대 64개
 *
 * 라이브 뷰 원리 (상류 nx-remote-controller-mod 의 liveview.c 와 같음): 카메라 앱이 표시용 NV12 프레임을 고정된 물리 주소 네 곳에
 * 번갈아 쓴다. /dev/mem 으로 네 곳을 매핑해 두고, 요청 때마다 내용이 바뀐 버퍼 (방금 쓰인 것) 를 고른다.
 * 한 번에 한 요청씩 처리한다 (단일 코어, 카메라 앱이 CPU 를 많이 쓰므로 스레드를 늘려도 빨라지지 않는다).
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define FRAME_W 720
#define FRAME_H 480
#define FRAME_SIZE (FRAME_W * FRAME_H * 3 / 2)
#define MAP_LEN (FRAME_SIZE + 4096)
#ifndef DCIM
#define DCIM "/mnt/mmc/DCIM"
#endif
#define STREAM_PID "/tmp/nx500ex-webstream.pid"

#include "jpg.inc"

static const off_t LV_ADDR[] = { 0xbbaea500, 0xbbb68e00, 0xbbbe7700, 0xbba6bc00 };
#define NLV ((int)(sizeof LV_ADDR / sizeof LV_ADDR[0]))

static int debug;
static const char *webroot = "/mnt/mmc/nx500ex/www";
static const char *scripts = "/mnt/mmc/nx500ex/scripts";
static unsigned char *lv_map[NLV];
static unsigned lv_hash[NLV];
static int lv_cur = -1;
static unsigned lv_changes;          /* 버퍼가 바뀐 것을 본 횟수 (그대로면 라이브 뷰가 멈춘 것: 재생 화면 등) */
static int listen_fd = -1;

static void logf_(const char *fmt, ...)
{
	va_list ap;
	if (!debug) return;
	va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
	fputc('\n', stderr);
}

/* ---------- 소켓 출력 ---------- */
static int send_all(int fd, const void *buf, size_t len)
{
	const char *p = buf;
	while (len > 0) {
		ssize_t n = write(fd, p, len);
		if (n < 0) { if (errno == EINTR) continue; return -1; }
		p += n; len -= n;
	}
	return 0;
}

static int send_head(int fd, int code, const char *ctype, long clen, const char *extra)
{
	char h[1024];
	const char *msg = code == 200 ? "OK" : code == 204 ? "No Content" : code == 404 ? "Not Found" : code == 400 ? "Bad Request" : "Error";
	int n = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nConnection: close\r\nAccess-Control-Allow-Origin: *\r\n%s%s%s%s",
		code, msg, extra && strstr(extra, "Cache-Control") ? "" : "Cache-Control: no-store\r\n", ctype ? "Content-Type: " : "", ctype ? ctype : "", ctype ? "\r\n" : "");
	if (clen >= 0) n += snprintf(h + n, sizeof h - n, "Content-Length: %ld\r\n", clen);
	if (extra) n += snprintf(h + n, sizeof h - n, "%s", extra);
	n += snprintf(h + n, sizeof h - n, "\r\n");
	return send_all(fd, h, n);
}

static void send_text(int fd, int code, const char *ctype, const char *body)
{
	send_head(fd, code, ctype, (long)strlen(body), NULL);
	send_all(fd, body, strlen(body));
}

/* ---------- 라이브 뷰 ---------- */
static void lv_init(void)
{
	int fd = open("/dev/mem", O_RDWR | O_SYNC), i;
	if (fd < 0) { perror("/dev/mem"); return; }
	for (i = 0; i < NLV; i++) {
		off_t pa = LV_ADDR[i] & ~(off_t)4095;
		void *p = mmap(NULL, MAP_LEN, PROT_READ, MAP_SHARED, fd, pa);
		if (p == MAP_FAILED) { perror("mmap"); lv_map[i] = NULL; continue; }
		lv_map[i] = (unsigned char *)p + (LV_ADDR[i] - pa);
	}
	close(fd);
}

/* 방금 바뀐 버퍼를 고른다. 없으면 이전 것. 첫 요청은 두 번 훑어 (40 ms 간격) 바뀐 것을 찾고, 그래도 없으면 첫 버퍼 */
static void lv_scan(void)
{
	int i, j;
	for (i = 0; i < NLV; i++) {
		unsigned h = 0;
		if (!lv_map[i]) continue;
		/* 밝기 평면 전체에서 듬성듬성 (61 바이트마다, 약 5700 곳) 떠서 섞는다. 예전에는 첫 두 줄의 합만 봤는데, 움직임 없는 어두운 장면에서는
		 * 새 프레임이 와도 합이 같아 낡은 버퍼를 계속 골랐다 (2026-12-02 실기: 스트림이 초당 4.7 장에서 안 올라감) */
		for (j = 0; j < FRAME_W * FRAME_H; j += 61) h = h * 31 + lv_map[i][j];
		if (!h) h = 1;
		if (lv_hash[i] != 0 && h != lv_hash[i]) { lv_cur = i; lv_changes++; }
		lv_hash[i] = h;
	}
}

static unsigned char *lv_pick(void)
{
	lv_scan();
	if (lv_cur < 0) { usleep(40000); lv_scan(); }
	if (lv_cur < 0 && lv_map[0]) lv_cur = 0;
	return lv_cur >= 0 ? lv_map[lv_cur] : NULL;
}

static void handle_lv(int fd, int low)
{
	unsigned char *p = lv_pick();
	char extra[128];
	if (!p) { send_head(fd, 204, NULL, 0, NULL); return; }
	snprintf(extra, sizeof extra, "X-Width: %d\r\nX-Height: %d\r\nX-Low: %d\r\n", FRAME_W, FRAME_H, low);
	if (low) {
		static unsigned char ys[FRAME_W * FRAME_H / 4];
		int x, y, i = 0;
		for (y = 0; y < FRAME_H; y += 2)
			for (x = 0; x < FRAME_W; x += 2) ys[i++] = p[y * FRAME_W + x];
		send_head(fd, 200, "application/octet-stream", FRAME_W * FRAME_H / 4 * 3, extra);
		send_all(fd, ys, sizeof ys);
		send_all(fd, p + FRAME_W * FRAME_H, FRAME_W * FRAME_H / 2);
	} else {
		send_head(fd, 200, "application/octet-stream", FRAME_SIZE, extra);
		send_all(fd, p, FRAME_SIZE);
	}
}

/* ---------- 라이브 뷰 JPEG ---------- */
static int read_file(const char *path, char *buf, size_t size);
static struct jenc lv_enc;
static unsigned char lv_copy[FRAME_SIZE + 64];   /* 끝의 여유: NEON 이 UV 를 16 바이트씩 읽을 때 한 바이트 넘어간다 */
static unsigned char lv_jpg[512 * 1024];

static long ms_now(void) { struct timeval t; gettimeofday(&t, NULL); return (long)(t.tv_sec * 1000 + t.tv_usec / 1000); }

/* 프레임 하나를 JPEG 으로 (lv_jpg 에). 매핑한 메모리는 캐시가 안 걸려 읽기가 느리다 (518 KB 복사에 약 9 ms, 2026-12-02 실기).
 * 원래 크기: 먼저 통째로 복사한 뒤 인코딩 (찍히는 중인 프레임이 섞이는 시간을 줄이려고).
 * half (360x240): 짝수 줄만 읽어 가로로 두 칸씩 평균 (세로는 한 줄 건너뛰기). 읽는 양이 절반이라 그만큼 빠르다 */
static long lv_copy_ms;
static size_t lv_encode(const unsigned char *p, int half, int q)
{
	long t0 = ms_now();
	if (half) {
		static unsigned char ys[FRAME_W * FRAME_H / 4], us[FRAME_W * FRAME_H / 16 + 16], vs[FRAME_W * FRAME_H / 16 + 16];
		const unsigned char *uv = p + FRAME_W * FRAME_H;
		int x, y;
		for (y = 0; y < FRAME_H / 2; y++) {
			const unsigned char *r = p + y * 2 * FRAME_W;
			unsigned char *d = ys + y * (FRAME_W / 2);
#ifdef JPG_NEON
			for (x = 0; x < FRAME_W / 2; x += 8) vst1_u8(d + x, vrshrn_n_u16(vpaddlq_u8(vld1q_u8(r + x * 2)), 1));
#else
			for (x = 0; x < FRAME_W / 2; x++) d[x] = (unsigned char)((r[x * 2] + r[x * 2 + 1] + 1) >> 1);
#endif
		}
		for (y = 0; y < FRAME_H / 4; y++) {
			const unsigned char *r = uv + y * 2 * FRAME_W;
			unsigned char *du = us + y * (FRAME_W / 4), *dv = vs + y * (FRAME_W / 4);
			x = 0;
#ifdef JPG_NEON
			for (; x + 8 <= FRAME_W / 4; x += 8) {
				uint8x16x2_t a = vld2q_u8(r + x * 4);
				vst1_u8(du + x, vrshrn_n_u16(vpaddlq_u8(a.val[0]), 1)); vst1_u8(dv + x, vrshrn_n_u16(vpaddlq_u8(a.val[1]), 1));
			}
#endif
			for (; x < FRAME_W / 4; x++) { du[x] = (unsigned char)((r[x * 4] + r[x * 4 + 2] + 1) >> 1); dv[x] = (unsigned char)((r[x * 4 + 1] + r[x * 4 + 3] + 1) >> 1); }
		}
		lv_copy_ms = ms_now() - t0;
		return jpg_encode(&lv_enc, ys, FRAME_W / 2, us, vs, FRAME_W / 4, 1, FRAME_W / 2, FRAME_H / 2, q, lv_jpg, sizeof lv_jpg);
	}
	memcpy(lv_copy, p, FRAME_SIZE);
	lv_copy_ms = ms_now() - t0;
	return jpg_encode(&lv_enc, lv_copy, FRAME_W, lv_copy + FRAME_W * FRAME_H, lv_copy + FRAME_W * FRAME_H + 1, FRAME_W, 2, FRAME_W, FRAME_H, q, lv_jpg, sizeof lv_jpg);
}

static void handle_lvjpg(int fd, int half, int q)
{
	unsigned char *p = lv_pick();
	char extra[64];
	long t0 = ms_now();
	clock_t c0 = clock();
	size_t n;
	if (!p) { send_head(fd, 204, NULL, 0, NULL); return; }
	n = lv_encode(p, half, q);
	if (!n) { send_text(fd, 500, "text/plain", "encode failed"); return; }
	snprintf(extra, sizeof extra, "X-Ms: %ld (copy %ld, cpu %ld)\r\n", ms_now() - t0, lv_copy_ms, (long)((clock() - c0) * 1000 / CLOCKS_PER_SEC));
	send_head(fd, 200, "image/jpeg", (long)n, extra);
	send_all(fd, lv_jpg, n);
}

static volatile sig_atomic_t stream_stop;
static void on_stream_term(int s) { (void)s; stream_stop = 1; }

/* pid 파일에 적힌 스트림 자식이 아직 우리 것 (nxweb) 이면 끝낸다 */
static void stream_kill_old(void)
{
	char v[32], path[64], cmd[256];
	int pid;
	if (read_file(STREAM_PID, v, sizeof v) <= 0) return;
	pid = atoi(v);
	if (pid <= 1 || pid == getpid()) return;
	snprintf(path, sizeof path, "/proc/%d/cmdline", pid);
	if (read_file(path, cmd, sizeof cmd) > 0 && strstr(cmd, "nxweb")) kill(pid, SIGTERM);
}

static void handle_stream(int fd, int half, int q, int fps, int pri)
{
	static const char head[] = "HTTP/1.1 200 OK\r\nConnection: close\r\nAccess-Control-Allow-Origin: *\r\nCache-Control: no-store\r\n"
		"Content-Type: multipart/x-mixed-replace; boundary=nxf\r\n\r\n";
	pid_t pid;
	FILE *pf;
	unsigned last_changes = 0;
	long last_sent = 0, gap;
	struct sigaction sa;
	if (fps < 1) fps = 1;
	if (fps > 20) fps = 20;
	gap = 1000 / fps;
	stream_kill_old();
	pid = fork();
	if (pid < 0) { send_text(fd, 500, "text/plain", "fork failed"); return; }
	if (pid > 0) return;                              /* 부모: 소켓은 main 이 닫는다 (자식이 사본을 들고 있다) */
	if (listen_fd >= 0) close(listen_fd);
	setpriority(PRIO_PROCESS, 0, pri);
	memset(&sa, 0, sizeof sa); sa.sa_handler = on_stream_term;
	sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL);
	pf = fopen(STREAM_PID, "w");
	if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }
	if (send_all(fd, head, sizeof head - 1) == 0) {
		while (!stream_stop) {
			long t0 = ms_now(), left;
			unsigned char *p = lv_pick();
			char part[128];
			size_t n;
			int pl;
			if (!p) { usleep(500000); continue; }
			if (lv_changes == last_changes && t0 - last_sent < 1000) { usleep(30000); continue; }   /* 그림이 그대로면 (재생 화면 등) 1초에 한 장만 */
			n = lv_encode(p, half, q);
			if (!n) break;
			pl = snprintf(part, sizeof part, "--nxf\r\nContent-Type: image/jpeg\r\nContent-Length: %lu\r\n\r\n", (unsigned long)n);
			if (send_all(fd, part, (size_t)pl) < 0 || send_all(fd, lv_jpg, n) < 0 || send_all(fd, "\r\n", 2) < 0) break;
			last_changes = lv_changes; last_sent = t0;
			left = gap - (ms_now() - t0);
			if (left > 0) usleep((useconds_t)left * 1000);
		}
	}
	{ char v[32]; if (read_file(STREAM_PID, v, sizeof v) > 0 && atoi(v) == (int)getpid()) unlink(STREAM_PID); }
	close(fd);
	_exit(0);
}

/* ---------- 프레임 버퍼 ---------- */
static int read_file(const char *path, char *buf, size_t size)
{
	int fd = open(path, O_RDONLY), n;
	if (fd < 0) return -1;
	n = read(fd, buf, size - 1);
	close(fd);
	if (n < 0) return -1;
	buf[n] = 0;
	while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) buf[--n] = 0;
	return n;
}

static void handle_fb(int fd)
{
	char vs[64] = "", bpp[16] = "", st[16] = "", extra[256];
	int w = 0, h = 0, fb, b = 0, stride = 0;
	static unsigned char buf[65536];
	long total = 0;
	read_file("/sys/class/graphics/fb0/virtual_size", vs, sizeof vs);
	read_file("/sys/class/graphics/fb0/bits_per_pixel", bpp, sizeof bpp);
	read_file("/sys/class/graphics/fb0/stride", st, sizeof st);
	sscanf(vs, "%d,%d", &w, &h); b = atoi(bpp); stride = atoi(st);
	if (!stride) stride = w * b / 8;
	fb = open("/dev/fb0", O_RDONLY);
	if (fb < 0 || w <= 0 || h <= 0) { if (fb >= 0) close(fb); send_text(fd, 404, "text/plain", "no fb0"); return; }
	total = (long)stride * h;
	snprintf(extra, sizeof extra, "X-Width: %d\r\nX-Height: %d\r\nX-Bpp: %d\r\nX-Stride: %d\r\n", w, h, b, stride);
	send_head(fd, 200, "application/octet-stream", total, extra);
	while (total > 0) {
		int n = read(fb, buf, total < (long)sizeof buf ? (size_t)total : sizeof buf);
		if (n <= 0) break;
		if (send_all(fd, buf, n) < 0) break;
		total -= n;
	}
	close(fb);
}

/* ---------- OSD (X 화면) ---------- */
#define XWD_MAX (4 * 1024 * 1024)
static unsigned char xwd_buf[XWD_MAX];
static unsigned char osd_buf[XWD_MAX];

static unsigned be32(const unsigned char *p) { return ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

static void handle_osd(int fd)
{
	FILE *f;
	size_t n = 0, out = 0;
	unsigned hs, ncol, w, h, bpl, bpp, off, x, y, skip = 0;
	char extra[64];
	/* 화면 끄기 (검은 창) 중에는 화면 전체가 불투명한 검정이라 겹치면 라이브 뷰가 다 가려진다. 그때는 없음으로 답한다 */
	if (access("/tmp/nx500ex-blackout.pid", F_OK) == 0) { send_head(fd, 204, NULL, 0, NULL); return; }
	f = popen("xwd -root -display :0 -silent 2>/dev/null", "r");
	if (!f) { send_text(fd, 500, "text/plain", "xwd failed"); return; }
	while (n < XWD_MAX) {
		size_t r = fread(xwd_buf + n, 1, XWD_MAX - n, f);
		if (r == 0) break;
		n += r;
	}
	pclose(f);
	if (n < 100) { send_head(fd, 204, NULL, 0, NULL); return; }
	hs = be32(xwd_buf); w = be32(xwd_buf + 16); h = be32(xwd_buf + 20); bpp = be32(xwd_buf + 44); bpl = be32(xwd_buf + 48); ncol = be32(xwd_buf + 76);
	off = hs + ncol * 12;
	if (bpp != 32 || w > 2000 || h > 2000 || off + (size_t)bpl * h > n) { send_text(fd, 500, "text/plain", "xwd format"); return; }
	/* RLE: 알파 0 인 픽셀은 건너뛴 수로 세고, 불투명 픽셀은 행 안에서 이어지는 만큼 묶어 [skip][run][BGRA*run] */
	for (y = 0; y < h; y++) {
		const unsigned char *row = xwd_buf + off + (size_t)y * bpl;
		x = 0;
		while (x < w) {
			unsigned run;
			if (row[x * 4 + 3] == 0) { skip++; x++; continue; }
			run = 0;
			while (x + run < w && row[(x + run) * 4 + 3] != 0) run++;
			if (out + 8 + run * 4 > XWD_MAX) break;
			memcpy(osd_buf + out, &skip, 4); memcpy(osd_buf + out + 4, &run, 4); out += 8;
			memcpy(osd_buf + out, row + x * 4, run * 4); out += run * 4;
			skip = 0; x += run;
		}
	}
	snprintf(extra, sizeof extra, "X-Width: %u\r\nX-Height: %u\r\n", w, h);
	send_head(fd, 200, "application/octet-stream", (long)out, extra);
	send_all(fd, osd_buf, out);
}

/* ---------- 명령 실행 ---------- */
static int safe_name(const char *s)
{
	if (!*s) return 0;
	for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == '-')) return 0;
	return 1;
}

static void run_bg(char *const argv[])
{
	pid_t pid = fork();
	if (pid == 0) {
		int nul = open("/dev/null", O_RDWR);
		if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
		setsid();
		execvp(argv[0], argv);
		_exit(127);
	}
}

static void handle_key(int fd, const char *k, const char *a)
{
	char *argv[5];
	if (!safe_name(k) || !safe_name(a)) { send_text(fd, 400, "text/plain", "bad key"); return; }
	argv[0] = "st"; argv[1] = "key"; argv[2] = (char *)a; argv[3] = (char *)k; argv[4] = NULL;
	run_bg(argv);
	send_text(fd, 200, "text/plain", "ok");
}

static void handle_touch(int fd, const char *xs, const char *ys, const char *a)
{
	char *argv[7], xb[16], yb[16];
	int x = atoi(xs), y = atoi(ys);
	if (!safe_name(a) || x < 0 || y < 0 || x >= 720 || y >= 480) { send_text(fd, 400, "text/plain", "bad touch"); return; }
	snprintf(xb, sizeof xb, "%d", x); snprintf(yb, sizeof yb, "%d", y);
	argv[0] = "st"; argv[1] = "key"; argv[2] = "touch"; argv[3] = (char *)a; argv[4] = xb; argv[5] = yb; argv[6] = NULL;
	run_bg(argv);
	send_text(fd, 200, "text/plain", "ok");
}

static void handle_run(int fd, const char *s)
{
	char path[512];
	char *argv[3];
	if (!safe_name(s)) { send_text(fd, 400, "text/plain", "bad name"); return; }
	snprintf(path, sizeof path, "%s/%s.sh", scripts, s);
	if (access(path, R_OK) != 0) { send_text(fd, 404, "text/plain", "no script"); return; }
	argv[0] = "sh"; argv[1] = path; argv[2] = NULL;
	run_bg(argv);
	send_text(fd, 200, "text/plain", "ok");
}

/* ---------- 상태 ---------- */
static void json_str(char *out, size_t size, const char *path, const char *key, int *first)
{
	char v[128];
	if (read_file(path, v, sizeof v) < 0) strcpy(v, "");
	snprintf(out + strlen(out), size - strlen(out), "%s\"%s\":\"%s\"", *first ? "" : ",", key, v);
	*first = 0;
}

static const char *mode_name(int m)
{
	static const char *names[] = { "Scene", "Auto", "P", "A", "S", "M", "C1", "C2", "SAS" };
	return (m >= 0 && m < 9) ? names[m] : "?";
}

static const char *drive_name(int d)
{
	static const char *names[] = { "1장", "연속", "고속 연속", "타이머", "브라케팅" };
	return (d >= 0 && d < 5) ? names[d] : "?";
}

static void handle_status(int fd)
{
	static char body[2048];
	char v[256], ip[64] = "";
	int mode = -1, drive = -1, level = -1, charging = 0;
	FILE *f;
	unsigned char b[32];
	int bf;
	/* NX500: 다이얼은 d5-keys, 배터리 단계는 sysman 의 공유 메모리 파일 (상류 status.c), 충전은 power_supply */
	if (read_file("/sys/devices/platform/d5-keys/dial_mode", v, sizeof v) > 0) mode = atoi(v);
	if (read_file("/sys/devices/platform/d5-keys/dial_drive", v, sizeof v) > 0) drive = atoi(v);
	bf = open("/var/run/memory/sysman/battery_status_low", O_RDONLY);
	if (bf >= 0) { if (read(bf, b, sizeof b) >= 5) level = b[4]; close(bf); }
	if (read_file("/sys/devices/platform/d5-adc-battery/power_supply/battery/charge_now", v, sizeof v) > 0) charging = atoi(v) == 1;
	f = popen("ip addr ls mlan0 2>/dev/null | sed -n 's/.*inet \\([0-9.]*\\).*/\\1/p'", "r");
	if (f) { if (!fgets(ip, sizeof ip, f)) ip[0] = 0; pclose(f); }
	ip[strcspn(ip, "\n")] = 0;
	body[0] = 0;
	snprintf(body, sizeof body, "{\"mode\":\"%s\",\"mode_n\":%d,\"drive\":\"%s\",\"drive_n\":%d,\"bat\":\"%d단계\",\"bat_level\":%d,\"charging\":\"%d\"",
		mode_name(mode), mode, drive_name(drive), drive, level, level, charging);
	{
		int first = 0;
		json_str(body, sizeof body, "/sys/kernel/debug/pmu/hevc/state", "hevc", &first);
		json_str(body, sizeof body, "/proc/uptime", "uptime", &first);
		json_str(body, sizeof body, "/proc/loadavg", "load", &first);
	}
	snprintf(body + strlen(body), sizeof body - strlen(body), ",\"ip\":\"%s\",\"lv\":%d}", ip, lv_cur >= 0);
	send_text(fd, 200, "application/json", body);
}

/* ---------- 사진 ---------- */
struct ent { char name[64]; long size; long mtime; int orient; };

/* 새 것부터: 이름 (폴더 100PHOTO.., 번호 SAM_0001..) 내림차순. 시각은 카메라 시계가 틀리면 순서가 깨져서 쓰지 않는다 (2026-10-26) */
static int ent_cmp(const void *a, const void *b)
{
	const struct ent *x = a, *y = b;
	return strcmp(y->name, x->name);
}

/* 사진 파일 안의 그림 위치: thumb = 작은 미리보기, big = 큰 JPEG (JPG 는 파일 전체, SRW 는 내장 JPEG), orient = EXIF 방향 */
struct imginfo { long thumb_off, thumb_len, big_off, big_len; int orient; };
static int img_info(int f, const char *name, long size, struct imginfo *o, int orient_only);

static void handle_dcim(int fd)
{
	static struct ent ents[2000];
	static char body[200 * 144 + 64];
	int n = 0, i, first = 1;
	DIR *d = opendir(DCIM);
	struct dirent *de;
	if (!d) { send_text(fd, 404, "application/json", "[]"); return; }
	while ((de = readdir(d)) != NULL && n < 2000) {
		char sub[512];
		DIR *d2;
		struct dirent *de2;
		if (de->d_name[0] == '.') continue;
		snprintf(sub, sizeof sub, "%s/%s", DCIM, de->d_name);
		d2 = opendir(sub);
		if (!d2) continue;
		while ((de2 = readdir(d2)) != NULL && n < 2000) {
			char path[1024];
			struct stat st;
			const char *ext = strrchr(de2->d_name, '.');
			if (de2->d_name[0] == '.' || !ext) continue;
			if (strcasecmp(ext, ".jpg") && strcasecmp(ext, ".srw") && strcasecmp(ext, ".mp4")) continue;
			snprintf(path, sizeof path, "%s/%s", sub, de2->d_name);
			if (stat(path, &st) != 0) continue;
			snprintf(ents[n].name, sizeof ents[n].name, "%s/%s", de->d_name, de2->d_name);
			ents[n].size = (long)st.st_size; ents[n].mtime = (long)st.st_mtime; ents[n].orient = 0;
			n++;
		}
		closedir(d2);
	}
	closedir(d);
	qsort(ents, n, sizeof ents[0], ent_cmp);
	body[0] = 0; strcat(body, "[");
	for (i = 0; i < n && i < 200; i++) {
		char path[1024];
		int f;
		struct imginfo ii;
		snprintf(path, sizeof path, "%s/%s", DCIM, ents[i].name);
		f = open(path, O_RDONLY);                      /* 방향만 읽는다 (파일 머리의 작은 읽기 몇 번) */
		if (f >= 0) { if (img_info(f, ents[i].name, ents[i].size, &ii, 1) == 0) ents[i].orient = ii.orient; close(f); }
		snprintf(body + strlen(body), sizeof body - strlen(body), "%s{\"n\":\"%s\",\"s\":%ld,\"t\":%ld,\"o\":%d}", first ? "" : ",", ents[i].name, ents[i].size, ents[i].mtime, ents[i].orient);
		first = 0;
	}
	strcat(body, "]");
	send_text(fd, 200, "application/json", body);
}

/* JPEG 안의 EXIF 미리보기 (IFD1 의 JPEGInterchangeFormat) 를 찾는다. 성공하면 오프셋과 길이 */
static int exif_thumb(int fd, long *off, long *len, int *orient)
{
	unsigned char b[65536 + 4];
	int n = pread(fd, b, sizeof b, 0), p = 2, le, i;
	long tiff, ifd0, nent, ifd1;
	if (n < 4 || b[0] != 0xFF || b[1] != 0xD8) return -1;
	while (p + 4 < n) {
		int marker = b[p + 1], seglen = (b[p + 2] << 8) | b[p + 3];
		if (b[p] != 0xFF) return -1;
		if (marker == 0xE1 && p + 10 < n && memcmp(b + p + 4, "Exif\0\0", 6) == 0) {
			tiff = p + 10;
			if (tiff + 8 > n) return -1;
			le = b[tiff] == 'I';
#define U16(o) ((long)(le ? (b[(o)] | (b[(o) + 1] << 8)) : ((b[(o)] << 8) | b[(o) + 1])))
#define U32(o) ((long)(le ? (b[(o)] | (b[(o) + 1] << 8) | (b[(o) + 2] << 16) | ((unsigned)b[(o) + 3] << 24)) : (((unsigned)b[(o)] << 24) | (b[(o) + 1] << 16) | (b[(o) + 2] << 8) | b[(o) + 3])))
			ifd0 = tiff + U32(tiff + 4);
			if (ifd0 + 2 > n) return -1;
			nent = U16(ifd0);
			if (ifd0 + 2 + nent * 12 + 4 > n) return -1;
			for (i = 0; i < nent; i++) if (U16(ifd0 + 2 + i * 12) == 0x0112 && orient) *orient = (int)U16(ifd0 + 2 + i * 12 + 8);
			ifd1 = tiff + U32(ifd0 + 2 + nent * 12);
			if (ifd1 <= tiff || ifd1 + 2 > n) return -1;
			nent = U16(ifd1);
			*off = *len = 0;
			for (i = 0; i < nent && ifd1 + 2 + i * 12 + 12 <= n; i++) {
				long e = ifd1 + 2 + i * 12, tag = U16(e), val = U32(e + 8);
				if (tag == 0x0201) *off = tiff + val;
				if (tag == 0x0202) *len = val;
			}
			return (*off > 0 && *len > 0) ? 0 : -1;
		}
		if (marker == 0xDA) return -1;
		p += 2 + seglen;
	}
	return -1;
}


/* TIFF (SRW) 의 IFD 하나: JPEG (0x201, 0x202) 이 있으면 후보로 넣고 SubIFD (0x14a) 를 따라간다. 다음 IFD 의 위치를 돌려준다 (없으면 0) */
static long tiff_ifd(int f, int le, long ifd, struct imginfo *o, int depth, int orient_only)
{
	unsigned char h[2], e[12 * 48 + 4];
	long n, i, joff = 0, jlen = 0, next;
#define T16(b) ((long)(le ? ((b)[0] | ((b)[1] << 8)) : (((b)[0] << 8) | (b)[1])))
#define T32(b) ((long)(le ? ((b)[0] | ((b)[1] << 8) | ((b)[2] << 16) | ((unsigned)(b)[3] << 24)) : (((unsigned)(b)[0] << 24) | ((b)[1] << 16) | ((b)[2] << 8) | (b)[3])))
	if (ifd <= 0 || depth > 2 || pread(f, h, 2, ifd) != 2) return 0;
	n = T16(h);
	if (n < 1 || n > 48 || pread(f, e, (size_t)n * 12 + 4, ifd + 2) != n * 12 + 4) return 0;
	for (i = 0; i < n; i++) {
		const unsigned char *t = e + i * 12;
		long tag = T16(t), cnt = T32(t + 4), val = T32(t + 8);
		if (tag == 0x0112 && depth == 0 && !o->orient) o->orient = (int)T16(t + 8);
		if (orient_only) continue;
		if (tag == 0x0201) joff = val;
		if (tag == 0x0202) jlen = val;
		if (tag == 0x014a) {
			unsigned char sub[16];
			long k;
			if (cnt == 1) tiff_ifd(f, le, val, o, depth + 1, 0);
			else if (cnt >= 2 && cnt <= 4 && pread(f, sub, (size_t)cnt * 4, val) == cnt * 4) for (k = 0; k < cnt; k++) tiff_ifd(f, le, T32(sub + k * 4), o, depth + 1, 0);
		}
	}
	if (joff > 0 && jlen > 0) {
		if (!o->thumb_len || jlen < o->thumb_len) { o->thumb_off = joff; o->thumb_len = jlen; }
		if (jlen > o->big_len) { o->big_off = joff; o->big_len = jlen; }
	}
	next = T32(e + n * 12);
	return next;
#undef T16
#undef T32
}

/* 파일 종류에 따라 그림 위치와 방향을 찾는다. orient_only 면 방향만 (목록용, 빠르게). 성공 0 */
static int img_info(int f, const char *name, long size, struct imginfo *o, int orient_only)
{
	const char *ext = strrchr(name, '.');
	memset(o, 0, sizeof *o);
	if (!ext) return -1;
	if (!strcasecmp(ext, ".jpg")) {
		long off = 0, len = 0;
		if (exif_thumb(f, &off, &len, &o->orient) == 0) { o->thumb_off = off; o->thumb_len = len; }
		o->big_off = 0; o->big_len = size;
	} else if (!strcasecmp(ext, ".srw")) {
		unsigned char h[8];
		int le, k;
		long ifd;
		if (pread(f, h, 8, 0) != 8 || (h[0] != 'I' && h[0] != 'M')) return -1;
		le = h[0] == 'I';
		ifd = le ? (long)(h[4] | (h[5] << 8) | (h[6] << 16) | ((unsigned)h[7] << 24)) : (long)(((unsigned)h[4] << 24) | (h[5] << 16) | (h[6] << 8) | h[7]);
		for (k = 0; k < (orient_only ? 1 : 3) && ifd > 0; k++) ifd = tiff_ifd(f, le, ifd, o, 0, orient_only);
	} else return -1;
	if (o->orient != 3 && o->orient != 6 && o->orient != 8) o->orient = 1;
	if (o->thumb_off + o->thumb_len > size || o->big_off + o->big_len > size) return -1;
	return 0;
}

static void send_range(int fd, int f, long off, long len)
{
	static unsigned char buf[65536];
	while (len > 0) {
		int n = pread(f, buf, len < (long)sizeof buf ? (size_t)len : sizeof buf, off);
		if (n <= 0) break;
		if (send_all(fd, buf, n) < 0) break;
		off += n; len -= n;
	}
}

/* 큰 JPEG 의 DC 계수만 풀어 1/8 크기 JPEG 을 만들어 보낸다. 보냈으면 0, 못 만들었으면 -1 (부른 쪽이 원본을 보낸다) */
static int send_preview(int fd, int f, const struct imginfo *ii, int s2)
{
	static struct jenc enc;
	unsigned char *in, *Y = NULL, *U = NULL, *V = NULL, *y2 = NULL, *u2 = NULL, *v2 = NULL, *out = NULL;
	int w, h, cw, ch, rc = -1;
	long t0 = ms_now(), t1;
	size_t n, cap;
	char extra[128];
	if (ii->big_len < 1024 || ii->big_len > 40L * 1024 * 1024) return -1;
	in = malloc((size_t)ii->big_len);
	if (!in) return -1;
	if (pread(f, in, (size_t)ii->big_len, ii->big_off) != ii->big_len || jpg_dc_decode(in, (size_t)ii->big_len, &Y, &U, &V, &w, &h, s2) != 0) { free(in); return -1; }
	free(in);
	t1 = ms_now();
	cw = (w + 1) / 2; ch = (h + 1) / 2;
	{ int a = cw, b = ch, c = cw, d = ch; y2 = jpg_rotate(Y, &w, &h, ii->orient); u2 = jpg_rotate(U, &a, &b, ii->orient); v2 = jpg_rotate(V, &c, &d, ii->orient); cw = a; }
	cap = (size_t)w * h * 2 + 4096;
	out = malloc(cap);
	if (y2 && u2 && v2 && out && (n = jpg_encode(&enc, y2, w, u2, v2, cw, 1, w, h, 82, out, cap)) > 0) {
		snprintf(extra, sizeof extra, "Cache-Control: max-age=86400\r\nX-Ms: %ld+%ld\r\nX-Size: %dx%d\r\n", t1 - t0, ms_now() - t1, w, h);
		send_head(fd, 200, "image/jpeg", (long)n, extra);
		send_all(fd, out, n);
		rc = 0;
	}
	free(Y); free(U); free(V); free(y2); free(u2); free(v2); free(out);
	return rc;
}

/* mode: 0 파일 그대로, 1 작은 미리보기, 2 큰 미리보기 (1/8), 3 더 큰 미리보기 (1/4, 넓은 화면용) */
static void handle_file(int fd, const char *rel, int mode)
{
	char path[1024];
	const char *ext = strrchr(rel, '.');
	const char *ctype = "application/octet-stream";
	int f;
	struct stat st;
	struct imginfo ii;
	if (strstr(rel, "..") || rel[0] == '/' || !ext) { send_text(fd, 400, "text/plain", "bad path"); return; }
	snprintf(path, sizeof path, "%s/%s", DCIM, rel);
	f = open(path, O_RDONLY);
	if (f < 0 || fstat(f, &st) != 0) { if (f >= 0) close(f); send_text(fd, 404, "text/plain", "no file"); return; }
	if (!strcasecmp(ext, ".jpg")) ctype = "image/jpeg";
	else if (!strcasecmp(ext, ".mp4")) ctype = "video/mp4";
	if (mode) {
		if (img_info(f, rel, (long)st.st_size, &ii, 0) != 0) { close(f); send_head(fd, 204, NULL, 0, NULL); return; }
		if (mode == 1) {
			if (ii.thumb_len <= 0 || ii.thumb_len == ii.big_len) send_head(fd, 204, NULL, 0, NULL);
			else { send_head(fd, 200, "image/jpeg", ii.thumb_len, "Cache-Control: max-age=86400\r\n"); send_range(fd, f, ii.thumb_off, ii.thumb_len); }
		} else if (ii.big_len < 1500000 || send_preview(fd, f, &ii, mode == 3) != 0) {   /* 작은 그림은 1/8 로 줄이면 너무 작아 그대로 보낸다 */
			if (ii.big_len > 0) { send_head(fd, 200, "image/jpeg", ii.big_len, NULL); send_range(fd, f, ii.big_off, ii.big_len); }
			else send_head(fd, 204, NULL, 0, NULL);
		}
		close(f);
		return;
	}
	send_head(fd, 200, ctype, (long)st.st_size, NULL);
	send_range(fd, f, 0, (long)st.st_size);
	close(f);
}

/* 고른 파일들을 tar (ustar, 압축 없음) 로 묶어 보낸다. JPEG 와 RAW 는 압축이 안 되므로 그대로가 가장 빠르다 */
static void tar_header(unsigned char *h, const char *name, long size, long mtime)
{
	unsigned sum = 0, i;
	memset(h, 0, 512);
	snprintf((char *)h, 100, "%s", name);
	memcpy(h + 100, "0000644\0", 8); memcpy(h + 108, "0000000\0", 8); memcpy(h + 116, "0000000\0", 8);
	snprintf((char *)h + 124, 12, "%011lo", size);
	snprintf((char *)h + 136, 12, "%011lo", mtime);
	memset(h + 148, ' ', 8);
	h[156] = '0';
	memcpy(h + 257, "ustar\0" "00", 8);
	for (i = 0; i < 512; i++) sum += h[i];
	snprintf((char *)h + 148, 8, "%06o", sum); h[155] = ' ';
}

static void handle_tar(int fd, const char *list)
{
	char names[64][96];
	long sizes[64], mtimes[64], total = 0;
	int n = 0, i;
	const char *p = list;
	static unsigned char buf[65536];
	unsigned char h[512];
	char extra[128];
	while (*p && n < 64) {
		const char *e = strchr(p, ',');
		size_t l = e ? (size_t)(e - p) : strlen(p);
		char path[1024];
		struct stat st;
		if (l > 0 && l < sizeof names[0]) {
			memcpy(names[n], p, l); names[n][l] = 0;
			if (!strstr(names[n], "..") && names[n][0] != '/') {
				snprintf(path, sizeof path, "%s/%s", DCIM, names[n]);
				if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
					sizes[n] = (long)st.st_size; mtimes[n] = (long)st.st_mtime;
					total += 512 + ((sizes[n] + 511) / 512) * 512;
					n++;
				}
			}
		}
		if (!e) break;
		p = e + 1;
	}
	if (n == 0) { send_text(fd, 404, "text/plain", "no files"); return; }
	total += 1024;
	snprintf(extra, sizeof extra, "Content-Disposition: attachment; filename=\"nx500-%ld.tar\"\r\n", (long)time(NULL));
	send_head(fd, 200, "application/x-tar", total, extra);
	for (i = 0; i < n; i++) {
		char path[1024];
		int f;
		long left = sizes[i], pad;
		snprintf(path, sizeof path, "%s/%s", DCIM, names[i]);
		tar_header(h, names[i], sizes[i], mtimes[i]);
		if (send_all(fd, h, 512) < 0) return;
		f = open(path, O_RDONLY);
		while (left > 0) {
			int r = f >= 0 ? read(f, buf, left < (long)sizeof buf ? (size_t)left : sizeof buf) : 0;
			if (r <= 0) { memset(buf, 0, sizeof buf); r = left < (long)sizeof buf ? (int)left : (int)sizeof buf; }
			if (send_all(fd, buf, r) < 0) { if (f >= 0) close(f); return; }
			left -= r;
		}
		if (f >= 0) close(f);
		pad = (512 - sizes[i] % 512) % 512;
		if (pad) { memset(buf, 0, pad); if (send_all(fd, buf, pad) < 0) return; }
	}
	memset(buf, 0, 1024);
	send_all(fd, buf, 1024);
}

static void handle_static_path(int fd, const char *path, const char *ctype)
{
	int f;
	struct stat st;
	long len;
	static unsigned char buf[65536];
	f = open(path, O_RDONLY);
	if (f < 0 || fstat(f, &st) != 0 || !S_ISREG(st.st_mode)) { if (f >= 0) close(f); send_text(fd, 404, "text/plain", "not found"); return; }
	len = (long)st.st_size;
	send_head(fd, 200, ctype, len, NULL);
	while (len > 0) {
		int n = read(f, buf, len < (long)sizeof buf ? (size_t)len : sizeof buf);
		if (n <= 0) break;
		if (send_all(fd, buf, n) < 0) break;
		len -= n;
	}
	close(f);
}

static void handle_static(int fd, const char *rel)
{
	char path[1024];
	const char *ext;
	const char *ctype = "application/octet-stream";
	if (!*rel) rel = "index.html";
	if (strstr(rel, "..")) { send_text(fd, 400, "text/plain", "bad path"); return; }
	snprintf(path, sizeof path, "%s/%s", webroot, rel);
	ext = strrchr(rel, '.');
	if (ext) {
		if (!strcmp(ext, ".html")) ctype = "text/html; charset=utf-8";
		else if (!strcmp(ext, ".js")) ctype = "application/javascript; charset=utf-8";
		else if (!strcmp(ext, ".css")) ctype = "text/css; charset=utf-8";
		else if (!strcmp(ext, ".png")) ctype = "image/png";
		else if (!strcmp(ext, ".svg")) ctype = "image/svg+xml";
		else if (!strcmp(ext, ".json")) ctype = "application/json";
		else if (!strcmp(ext, ".txt")) ctype = "text/plain; charset=utf-8";
	}
	handle_static_path(fd, path, ctype);
}

/* ---------- 요청 ---------- */
static const char *query_get(const char *q, const char *key, char *out, size_t size)
{
	size_t kl = strlen(key);
	const char *p = q;
	out[0] = 0;
	while (p && *p) {
		if (!strncmp(p, key, kl) && p[kl] == '=') {
			const char *e = strchr(p + kl + 1, '&');
			size_t l = e ? (size_t)(e - p - kl - 1) : strlen(p + kl + 1);
			if (l >= size) l = size - 1;
			memcpy(out, p + kl + 1, l); out[l] = 0;
			return out;
		}
		p = strchr(p, '&');
		if (p) p++;
	}
	return out;
}

static void handle(int fd)
{
	char req[2048], path[1024], v1[128], v2[64];
	char *q, *sp;
	int n = 0;
	struct timeval tv = { 3, 0 };
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
	tv.tv_sec = 15;
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
	/* 요청 줄과 헤더를 빈 줄까지 읽는다 */
	while (n < (int)sizeof req - 1) {
		int r = read(fd, req + n, sizeof req - 1 - n);
		if (r <= 0) break;
		n += r; req[n] = 0;
		if (strstr(req, "\r\n\r\n") || strstr(req, "\n\n")) break;
	}
	req[n] = 0;
	if (strncmp(req, "GET ", 4) != 0) { send_text(fd, 400, "text/plain", "GET only"); return; }
	sp = strchr(req + 4, ' ');
	if (!sp) { send_text(fd, 400, "text/plain", "bad request"); return; }
	*sp = 0;
	snprintf(path, sizeof path, "%s", req + 4);
	q = strchr(path, '?');
	if (q) *q++ = 0; else q = path + strlen(path);
	logf_("%s ? %s", path, q);

	if (!strcmp(path, "/lv")) handle_lv(fd, query_get(q, "low", v1, sizeof v1)[0] == '1');
	else if (!strcmp(path, "/lv.jpg") || !strcmp(path, "/lv.mjpg")) {
		int half = query_get(q, "s", v1, sizeof v1)[0] == '2', qual = atoi(query_get(q, "q", v1, sizeof v1)), fps = atoi(query_get(q, "fps", v2, sizeof v2));
		if (qual <= 0) qual = 60;
		if (path[4] == 'j') handle_lvjpg(fd, half, qual); else { char vn[8]; int pri = query_get(q, "nice", vn, sizeof vn)[0] ? atoi(vn) : 0; handle_stream(fd, half, qual, fps > 0 ? fps : 8, pri < 0 ? 0 : pri > 19 ? 19 : pri); }
	}
	else if (!strcmp(path, "/fb")) handle_fb(fd);
	else if (!strcmp(path, "/osd")) handle_osd(fd);
	else if (!strcmp(path, "/key")) { query_get(q, "k", v1, sizeof v1); query_get(q, "a", v2, sizeof v2); handle_key(fd, v1, v2[0] ? v2 : "click"); }
	else if (!strcmp(path, "/touch")) { char vx[16], vy[16]; query_get(q, "x", vx, sizeof vx); query_get(q, "y", vy, sizeof vy); query_get(q, "a", v2, sizeof v2); handle_touch(fd, vx, vy, v2[0] ? v2 : "click"); }
	else if (!strcmp(path, "/run")) handle_run(fd, query_get(q, "s", v1, sizeof v1));
	else if (!strcmp(path, "/status")) handle_status(fd);
	else if (!strcmp(path, "/actions")) { char p2[1024]; snprintf(p2, sizeof p2, "%s/actions.list", scripts); handle_static_path(fd, p2, "text/plain; charset=utf-8"); }
	else if (!strcmp(path, "/dcim")) handle_dcim(fd);
	else if (!strncmp(path, "/dcim/", 6)) handle_file(fd, path + 6, query_get(q, "thumb", v1, sizeof v1)[0] == '1' ? 1 : query_get(q, "preview", v2, sizeof v2)[0] == '1' ? 2 : v2[0] == '2' ? 3 : 0);
	else if (!strcmp(path, "/tar")) { static char lst[8192]; handle_tar(fd, query_get(q, "f", lst, sizeof lst)); }
	else handle_static(fd, path + 1);
}

int main(int argc, char **argv)
{
	int port = 80, opt, ls, one = 1;
	const char *snap = NULL;
	struct sockaddr_in sa;
	while ((opt = getopt(argc, argv, "p:r:s:dS:")) != -1) {
		if (opt == 'p') port = atoi(optarg);
		else if (opt == 'r') webroot = optarg;
		else if (opt == 's') scripts = optarg;
		else if (opt == 'd') debug = 1;
		else if (opt == 'S') snap = optarg;
		else { fprintf(stderr, "nxweb [-p port] [-r webroot] [-s scripts] [-d] | nxweb -S out.jpg\n"); return 1; }
	}
	signal(SIGPIPE, SIG_IGN);
	signal(SIGCHLD, SIG_IGN);
	lv_init();
	if (snap) {
		/* 라이브 뷰 스냅: 지금 화면 (720x480) 을 JPEG 한 장으로 쓰고 끝난다 (서버를 띄우지 않는다. scripts/lvsnap.sh) */
		unsigned char *p = lv_pick();
		size_t n = p ? lv_encode(p, 0, 92) : 0;
		FILE *f;
		if (!n) { fprintf(stderr, "nxweb: no live view\n"); return 2; }
		f = fopen(snap, "wb");
		if (!f || fwrite(lv_jpg, 1, n, f) != n || fclose(f) != 0) { perror(snap); return 1; }
		return 0;
	}
	ls = socket(AF_INET, SOCK_STREAM, 0);
	listen_fd = ls;
	setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
	memset(&sa, 0, sizeof sa);
	sa.sin_family = AF_INET; sa.sin_port = htons(port); sa.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0) { perror("bind"); return 1; }
	if (listen(ls, 8) < 0) { perror("listen"); return 1; }
	logf_("nxweb listening on %d, root %s", port, webroot);
	for (;;) {
		int fd = accept(ls, NULL, NULL);
		if (fd < 0) { if (errno == EINTR) continue; perror("accept"); break; }
		setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
		handle(fd);
		close(fd);
	}
	return 0;
}
