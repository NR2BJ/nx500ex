/*
 * nxosd: 카메라 화면 위에 투명 창으로 그리는 오버레이 (X11). 카메라 UI 위에 뜨고 입력 (터치, 키) 은 그대로 통과시킨다.
 * Xlib 없이 X 프로토콜을 직접 말한다 (정적 musl 바이너리, 카메라의 X 는 -ac 라 인증 없음, 소켓 /tmp/.X11-unix/X0).
 *
 *   nxosd info                     화면 구성 (루트 깊이, 32비트 비주얼, SHAPE 확장) 을 찍고 끝
 *   nxosd countdown N              가운데에 큰 숫자 N, N-1, ... 1 을 1초씩 보이고 끝 (셀프타이머)
 *   nxosd text "글" [초] [배율]    아래쪽에 글 한 줄 (ASCII 대문자, 숫자, 기호) 을 초 동안 보이고 끝
 *   nxosd hist [초]                R, G, B 채널별 히스토그램과 클리핑 비율 (라이브 뷰 버퍼, 0 = 죽을 때까지)
 *   nxosd box x y w h aarrggbb [초]  시험용 색 사각형
 *   nxosd assist <깃발 파일>       화면 보조. 깃발 파일 (한 줄, 쉼표로 나눔) 을 1초마다 다시 읽어 켜진 것만 그린다. 비면 끝.
 *                                  깃발: zebra[=문턱] peak false grid crop=<가로x1000/세로> rgb wave neg spot level[=-1]
 *                                  (제브라, 피킹, 폴스 컬러, 삼분할 격자, 크롭 마크, 채널 히스토그램, 웨이브폼, 네거 반전 미리보기, 스팟 미터, 수평계)
 *   시험: NXOSD_LVFILE=<NV12 파일> NXOSD_DUMP=<출력> 을 주면 X 없이 한 장만 그려 캔버스 (BGRA 720x480) 를 파일로 쓴다 (PC 에서 확인용)
 *
 * 창: override-redirect (창 관리자가 건드리지 않음), 깊이 32 비주얼이면 알파가 살아 라이브 뷰가 비친다.
 * 입력 통과: SHAPE 확장의 입력 영역을 빈 것으로 (ShapeInput). 죽을 때는 소켓이 닫히며 창도 사라진다.
 * 라이브 뷰: 표시용 NV12 720x480 버퍼 네 곳 (/dev/mem, nxweb 와 같은 주소) 중 방금 바뀐 것.
 */
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

/* ---------- X11 ---------- */
static int xfd = -1;
static unsigned xseq, xid_base, xid_mask, xid_next;
static unsigned x_root, x_root_visual, x_root_depth, x_w, x_h, x_maxreq, x_argb_visual;
static int x_errors, x_verbose;

static void die(const char *m) { fprintf(stderr, "nxosd: %s (%s)\n", m, strerror(errno)); exit(2); }

static void xwrite(const void *b, size_t n)
{
	const char *p = b;
	while (n) {
		ssize_t k = write(xfd, p, n);
		if (k < 0) { if (errno == EINTR) continue; die("X write"); }
		p += k; n -= (size_t)k;
	}
}

static void xread(void *b, size_t n)
{
	char *p = b;
	while (n) {
		ssize_t k = read(xfd, p, n);
		if (k < 0) { if (errno == EINTR) continue; die("X read"); }
		if (k == 0) { errno = 0; die("X closed"); }
		p += k; n -= (size_t)k;
	}
}

static unsigned xid(void) { return xid_base | (xid_next++ & xid_mask); }

/* 요청 하나를 보낸다. words = 4바이트 단위 길이 (머리 포함) */
static void xreq(unsigned char op, unsigned char data, const uint32_t *body, unsigned words, const void *extra, size_t extra_len)
{
	uint32_t head = op | ((uint32_t)data << 8) | ((uint32_t)(words + (extra_len + 3) / 4) << 16);
	static const char pad[3];
	xwrite(&head, 4);
	if (words > 1) xwrite(body, (words - 1) * 4);
	if (extra_len) { xwrite(extra, extra_len); if (extra_len & 3) xwrite(pad, 4 - (extra_len & 3)); }
	xseq++;
}

/* 응답 하나를 기다린다 (그 사이 온 오류는 세고, 이벤트는 버림). reply 에 32바이트 */
static void xreply(unsigned char *reply)
{
	unsigned char b[32];
	for (;;) {
		xread(b, 32);
		if (b[0] == 1) {
			uint32_t extra; memcpy(&extra, b + 4, 4);
			memcpy(reply, b, 32);
			while (extra--) { char t[4]; xread(t, 4); }
			return;
		}
		if (b[0] == 0) {
			x_errors++;
			if (x_verbose) fprintf(stderr, "X error code=%d major=%d minor=%d seq=%d\n", b[1], b[10], b[8] | (b[9] << 8), b[2] | (b[3] << 8));
		}
	}
}

/* 왕복 한 번 (GetInputFocus) 으로 앞의 요청이 다 처리되게 하고 오류를 걷는다 */
static void xsync(void) { unsigned char r[32]; xreq(43, 0, NULL, 1, NULL, 0); xreply(r); }

static void xconnect(void)
{
	struct sockaddr_un a;
	unsigned char h[8], *d, *p;
	uint16_t vlen, len;
	int nformats, i, j, ndepths;
	static const unsigned char hello[12] = { 'l', 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	xfd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (xfd < 0) die("socket");
	memset(&a, 0, sizeof a); a.sun_family = AF_UNIX; strcpy(a.sun_path, "/tmp/.X11-unix/X0");
	if (connect(xfd, (struct sockaddr *)&a, sizeof a) < 0) die("X connect");
	xwrite(hello, 12);
	xread(h, 8);
	memcpy(&len, h + 6, 2);
	d = malloc((size_t)len * 4 + 4);
	xread(d, (size_t)len * 4);
	if (h[0] != 1) { errno = 0; die("X refused"); }
	memcpy(&xid_base, d + 4, 4); memcpy(&xid_mask, d + 8, 4);
	memcpy(&vlen, d + 16, 2);
	{ uint16_t m; memcpy(&m, d + 18, 2); x_maxreq = m; }
	nformats = d[21];
	p = d + 32 + ((vlen + 3) & ~3) + nformats * 8;      /* 첫 화면 */
	memcpy(&x_root, p, 4);
	{ uint16_t w, hh; memcpy(&w, p + 20, 2); memcpy(&hh, p + 22, 2); x_w = w; x_h = hh; }
	memcpy(&x_root_visual, p + 32, 4);
	x_root_depth = p[38]; ndepths = p[39];
	p += 40;
	for (i = 0; i < ndepths; i++) {
		int depth = p[0]; uint16_t nv; memcpy(&nv, p + 2, 2);
		p += 8;
		for (j = 0; j < nv; j++, p += 24) {
			uint32_t vid, rm; memcpy(&vid, p, 4); memcpy(&rm, p + 8, 4);
			if (x_verbose) printf("depth %d visual 0x%x class %d red 0x%x\n", depth, vid, p[4], rm);
			if (depth == 32 && p[4] == 4 && !x_argb_visual) x_argb_visual = vid;   /* TrueColor */
		}
	}
	free(d);
}

static unsigned win, gc, win_depth;
static const char *dump_path;   /* 시험: X 없이 캔버스만 */
static uint32_t *prev;
static int win_x, win_y, win_w, win_h, shape_major = -1;
static uint32_t *pix;
static double now(void);
static unsigned shm_major, shm_seg;   /* MIT-SHM 으로 붙였으면 pix 가 공유 메모리 */

static void win_create(int x, int y, int w, int h)
{
	uint32_t b[16];
	unsigned visual = x_root_visual, cmap = 0;
	unsigned char r[32];
	if (dump_path) { win_x = x; win_y = y; win_w = w; win_h = h; pix = calloc((size_t)w * h, 4); return; }
	win_depth = x_root_depth;
	if (x_root_depth != 32 && x_argb_visual) {
		visual = x_argb_visual; win_depth = 32; cmap = xid();
		b[0] = cmap; b[1] = x_root; b[2] = visual;
		xreq(78, 0, b, 4, NULL, 0);                    /* CreateColormap */
	}
	win = xid(); win_x = x; win_y = y; win_w = w; win_h = h;
	b[0] = win; b[1] = x_root;
	b[2] = (uint32_t)(x & 0xffff) | ((uint32_t)(y & 0xffff) << 16);
	b[3] = (uint32_t)w | ((uint32_t)h << 16);
	b[4] = 0 | (1u << 16);                             /* 테두리 0, InputOutput */
	b[5] = visual;
	b[6] = 0x2 | 0x8 | 0x200 | (cmap ? 0x2000 : 0);    /* 배경 픽셀, 테두리 픽셀, override-redirect, 컬러맵 */
	b[7] = 0; b[8] = 0; b[9] = 1; b[10] = cmap;
	xreq(1, (unsigned char)win_depth, b, cmap ? 12 : 11, NULL, 0);   /* CreateWindow */
	gc = xid();
	b[0] = gc; b[1] = win; b[2] = 0;
	xreq(55, 0, b, 4, NULL, 0);                        /* CreateGC */
	/* 입력 통과: SHAPE 확장의 입력 영역을 빈 것으로 */
	b[0] = 5;                                          /* 이름 길이 */
	xreq(98, 0, b, 2, "SHAPE", 5);                     /* QueryExtension */
	xreply(r);
	if (r[8]) {
		shape_major = r[9];
		b[0] = 0 | (2u << 8);                          /* op Set, kind Input */
		b[1] = win; b[2] = 0;
		xreq((unsigned char)shape_major, 1, b, 4, NULL, 0);   /* ShapeRectangles, 사각형 0개 */
	}
	/* 그림은 MIT-SHM 공유 메모리로 넘긴다. 소켓 PutImage 로 한 장 (1.4 MB) 씩 보내면 커널 복사에 CPU 를 다 써서
	 * 화면 보조가 초당 5장을 못 넘었다 (2026-12-02 실기: 시스템 시간 44%, flush 100~150 ms). 안 되면 예전처럼 소켓으로 */
	pix = NULL;
	if (!getenv("NXOSD_NOSHM")) {
		b[0] = 7; xreq(98, 0, b, 2, "MIT-SHM", 7); xreply(r);
		if (r[8]) {
			int id = shmget(IPC_PRIVATE, (size_t)w * h * 4, IPC_CREAT | 0666);
			void *m = id >= 0 ? shmat(id, NULL, 0) : (void *)-1;
			if (m != (void *)-1) {
				int e0 = x_errors;
				shm_major = r[9]; shm_seg = xid();
				b[0] = shm_seg; b[1] = (uint32_t)id; b[2] = 0;
				xreq((unsigned char)shm_major, 1, b, 4, NULL, 0);   /* ShmAttach */
				xsync();
				if (x_errors == e0) { pix = m; memset(pix, 0, (size_t)w * h * 4); } else { shm_seg = 0; shmdt(m); }
			}
			if (id >= 0) shmctl(id, IPC_RMID, NULL);           /* 서버가 붙은 뒤에 지움 표시: 우리가 죽어도 남지 않는다 */
		}
	}
	if (!pix) pix = calloc((size_t)w * h, 4);
	b[0] = win; xreq(8, 0, b, 2, NULL, 0);             /* MapWindow */
	xsync();
}

/* 창 모양을 사각형 목록으로 자른다 (합성이 없을 때 창이 덮는 자리의 카메라 UI 를 지우지 않도록). n = 0 이면 안 자름 */
static void win_shape(const int16_t *rects, int n)
{
	uint32_t b[3];
	if (shape_major < 0 || n <= 0) return;
	b[0] = 0 | (0u << 8); b[1] = win; b[2] = 0;       /* op Set, kind Bounding */
	xreq((unsigned char)shape_major, 1, b, 4, rects, (size_t)n * 8);
}

/* 화면 어둡게 덮개 (화면 전체를 덮는 box) 가 자기 창 번호와 pid 를 여기 적는다.
 * 다른 nxosd 창 (수평계, 피킹, 글자) 은 맨 위가 아니라 덮개 바로 아래로 올라가 같이 어두워진다.
 * 예전에는 양쪽이 번갈아 맨 위로 올라와 nxosd 그림만 밝게 남았다 (2026-12-03 사용자 확인) */
#define COVER_FILE "/tmp/nxosd-cover"

static unsigned cover_win(void)
{
	char t[64], proc[32];
	unsigned w = 0; int pid = 0, n, fd = open(COVER_FILE, O_RDONLY);
	if (fd < 0) return 0;
	n = (int)read(fd, t, sizeof t - 1); close(fd);
	if (n <= 0) return 0;
	t[n] = 0;
	if (sscanf(t, "%x %d", &w, &pid) != 2 || !w || w == win) return 0;
	snprintf(proc, sizeof proc, "/proc/%d", pid);
	if (access(proc, F_OK)) return 0;                  /* 덮개가 죽고 파일만 남은 경우 */
	return w;
}

static void cover_mark(int on)
{
	char t[64];
	if (on) {
		int fd = open(COVER_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd < 0) return;
		snprintf(t, sizeof t, "%x %d\n", win, (int)getpid());
		if (write(fd, t, strlen(t)) < 0) { /* 못 적으면 예전처럼 동작 */ }
		close(fd);
	} else {
		unsigned w = 0; int fd = open(COVER_FILE, O_RDONLY), n;
		if (fd < 0) return;
		n = (int)read(fd, t, sizeof t - 1); close(fd);
		if (n > 0) { t[n] = 0; sscanf(t, "%x", &w); }
		if (w == win) unlink(COVER_FILE);              /* 다른 덮개가 덮어쓴 표식은 두고 간다 */
	}
}

static void win_raise(void)
{
	uint32_t b[4];
	unsigned cw;
	if (dump_path) return;
	cw = cover_win();
	if (cw) {
		b[0] = win; b[1] = 0x20 | 0x40; b[2] = cw; b[3] = 1;   /* sibling = 덮개, stack-mode Below: 덮개 바로 아래 */
		xreq(12, 0, b, 5, NULL, 0);
		return;
	}
	b[0] = win; b[1] = 0x40; b[2] = 0;                 /* stack-mode Above */
	xreq(12, 0, b, 4, NULL, 0);
}

/* 캔버스의 y0 <= y < y1 줄을 창에 올린다 (요청 길이 한도에 맞춰 띠로 나눠서) */
/* 줄 y0..y1 의 가로 x0..x1 을 창에 보낸다. 공유 메모리면 그 사각형만 (합성 관리자가 다시 섞는 넓이가 줄어든다), 소켓이면 줄 전체 */
static void put_rect(int y0, int y1, int x0, int x1)
{
	int rows_max = (int)((x_maxreq * 4 - 24) / ((size_t)win_w * 4)), y = y0;
	if (rows_max < 1) rows_max = 1;
	if (shm_seg) {
		uint32_t b[9];
		b[0] = win; b[1] = gc;
		b[2] = (uint32_t)win_w | ((uint32_t)win_h << 16);          /* 전체 크기 */
		b[3] = (uint32_t)x0 | ((uint32_t)y0 << 16);                /* 원본 x, y */
		b[4] = (uint32_t)(x1 - x0) | ((uint32_t)(y1 - y0) << 16);  /* 원본 너비, 높이 */
		b[5] = (uint32_t)x0 | ((uint32_t)y0 << 16);                /* 대상 x, y */
		b[6] = win_depth | (2u << 8);                              /* 깊이, ZPixmap, send-event 0 */
		b[7] = shm_seg; b[8] = 0;                                  /* 오프셋 */
		xreq((unsigned char)shm_major, 3, b, 10, NULL, 0);         /* ShmPutImage */
		return;
	}
	while (y < y1) {
		int rows = y1 - y > rows_max ? rows_max : y1 - y;
		uint32_t b[5];
		b[0] = win; b[1] = gc;
		b[2] = (uint32_t)win_w | ((uint32_t)rows << 16);
		b[3] = 0 | ((uint32_t)y << 16);
		b[4] = 0 | (win_depth << 8);                   /* left-pad 0, 깊이 */
		xreq(72, 2, b, 6, pix + (size_t)y * win_w, (size_t)rows * win_w * 4);   /* PutImage ZPixmap */
		y += rows;
	}
}
static void put_rows(int y0, int y1) { put_rect(y0, y1, 0, win_w); }

static void win_flush(void)
{
	if (dump_path) return;
	win_raise();
	put_rows(0, win_h);
	xsync();
}

/* 지난번과 달라진 줄만 올린다 (전체 화면 창용). 돌려주는 값은 올린 줄 수 */
static int win_flush_dirty(void)
{
	int y, n = 0, start = -1;
	size_t rb = (size_t)win_w * 4;
	if (dump_path) return 0;
	if (!prev) { prev = calloc((size_t)win_w * win_h, 4); win_raise(); put_rows(0, win_h); memcpy(prev, pix, rb * win_h); xsync(); return win_h; }
	{
		int bx0 = win_w, bx1 = 0;
		for (y = 0; y <= win_h; y++) {
			const uint32_t *a = pix + (size_t)y * win_w, *b = prev + (size_t)y * win_w;
			int diff = y < win_h && memcmp(a, b, rb) != 0;
			if (diff) {
				int l = 0, r = win_w - 1;
				while (a[l] == b[l]) l++;
				while (a[r] == b[r]) r--;
				if (l < bx0) bx0 = l;
				if (r + 1 > bx1) bx1 = r + 1;
				if (start < 0) start = y;
			}
			/* 바뀐 줄이 이어지는 묶음마다 (또는 64줄마다) 그 가로 범위만 보낸다 */
			if (start >= 0 && (!diff || y - start >= 64)) {
				int end = diff ? y + 1 : y;
				put_rect(start, end, bx0, bx1);
				memcpy(prev + (size_t)start * win_w, pix + (size_t)start * win_w, rb * (end - start));
				n += end - start; start = -1; bx0 = win_w; bx1 = 0;
			}
		}
	}
	{ static double last_raise; double t = now(); if (t - last_raise > 1.0) { win_raise(); last_raise = t; } }   /* 매번 올리면 바뀐 게 없어도 28 ms 가 든다 (실기) */
	xsync();
	return n;
}

/* ---------- 그리기 ---------- */
static void fill(int x, int y, int w, int h, uint32_t c)
{
	int i, j;
	for (j = y; j < y + h; j++) {
		if (j < 0 || j >= win_h) continue;
		for (i = x; i < x + w; i++) if (i >= 0 && i < win_w) pix[(size_t)j * win_w + i] = c;
	}
}

/* 5x7 글꼴 (열 단위, 비트 0 이 윗줄). 0x20 ~ 0x5a */
static const unsigned char FONT[][5] = {
	{0,0,0,0,0},{0,0,0x5f,0,0},{0,7,0,7,0},{0x14,0x7f,0x14,0x7f,0x14},{0x24,0x2a,0x7f,0x2a,0x12},{0x23,0x13,8,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0,5,3,0,0},
	{0,0x1c,0x22,0x41,0},{0,0x41,0x22,0x1c,0},{0x14,8,0x3e,8,0x14},{8,8,0x3e,8,8},{0,0x50,0x30,0,0},{8,8,8,8,8},{0,0x60,0x60,0,0},{0x20,0x10,8,4,2},
	{0x3e,0x51,0x49,0x45,0x3e},{0,0x42,0x7f,0x40,0},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4b,0x31},{0x18,0x14,0x12,0x7f,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3c,0x4a,0x49,0x49,0x30},{1,0x71,9,5,3},
	{0x36,0x49,0x49,0x49,0x36},{6,0x49,0x49,0x29,0x1e},{0,0x36,0x36,0,0},{0,0x56,0x36,0,0},{8,0x14,0x22,0x41,0},{0x14,0x14,0x14,0x14,0x14},{0,0x41,0x22,0x14,8},{2,1,0x51,9,6},
	{0x32,0x49,0x79,0x41,0x3e},{0x7e,0x11,0x11,0x11,0x7e},{0x7f,0x49,0x49,0x49,0x36},{0x3e,0x41,0x41,0x41,0x22},{0x7f,0x41,0x41,0x22,0x1c},{0x7f,0x49,0x49,0x49,0x41},{0x7f,9,9,9,1},{0x3e,0x41,0x49,0x49,0x7a},
	{0x7f,8,8,8,0x7f},{0,0x41,0x7f,0x41,0},{0x20,0x40,0x41,0x3f,1},{0x7f,8,0x14,0x22,0x41},{0x7f,0x40,0x40,0x40,0x40},{0x7f,2,0xc,2,0x7f},{0x7f,4,8,0x10,0x7f},{0x3e,0x41,0x41,0x41,0x3e},
	{0x7f,9,9,9,6},{0x3e,0x41,0x51,0x21,0x5e},{0x7f,9,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{1,1,0x7f,1,1},{0x3f,0x40,0x40,0x40,0x3f},{0x1f,0x20,0x40,0x20,0x1f},{0x3f,0x40,0x38,0x40,0x3f},
	{0x63,0x14,8,0x14,0x63},{7,8,0x70,8,7},{0x61,0x51,0x49,0x45,0x43},
};

/* 글 한 줄. s 배율, 글자 간격 6s. 돌려주는 값은 그린 너비 */
static int text(int x, int y, const char *t, int s, uint32_t c)
{
	int x0 = x;
	for (; *t; t++, x += 6 * s) {
		int ch = (unsigned char)*t, col, row;
		if (ch >= 'a' && ch <= 'z') ch -= 32;
		if (ch < 0x20 || ch > 0x5a) ch = '?';
		for (col = 0; col < 5; col++)
			for (row = 0; row < 7; row++)
				if (FONT[ch - 0x20][col] & (1 << row)) fill(x + col * s, y + row * s, s, s, c);
	}
	return x - x0;
}

/* 테두리 있는 글 (어두운 그림자를 사방에 먼저) */
static void text_outline(int x, int y, const char *t, int s, uint32_t c, uint32_t shadow, int o)
{
	int dx, dy;
	for (dy = -o; dy <= o; dy += o) for (dx = -o; dx <= o; dx += o) if (dx || dy) text(x + dx, y + dy, t, s, shadow);
	text(x, y, t, s, c);
}

/* ---------- 라이브 뷰 ---------- */
#define FRAME_W 720
#define FRAME_H 480
#define FRAME_SIZE (FRAME_W * FRAME_H * 3 / 2)
static const off_t LV_ADDR[] = { 0xbbaea500, 0xbbb68e00, 0xbbbe7700, 0xbba6bc00 };
#define NLV 4
static unsigned char *lv_map[NLV];
static unsigned lv_hash[NLV];
static int lv_cur = -1;
static double lv_last_change;   /* 어느 버퍼든 내용이 바뀐 마지막 시각 (라이브 뷰가 살아 있는지) */

static unsigned char *lv_file;

static void lv_init(void)
{
	int fd, i;
	if (getenv("NXOSD_LVFILE")) {
		FILE *f = fopen(getenv("NXOSD_LVFILE"), "rb");
		if (!f) die("NXOSD_LVFILE");
		lv_file = malloc(FRAME_SIZE);
		if (fread(lv_file, 1, FRAME_SIZE, f) != FRAME_SIZE) die("lv file short");
		fclose(f);
		return;
	}
	fd = open("/dev/mem", O_RDONLY | O_SYNC);
	if (fd < 0) die("/dev/mem");
	lv_last_change = now();
	for (i = 0; i < NLV; i++) {
		off_t pa = LV_ADDR[i] & ~(off_t)4095;
		void *p = mmap(NULL, FRAME_SIZE + 4096, PROT_READ, MAP_SHARED, fd, pa);
		lv_map[i] = p == MAP_FAILED ? NULL : (unsigned char *)p + (LV_ADDR[i] - pa);
	}
	close(fd);
}

static unsigned char *lv_pick(void)
{
	int i, j, pass;
	if (lv_file) return lv_file;
	for (pass = 0; pass < 2; pass++) {
		for (i = 0; i < NLV; i++) {
			unsigned h = 0;
			if (!lv_map[i]) continue;
			/* 밝기 평면 전체에서 61 바이트마다 떠서 섞는다 (nxweb 과 같은 방법). 첫 두 줄의 합만 보면 움직임 없는 어두운 장면에서
			 * 새 프레임이 와도 값이 같아 낡은 버퍼를 계속 골랐다 (2026-12-02 nxweb 실기) */
			for (j = 0; j < FRAME_W * FRAME_H; j += 61) h = h * 31 + lv_map[i][j];
			if (!h) h = 1;
			if (lv_hash[i] != 0 && h != lv_hash[i]) { lv_cur = i; lv_last_change = now(); }
			lv_hash[i] = h;
		}
		if (lv_cur >= 0) break;
		usleep(40000);
	}
	if (lv_cur < 0 && lv_map[0]) lv_cur = 0;
	return lv_cur >= 0 ? lv_map[lv_cur] : NULL;
}

/* ---------- 모드 ---------- */
static volatile sig_atomic_t stop;
static void on_sig(int s) { (void)s; stop = 1; }

static double now(void) { struct timeval t; gettimeofday(&t, NULL); return t.tv_sec + t.tv_usec / 1e6; }

static int mode_countdown(int n)
{
	const int S = 26, W = 2 * 6 * S + 16, H = 7 * S + 16;
	win_create(((int)x_w - W) / 2, ((int)x_h - H) / 2 - 20, W, H);
	for (; n >= 1 && !stop; n--) {
		char t[8]; int tw;
		double until = now() + 1.0;
		snprintf(t, sizeof t, "%d", n);
		tw = (int)strlen(t) * 6 * S - S;
		memset(pix, 0, (size_t)win_w * win_h * 4);
		text_outline((W - tw) / 2, 8, t, S, n <= 3 ? 0xffff5030 : 0xffffffff, 0xc0000000, 4);
		win_flush();
		while (now() < until && !stop) usleep(20000);
	}
	return 0;
}

static int mode_text(const char *msg, double sec, int s)
{
	int tw = (int)strlen(msg) * 6 * s, W = tw + 4 * s, H = 11 * s;
	double until = now() + sec;
	if (W > (int)x_w) W = (int)x_w;
	win_create(((int)x_w - W) / 2, (int)x_h - H - 60, W, H);
	fill(0, 0, W, H, 0xb0000000);
	text(2 * s, 2 * s, msg, s, 0xffffffff);
	win_flush();
	while ((sec <= 0 || now() < until) && !stop) { usleep(200000); win_raise(); xsync(); }
	return 0;
}

static int mode_box(int x, int y, int w, int h, uint32_t c, double sec)
{
	double until = now() + sec;
	int cover = x <= 0 && y <= 0 && x + w >= (int)x_w && y + h >= (int)x_h;   /* 화면 전체를 덮으면 덮개 */
	win_create(x, y, w, h);
	if (cover) cover_mark(1);
	fill(0, 0, w, h, c);
	win_flush();
	/* 화면 어둡게 (반투명 검정 덮개) 로도 쓴다: 나중에 뜬 창 (팝업, 메뉴) 이 위로 올라오면 그것만 밝으므로 2초마다 다시 맨 위로 */
	while (now() < until && !stop) {
		static double last_raise;
		usleep(100000);
		if (now() - last_raise > 2.0) { win_raise(); xsync(); last_raise = now(); }
	}
	if (cover) cover_mark(0);
	return 0;
}

/* 채널별 히스토그램. 라이브 뷰를 4 화소 간격으로 떠 RGB 로 바꿔 (BT.601 전범위) 128 칸으로 센다 */
static int mode_hist(double sec)
{
	enum { BINS = 128, GH = 44, PAD = 6, LBL = 62 };
	const int W = PAD + BINS + PAD + LBL, H = PAD + 3 * (GH + PAD);
	static const uint32_t COL[3] = { 0xffff4040, 0xff40e040, 0xff5080ff };
	static const char NAME[3] = { 'R', 'G', 'B' };
	double until = now() + sec;
	lv_init();
	win_create((int)x_w - W - 8, (int)x_h - H - 70, W, H);
	while ((sec <= 0 || now() < until) && !stop) {
		unsigned hist[3][BINS], clip[3] = { 0, 0, 0 }, total = 0, peak;
		int mx[3] = { 0, 0, 0 }, c, i, x, y;
		unsigned char *f = lv_pick();
		memset(hist, 0, sizeof hist);
		if (f) for (y = 0; y < FRAME_H; y += 4) {
			const unsigned char *yp = f + (size_t)y * FRAME_W, *uv = f + (size_t)FRAME_W * FRAME_H + (size_t)(y / 2) * FRAME_W;
			for (x = 0; x < FRAME_W; x += 4) {
				int Y = yp[x], U = uv[x & ~1] - 128, V = uv[(x & ~1) + 1] - 128, v[3];
				v[0] = Y + ((359 * V) >> 8);
				v[1] = Y - ((88 * U + 183 * V) >> 8);
				v[2] = Y + ((454 * U) >> 8);
				for (c = 0; c < 3; c++) {
					int k = v[c] < 0 ? 0 : v[c] > 255 ? 255 : v[c];
					hist[c][k >> 1]++;
					if (k >= 250) clip[c]++;
					if (k > mx[c]) mx[c] = k;
				}
				total++;
			}
		}
		memset(pix, 0, (size_t)win_w * win_h * 4);
		fill(0, 0, W, H, 0xa0000000);
		for (c = 0; c < 3; c++) {
			int gy = PAD + c * (GH + PAD);
			char t[16];
			unsigned pct10 = total ? clip[c] * 1000 / total : 0;
			peak = 1;
			for (i = 1; i < BINS - 1; i++) if (hist[c][i] > peak) peak = hist[c][i];   /* 양 끝 칸은 눈금에서 뺌 */
			fill(PAD, gy + GH, BINS, 1, 0xff808080);
			for (i = 0; i < BINS; i++) {
				int hgt = (int)((unsigned long long)hist[c][i] * GH / peak);
				if (hgt > GH) hgt = GH;
				fill(PAD + i, gy + GH - hgt, 1, hgt, COL[c]);
			}
			if (pct10 >= 5) fill(PAD + BINS - 3, gy, 3, GH, 0xffffffff);          /* 0.5% 넘게 날아가면 오른쪽 끝에 흰 막대 */
			snprintf(t, sizeof t, "%c %d", NAME[c], mx[c]);
			text(PAD + BINS + PAD, gy + 2, t, 2, COL[c]);
			snprintf(t, sizeof t, "%u.%u%%", pct10 / 10, pct10 % 10);
			text(PAD + BINS + PAD, gy + 22, t, 2, pct10 >= 5 ? 0xffffffff : 0xffa0a0a0);
		}
		win_flush();
		usleep(250000);
	}
	return 0;
}

#include "assist.inc"
#include "motion.inc"

int main(int argc, char **argv)
{
	struct sigaction sa;
	if (argc < 2) { fprintf(stderr, "nxosd info | countdown N | text MSG [sec] [scale] | hist [sec] | box x y w h aarrggbb [sec] | assist FLAGS | motion [pm=10 t=0 zone=0 thr=12 flash=0]\n"); return 1; }
	memset(&sa, 0, sizeof sa); sa.sa_handler = on_sig;
	sigaction(SIGTERM, &sa, NULL); sigaction(SIGINT, &sa, NULL); sigaction(SIGHUP, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);
	if (getenv("NXOSD_V") || !strcmp(argv[1], "info")) x_verbose = 1;
	if (!strcmp(argv[1], "motion")) return mode_motion(argc, argv);   /* X 없이 돈다 */
	if (!strcmp(argv[1], "level0")) return mode_level0();
	dump_path = getenv("NXOSD_DUMP");
	if (dump_path) { x_w = 720; x_h = 480; } else xconnect();
	if (!strcmp(argv[1], "info")) {
		unsigned char r[32]; uint32_t b[1] = { 5 };
		printf("root 0x%x %ux%u depth %u visual 0x%x argb_visual 0x%x maxreq %u\n", x_root, x_w, x_h, x_root_depth, x_root_visual, x_argb_visual, x_maxreq);
		xreq(98, 0, b, 2, "SHAPE", 5); xreply(r);
		printf("SHAPE present %d major %d\n", r[8], r[9]);
		if (r[8]) { unsigned char q[32]; xreq(r[9], 0, NULL, 1, NULL, 0); xreply(q); printf("SHAPE version %d.%d\n", q[8] | (q[9] << 8), q[10] | (q[11] << 8)); }
		{ static const char *en[] = { "MIT-SHM", "Composite", "RENDER", "DAMAGE", "XFIXES", "DRI2", "XVideo", "BIG-REQUESTS" }; unsigned e;
		  for (e = 0; e < sizeof en / sizeof *en; e++) { uint32_t q[1] = { (uint32_t)strlen(en[e]) }; xreq(98, 0, q, 2, en[e], strlen(en[e])); xreply(r); printf("%s present %d major %d\n", en[e], r[8], r[9]); } }
		return 0;
	}
	if (!strcmp(argv[1], "countdown")) mode_countdown(argc > 2 ? atoi(argv[2]) : 5);
	else if (!strcmp(argv[1], "text")) mode_text(argc > 2 ? argv[2] : "NXOSD", argc > 3 ? atof(argv[3]) : 3, argc > 4 ? atoi(argv[4]) : 3);
	else if (!strcmp(argv[1], "hist")) mode_hist(argc > 2 ? atof(argv[2]) : 0);
	else if (!strcmp(argv[1], "assist") && argc > 2) mode_assist(argv[2]);
	else if (!strcmp(argv[1], "probe")) mode_probe(argc > 2 ? atoi(argv[2]) : 0);
	else if (!strcmp(argv[1], "box") && argc >= 7) mode_box(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), (uint32_t)strtoul(argv[6], NULL, 16), argc > 7 ? atof(argv[7]) : 3);
	else return 1;
	if (x_errors) fprintf(stderr, "nxosd: X errors %d\n", x_errors);
	(void)win_shape;
	return 0;
}
