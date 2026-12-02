/*
 * jpg.inc: nxweb 가 쓰는 작은 JPEG 도구 (nxweb.c 가 include). 라이브러리 없이 정수 연산만 (카메라 빌드는 소프트 플로트).
 *   jpg_encode     베이스라인 JPEG 인코더, 4:2:0. 입력은 Y 평면과 U, V 평면 (NV12 처럼 섞여 있으면 간격 2)
 *   jpg_dc_decode  JPEG 의 DC 계수만 읽어 1/8 크기 그림을 만든다 (IDCT 없이 허프만만 풀어서 빠르다. 6480x4320 -> 810x540).
 *                  베이스라인 (SOF0, SOF1) 만. 프로그레시브는 실패로 돌려준다
 *   jpg_rotate     EXIF 방향 (3, 6, 8) 에 맞춰 평면을 돌린다
 */
#include <stdint.h>
#if defined(__ARM_NEON) && !defined(JPG_NO_NEON)
#include <arm_neon.h>
#define JPG_NEON 1
#endif

static const unsigned char JZZ[64] = {
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };
/* 행 순서 위치 -> 지그재그 번호 */
static const unsigned char JZI[64] = {
	0, 1, 5, 6, 14, 15, 27, 28, 2, 4, 7, 13, 16, 26, 29, 42, 3, 8, 12, 17, 25, 30, 41, 43, 9, 11, 18, 24, 31, 40, 44, 53,
	10, 19, 23, 32, 39, 45, 52, 54, 20, 22, 33, 38, 46, 51, 55, 60, 21, 34, 37, 47, 50, 56, 59, 61, 35, 36, 48, 49, 57, 58, 62, 63 };
/* 표준 양자화 표 (JPEG 부속서 K, 행 순서) */
static const unsigned char JQL[64] = {
	16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
	18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99 };
static const unsigned char JQC[64] = {
	17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
	99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99 };
/* 표준 허프만 표 (부속서 K.3): 길이별 개수 16 + 값 */
static const unsigned char JH_DCL[] = { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const unsigned char JH_DCC[] = { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const unsigned char JH_ACL[] = { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d,
	0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08,
	0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
	0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
	0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
	0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6,
	0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
	0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa };
static const unsigned char JH_ACC[] = { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77,
	0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91,
	0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
	0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
	0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
	0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4,
	0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
	0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa };

/* ---------- 인코더 ---------- */
struct jenc {
	unsigned char *out; size_t cap, len;
	uint32_t acc; int nbits;
	unsigned short code[4][256]; unsigned char size[4][256];   /* 0 DC 밝기, 1 AC 밝기, 2 DC 색, 3 AC 색 */
	unsigned recip[2][64]; unsigned char q[2][64];             /* 지그재그 순서 */
	uint16_t nrec[2][64]; int32_t nsh[2][64];                  /* NEON 용: 행 순서. 계수 x nrec >> -nsh = 양자화 값 (AAN DCT 의 배율 포함) */
	int quality;
};

static void je_byte(struct jenc *e, int b) { if (e->len < e->cap) e->out[e->len++] = (unsigned char)b; }
static void je_word(struct jenc *e, int w) { je_byte(e, w >> 8); je_byte(e, w & 255); }
static void je_bits(struct jenc *e, unsigned code, int size)
{
	e->acc = (e->acc << size) | (code & ((1u << size) - 1)); e->nbits += size;
	while (e->nbits >= 8) {
		int b = (e->acc >> (e->nbits - 8)) & 255;
		je_byte(e, b); if (b == 255) je_byte(e, 0);
		e->nbits -= 8;
	}
}

static void je_huff(unsigned short *code, unsigned char *size, const unsigned char *tab)
{
	int l, i, k = 0; unsigned c = 0;
	memset(size, 0, 256);
	for (l = 1; l <= 16; l++) {
		for (i = 0; i < tab[l - 1]; i++, k++) { code[tab[16 + k]] = (unsigned short)c++; size[tab[16 + k]] = (unsigned char)l; }
		c <<= 1;
	}
}

static void je_init(struct jenc *e, int quality)
{
	int t, i, s;
	if (quality < 5) quality = 5;
	if (quality > 95) quality = 95;
	if (e->quality == quality) return;
	e->quality = quality;
	s = quality < 50 ? 5000 / quality : 200 - quality * 2;
	for (t = 0; t < 2; t++) for (i = 0; i < 64; i++) {
		int v = ((t ? JQC : JQL)[JZZ[i]] * s + 50) / 100;
		if (v < 1) v = 1;
		if (v > 255) v = 255;
		e->q[t][i] = (unsigned char)v;
		e->recip[t][i] = (1u << 18) / (unsigned)(v * 8) + 1;     /* fdct 결과는 8 배 */
		{
			/* NEON 쪽 DCT (AAN) 는 결과가 8 x aan[행] x aan[열] 배다. 나눌 값 D (x 2^14) 의 역수를 15 비트로 맞춰 둔다 */
			static const unsigned AAN[8] = { 16384, 22725, 21407, 19266, 16384, 12873, 8867, 4520 };
			int nat = JZZ[i], n = 15;
			uint64_t D = (uint64_t)v * ((AAN[nat >> 3] * AAN[nat & 7]) >> 14) * 8, r;
			while ((((uint64_t)1 << (n + 14)) / D) < 16384) n++;
			r = (((uint64_t)1 << (n + 14)) + D / 2) / D;
			e->nrec[t][nat] = (uint16_t)(r > 65535 ? 65535 : r); e->nsh[t][nat] = -n;
		}
	}
	je_huff(e->code[0], e->size[0], JH_DCL); je_huff(e->code[1], e->size[1], JH_ACL);
	je_huff(e->code[2], e->size[2], JH_DCC); je_huff(e->code[3], e->size[3], JH_ACC);
}

#ifndef JPG_NEON
/* 정수 DCT (IJG jfdctint 와 같은 방식, 결과는 8 배) */
static void je_fdct(int *d)
{
	int t0, t1, t2, t3, t4, t5, t6, t7, t10, t11, t12, t13, z1, z2, z3, z4, z5, i;
	int *p = d;
#define JDS(x, n) (((x) + (1 << ((n) - 1))) >> (n))
	for (i = 0; i < 8; i++, p += 8) {
		t0 = p[0] + p[7]; t7 = p[0] - p[7]; t1 = p[1] + p[6]; t6 = p[1] - p[6]; t2 = p[2] + p[5]; t5 = p[2] - p[5]; t3 = p[3] + p[4]; t4 = p[3] - p[4];
		t10 = t0 + t3; t13 = t0 - t3; t11 = t1 + t2; t12 = t1 - t2;
		p[0] = (t10 + t11) << 2; p[4] = (t10 - t11) << 2;
		z1 = (t12 + t13) * 4433;
		p[2] = JDS(z1 + t13 * 6270, 11); p[6] = JDS(z1 - t12 * 15137, 11);
		z1 = t4 + t7; z2 = t5 + t6; z3 = t4 + t6; z4 = t5 + t7; z5 = (z3 + z4) * 9633;
		t4 *= 2446; t5 *= 16819; t6 *= 25172; t7 *= 12299;
		z1 *= -7373; z2 *= -20995; z3 *= -16069; z4 *= -3196;
		z3 += z5; z4 += z5;
		p[7] = JDS(t4 + z1 + z3, 11); p[5] = JDS(t5 + z2 + z4, 11); p[3] = JDS(t6 + z2 + z3, 11); p[1] = JDS(t7 + z1 + z4, 11);
	}
	for (i = 0, p = d; i < 8; i++, p++) {
		t0 = p[0] + p[56]; t7 = p[0] - p[56]; t1 = p[8] + p[48]; t6 = p[8] - p[48]; t2 = p[16] + p[40]; t5 = p[16] - p[40]; t3 = p[24] + p[32]; t4 = p[24] - p[32];
		t10 = t0 + t3; t13 = t0 - t3; t11 = t1 + t2; t12 = t1 - t2;
		p[0] = JDS(t10 + t11, 2); p[32] = JDS(t10 - t11, 2);
		z1 = (t12 + t13) * 4433;
		p[16] = JDS(z1 + t13 * 6270, 15); p[48] = JDS(z1 - t12 * 15137, 15);
		z1 = t4 + t7; z2 = t5 + t6; z3 = t4 + t6; z4 = t5 + t7; z5 = (z3 + z4) * 9633;
		t4 *= 2446; t5 *= 16819; t6 *= 25172; t7 *= 12299;
		z1 *= -7373; z2 *= -20995; z3 *= -16069; z4 *= -3196;
		z3 += z5; z4 += z5;
		p[56] = JDS(t4 + z1 + z3, 15); p[40] = JDS(t5 + z2 + z4, 15); p[24] = JDS(t6 + z2 + z3, 15); p[8] = JDS(t7 + z1 + z4, 15);
	}
#undef JDS
}
#endif

#ifdef JPG_NEON
/* 8x8 을 전치 (v[k] 의 j 번째 <-> v[j] 의 k 번째) */
static inline void je_tr8(int16x8_t *v)
{
	int16x8x2_t a0 = vtrnq_s16(v[0], v[1]), a1 = vtrnq_s16(v[2], v[3]), a2 = vtrnq_s16(v[4], v[5]), a3 = vtrnq_s16(v[6], v[7]);
	int32x4x2_t b0 = vtrnq_s32(vreinterpretq_s32_s16(a0.val[0]), vreinterpretq_s32_s16(a1.val[0]));
	int32x4x2_t b1 = vtrnq_s32(vreinterpretq_s32_s16(a0.val[1]), vreinterpretq_s32_s16(a1.val[1]));
	int32x4x2_t b2 = vtrnq_s32(vreinterpretq_s32_s16(a2.val[0]), vreinterpretq_s32_s16(a3.val[0]));
	int32x4x2_t b3 = vtrnq_s32(vreinterpretq_s32_s16(a2.val[1]), vreinterpretq_s32_s16(a3.val[1]));
#define JC(x, y, f) vreinterpretq_s16_s32(vcombine_s32(f(x), f(y)))
	v[0] = JC(b0.val[0], b2.val[0], vget_low_s32); v[1] = JC(b1.val[0], b3.val[0], vget_low_s32);
	v[2] = JC(b0.val[1], b2.val[1], vget_low_s32); v[3] = JC(b1.val[1], b3.val[1], vget_low_s32);
	v[4] = JC(b0.val[0], b2.val[0], vget_high_s32); v[5] = JC(b1.val[0], b3.val[0], vget_high_s32);
	v[6] = JC(b0.val[1], b2.val[1], vget_high_s32); v[7] = JC(b1.val[1], b3.val[1], vget_high_s32);
#undef JC
}

/* AAN 빠른 DCT 한 방향 (IJG jfdctfst 와 같은 흐름, 16 비트). v[0..7] 이 입력 0..7, 각 벡터의 8 칸이 한꺼번에 계산된다 */
static inline void je_dct1(int16x8_t *v)
{
	int16x8_t t0 = vaddq_s16(v[0], v[7]), t7 = vsubq_s16(v[0], v[7]), t1 = vaddq_s16(v[1], v[6]), t6 = vsubq_s16(v[1], v[6]);
	int16x8_t t2 = vaddq_s16(v[2], v[5]), t5 = vsubq_s16(v[2], v[5]), t3 = vaddq_s16(v[3], v[4]), t4 = vsubq_s16(v[3], v[4]);
	int16x8_t t10 = vaddq_s16(t0, t3), t13 = vsubq_s16(t0, t3), t11 = vaddq_s16(t1, t2), t12 = vsubq_s16(t1, t2), z1, z2, z3, z4, z5, z11, z13;
	v[0] = vaddq_s16(t10, t11); v[4] = vsubq_s16(t10, t11);
	z1 = vqdmulhq_n_s16(vaddq_s16(t12, t13), 23170);                  /* x 0.7071 */
	v[2] = vaddq_s16(t13, z1); v[6] = vsubq_s16(t13, z1);
	t10 = vaddq_s16(t4, t5); t11 = vaddq_s16(t5, t6); t12 = vaddq_s16(t6, t7);
	z5 = vqdmulhq_n_s16(vsubq_s16(t10, t12), 12540);                  /* x 0.3827 */
	z2 = vaddq_s16(vqdmulhq_n_s16(t10, 17734), z5);                   /* x 0.5412 */
	z4 = vaddq_s16(vaddq_s16(t12, vqdmulhq_n_s16(t12, 10045)), z5);   /* x 1.3066 */
	z3 = vqdmulhq_n_s16(t11, 23170);
	z11 = vaddq_s16(t7, z3); z13 = vsubq_s16(t7, z3);
	v[5] = vaddq_s16(z13, z2); v[3] = vsubq_s16(z13, z2); v[1] = vaddq_s16(z11, z4); v[7] = vsubq_s16(z11, z4);
}
#endif

/* 8x8 블록 하나: 평면 p (간격 step) 의 (bx, by) 에서. 가장자리 밖은 끝 화소를 되풀이.
 * NEON 이 있으면 (카메라, Apple Silicon) DCT 와 양자화를 벡터로 한다 (카메라에서 한 장 인코딩이 스칼라의 절반 아래) */
static void je_block(struct jenc *e, const unsigned char *p, int stride, int step, int w, int h, int bx, int by, int tq, int th, int *pred)
{
	int16_t c[64];
	int i, x, y, run = 0, v, a, n, last = 0;
	int inside = bx + 8 <= w && by + 8 <= h;
#ifdef JPG_NEON
	int16x8_t r[8];
	unsigned char tmp[64];
	const uint8x8_t k128 = vdup_n_u8(128);
	if (!inside) {
		for (y = 0; y < 8; y++) {
			int yy = by + y < h ? by + y : h - 1;
			for (x = 0; x < 8; x++) { int xx = bx + x < w ? bx + x : w - 1; tmp[y * 8 + x] = p[(size_t)yy * stride + (size_t)xx * step]; }
		}
		for (y = 0; y < 8; y++) r[y] = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(tmp + y * 8), k128));
	} else if (step == 1) {
		const unsigned char *s = p + (size_t)by * stride + bx;
		for (y = 0; y < 8; y++, s += stride) r[y] = vreinterpretq_s16_u16(vsubl_u8(vld1_u8(s), k128));
	} else {                                             /* 간격 2 (NV12 의 UV): 16 바이트를 읽어 하나 걸러 */
		const unsigned char *s = p + (size_t)by * stride + (size_t)bx * 2;
		for (y = 0; y < 8; y++, s += stride) r[y] = vreinterpretq_s16_u16(vsubl_u8(vld2_u8(s).val[0], k128));
	}
	je_tr8(r); je_dct1(r); je_tr8(r); je_dct1(r);        /* 가로 방향, 세로 방향. 끝나면 r[행] 의 칸이 열 */
	for (y = 0; y < 8; y++) {
		uint16x8_t ab = vreinterpretq_u16_s16(vabsq_s16(r[y])), rec = vld1q_u16(e->nrec[tq] + y * 8);
		uint32x4_t lo = vrshlq_u32(vmull_u16(vget_low_u16(ab), vget_low_u16(rec)), vld1q_s32(e->nsh[tq] + y * 8));
		uint32x4_t hi = vrshlq_u32(vmull_u16(vget_high_u16(ab), vget_high_u16(rec)), vld1q_s32(e->nsh[tq] + y * 8 + 4));
		int16x8_t qv = vreinterpretq_s16_u16(vcombine_u16(vmovn_u32(lo), vmovn_u32(hi))), sg = vshrq_n_s16(r[y], 15);
		vst1q_s16(c + y * 8, vsubq_s16(veorq_s16(qv, sg), sg));
	}
#else
	int d[64];
	if (inside) {
		for (y = 0; y < 8; y++) { const unsigned char *r = p + (size_t)(by + y) * stride + (size_t)bx * step; for (x = 0; x < 8; x++) d[y * 8 + x] = r[x * step] - 128; }
	} else {
		for (y = 0; y < 8; y++) {
			int yy = by + y < h ? by + y : h - 1;
			for (x = 0; x < 8; x++) { int xx = bx + x < w ? bx + x : w - 1; d[y * 8 + x] = p[(size_t)yy * stride + (size_t)xx * step] - 128; }
		}
	}
	je_fdct(d);
	for (i = 0; i < 64; i++) {                           /* 양자화 (나눗셈 대신 역수 곱) */
		v = d[JZZ[i]]; a = v < 0 ? -v : v;
		a = (int)(((unsigned)(a + e->q[tq][i] * 4) * e->recip[tq][i]) >> 18);
		c[JZZ[i]] = (int16_t)(v < 0 ? -a : a);
	}
#endif
	v = c[0] - *pred; *pred = c[0];
	a = v < 0 ? -v : v; for (n = 0; a; n++) a >>= 1;
	je_bits(e, e->code[th * 2][n], e->size[th * 2][n]);
	if (n) je_bits(e, (unsigned)(v < 0 ? v - 1 : v), n);
	/* 0 아닌 마지막 계수의 지그재그 번호: 줄마다 오른쪽 끝의 0 아닌 칸을 찾는다 (한 줄 안에서는 오른쪽일수록 번호가 크다).
	 * 대부분의 줄은 통째로 0 이라 63 칸을 다 훑는 것보다 훨씬 싸다 */
	for (y = 0; y < 8; y++) {
		uint32_t m[4];
		memcpy(m, c + y * 8, 16);
		if (!(m[0] | m[1] | m[2] | m[3])) continue;
		x = (m[2] | m[3]) ? 7 : 3;
		while (!c[y * 8 + x]) x--;
		if (JZI[y * 8 + x] > last) last = JZI[y * 8 + x];
	}
	for (i = 1; i <= last; i++) {
		v = c[JZZ[i]];
		if (!v) { run++; continue; }
		while (run > 15) { je_bits(e, e->code[th * 2 + 1][0xf0], e->size[th * 2 + 1][0xf0]); run -= 16; }
		a = v < 0 ? -v : v; for (n = 0; a; n++) a >>= 1;
		je_bits(e, e->code[th * 2 + 1][(run << 4) | n], e->size[th * 2 + 1][(run << 4) | n]);
		je_bits(e, (unsigned)(v < 0 ? v - 1 : v), n);
		run = 0;
	}
	if (last != 63) je_bits(e, e->code[th * 2 + 1][0], e->size[th * 2 + 1][0]);
}

/* Y (w x h), U 와 V (각각 (w+1)/2 x (h+1)/2, 간격 cstep) 를 JPEG 으로. 돌려주는 값은 길이 (out 이 모자라면 0) */
static size_t jpg_encode(struct jenc *e, const unsigned char *Y, int ystride, const unsigned char *U, const unsigned char *V, int cstride, int cstep,
	int w, int h, int quality, unsigned char *out, size_t cap)
{
	static const unsigned char *const HT[4] = { JH_DCL, JH_ACL, JH_DCC, JH_ACC };
	static const int HN[4] = { 12, 162, 12, 162 }, HC[4] = { 0x00, 0x10, 0x01, 0x11 };
	int t, i, mx, my, pred[3] = { 0, 0, 0 }, cw = (w + 1) / 2, ch = (h + 1) / 2;
	je_init(e, quality);
	e->out = out; e->cap = cap; e->len = 0; e->acc = 0; e->nbits = 0;
	je_word(e, 0xffd8);
	je_word(e, 0xffe0); je_word(e, 16); je_byte(e, 'J'); je_byte(e, 'F'); je_byte(e, 'I'); je_byte(e, 'F'); je_byte(e, 0);
	je_word(e, 0x0101); je_byte(e, 0); je_word(e, 1); je_word(e, 1); je_word(e, 0);
	for (t = 0; t < 2; t++) { je_word(e, 0xffdb); je_word(e, 67); je_byte(e, t); for (i = 0; i < 64; i++) je_byte(e, e->q[t][i]); }
	je_word(e, 0xffc0); je_word(e, 17); je_byte(e, 8); je_word(e, h); je_word(e, w); je_byte(e, 3);
	je_byte(e, 1); je_byte(e, 0x22); je_byte(e, 0); je_byte(e, 2); je_byte(e, 0x11); je_byte(e, 1); je_byte(e, 3); je_byte(e, 0x11); je_byte(e, 1);
	for (t = 0; t < 4; t++) { je_word(e, 0xffc4); je_word(e, 3 + 16 + HN[t]); je_byte(e, HC[t]); for (i = 0; i < 16 + HN[t]; i++) je_byte(e, HT[t][i]); }
	je_word(e, 0xffda); je_word(e, 12); je_byte(e, 3); je_byte(e, 1); je_byte(e, 0x00); je_byte(e, 2); je_byte(e, 0x11); je_byte(e, 3); je_byte(e, 0x11);
	je_byte(e, 0); je_byte(e, 63); je_byte(e, 0);
	for (my = 0; my < h; my += 16) for (mx = 0; mx < w; mx += 16) {
		je_block(e, Y, ystride, 1, w, h, mx, my, 0, 0, &pred[0]); je_block(e, Y, ystride, 1, w, h, mx + 8, my, 0, 0, &pred[0]);
		je_block(e, Y, ystride, 1, w, h, mx, my + 8, 0, 0, &pred[0]); je_block(e, Y, ystride, 1, w, h, mx + 8, my + 8, 0, 0, &pred[0]);
		je_block(e, U, cstride, cstep, cw, ch, mx / 2, my / 2, 1, 1, &pred[1]);
		je_block(e, V, cstride, cstep, cw, ch, mx / 2, my / 2, 1, 1, &pred[2]);
	}
	if (e->nbits) je_bits(e, 0x7f, 8 - e->nbits);
	je_word(e, 0xffd9);
	return e->len < e->cap ? e->len : 0;
}

/* ---------- DC 만 읽는 디코더 ---------- */
struct jhuf { unsigned short fast[512]; int maxcode[18], valptr[17], mincode[17]; unsigned char val[256]; int ok; };
struct jbr { const unsigned char *p, *end; uint32_t acc; int n, marker; };

static void jd_huff(struct jhuf *h, const unsigned char *bits, const unsigned char *vals, int nvals)
{
	int l, i, k = 0, code = 0;
	memset(h->fast, 0, sizeof h->fast);
	memcpy(h->val, vals, (size_t)nvals);
	for (l = 1; l <= 16; l++) {
		h->valptr[l] = k; h->mincode[l] = code;
		for (i = 0; i < bits[l - 1] && k < nvals; i++, k++, code++)
			if (l <= 9) { int f, base = code << (9 - l); for (f = 0; f < (1 << (9 - l)); f++) h->fast[base + f] = (unsigned short)((l << 8) | vals[k]); }
		h->maxcode[l] = bits[l - 1] ? code - 1 : -1;
		code <<= 1;
	}
	h->maxcode[17] = 0x7fffffff; h->ok = 1;
}

static inline void jd_fill(struct jbr *b)
{
	while (b->n <= 24) {
		int c = 0;
		if (!b->marker && b->p < b->end) {
			c = *b->p++;
			if (c == 0xff) {
				int c2 = b->p < b->end ? *b->p : 0xd9;
				if (c2 == 0) b->p++;
				else { b->marker = c2; b->p--; c = 0; }      /* 표식: 그 자리에 멈추고 0 을 채운다 */
			}
		}
		b->acc |= (uint32_t)c << (24 - b->n); b->n += 8;
	}
}

static inline int jd_sym(struct jbr *b, const struct jhuf *h)
{
	unsigned f; int l, code;
	jd_fill(b);
	f = h->fast[b->acc >> 23];
	if (f) { l = (int)(f >> 8); b->acc <<= l; b->n -= l; return (int)(f & 255); }
	for (l = 10; l <= 16; l++) {
		code = (int)(b->acc >> (32 - l));
		if (code <= h->maxcode[l]) { b->acc <<= l; b->n -= l; return h->val[h->valptr[l] + code - h->mincode[l]]; }
	}
	return -1;
}

/* j (n 바이트) 를 풀어 1/8 크기 그림을 만든다. *Y (ow x oh), *U, *V ((ow+1)/2 x (oh+1)/2) 는 malloc (부른 쪽이 free). 성공 0 */
/* s2 = 0: DC 만 써서 1/8 크기. s2 = 1: DC 와 가장 낮은 AC 셋 (가로, 세로, 대각) 으로 블록마다 2x2 화소를 만들어 1/4 크기.
 * 2x2 값은 8x8 역변환 결과를 4x4 씩 평균한 것과 같다: DC/8 ± 0.11327 H ± 0.11327 V ± 0.10263 HV (0.6407 = cos 네 점의 평균) */
static int jpg_dc_decode(const unsigned char *j, size_t n, unsigned char **Y, unsigned char **U, unsigned char **V, int *ow, int *oh, int s2)
{
	static struct jhuf hd[4], ha[4];
	int qac[4][3] = { { 1, 1, 1 }, { 1, 1, 1 }, { 1, 1, 1 }, { 1, 1, 1 } }, S = s2 ? 2 : 1;
	int qdc[4] = { 1, 1, 1, 1 }, W = 0, H = 0, nc = 0, ch[4] = { 1, 1, 1, 1 }, cv[4] = { 1, 1, 1, 1 }, ctq[4] = { 0 }, cid[4] = { 0 }, ctd[4] = { 0 }, cta[4] = { 0 };
	int hmax = 1, vmax = 1, ri = 0, mcux, mcuy, mx, my, c, i, k, pred[4] = { 0, 0, 0, 0 }, pw[4], ph[4], left, w8, h8, cw, chh, x, y, rc = -1;
	unsigned char *pl[4] = { NULL, NULL, NULL, NULL };
	size_t p = 2;
	struct jbr b;
	for (i = 0; i < 4; i++) hd[i].ok = ha[i].ok = 0;
	if (n < 4 || j[0] != 0xff || j[1] != 0xd8) return -1;
	for (;;) {
		int m; size_t len;
		if (p + 4 > n || j[p] != 0xff) return -1;
		m = j[p + 1]; len = ((size_t)j[p + 2] << 8) | j[p + 3];
		if (p + 2 + len > n) return -1;
		if (m == 0xdb) {
			size_t q = p + 4;
			while (q < p + 2 + len) { int pq = j[q] >> 4, tq = j[q] & 15; if (tq < 4) { static const int zi[3] = { 1, 2, 4 }; int a; qdc[tq] = pq ? (j[q + 1] << 8) | j[q + 2] : j[q + 1]; for (a = 0; a < 3; a++) qac[tq][a] = pq ? (j[q + 1 + zi[a] * 2] << 8) | j[q + 2 + zi[a] * 2] : j[q + 1 + zi[a]]; } q += 1 + (pq ? 128 : 64); }
		} else if (m == 0xc0 || m == 0xc1) {
			if (j[p + 4] != 8) return -1;
			H = (j[p + 5] << 8) | j[p + 6]; W = (j[p + 7] << 8) | j[p + 8]; nc = j[p + 9];
			if (nc != 1 && nc != 3) return -1;
			for (c = 0; c < nc; c++) { cid[c] = j[p + 10 + c * 3]; ch[c] = j[p + 11 + c * 3] >> 4; cv[c] = j[p + 11 + c * 3] & 15; ctq[c] = j[p + 12 + c * 3] & 3; if (ch[c] > hmax) hmax = ch[c]; if (cv[c] > vmax) vmax = cv[c]; }
		} else if (m == 0xc2 || (m >= 0xc5 && m <= 0xcf && m != 0xc8 && m != 0xcc)) {
			return -1;                                     /* 프로그레시브 등은 안 함 */
		} else if (m == 0xc4) {
			size_t q = p + 4;
			while (q + 17 <= p + 2 + len) {
				int tc = j[q] >> 4, th = j[q] & 3, cnt = 0;
				for (i = 0; i < 16; i++) cnt += j[q + 1 + i];
				if (cnt > 256 || q + 17 + (size_t)cnt > p + 2 + len) return -1;
				jd_huff(tc ? &ha[th] : &hd[th], j + q + 1, j + q + 17, cnt);
				q += 17 + (size_t)cnt;
			}
		} else if (m == 0xdd) {
			ri = (j[p + 4] << 8) | j[p + 5];
		} else if (m == 0xda) {
			int ns = j[p + 4];
			if (ns != nc) return -1;
			for (i = 0; i < ns; i++) for (c = 0; c < nc; c++) if (cid[c] == j[p + 5 + i * 2]) { ctd[c] = j[p + 6 + i * 2] >> 4; cta[c] = j[p + 6 + i * 2] & 15; }
			p += 2 + len;
			break;
		}
		p += 2 + len;
	}
	if (W < 8 || H < 8 || !nc) return -1;
	for (c = 0; c < nc; c++) if (ctd[c] > 3 || cta[c] > 3 || !hd[ctd[c]].ok || !ha[cta[c]].ok || ch[c] < 1 || cv[c] < 1 || ch[c] > 4 || cv[c] > 4) return -1;
	mcux = (W + 8 * hmax - 1) / (8 * hmax); mcuy = (H + 8 * vmax - 1) / (8 * vmax);
	for (c = 0; c < nc; c++) { pw[c] = mcux * ch[c] * S; ph[c] = mcuy * cv[c] * S; pl[c] = malloc((size_t)pw[c] * ph[c]); if (!pl[c]) goto out; }
	b.p = j + p; b.end = j + n; b.acc = 0; b.n = 0; b.marker = 0;
	left = ri;
	for (my = 0; my < mcuy; my++) for (mx = 0; mx < mcux; mx++) {
		if (ri && left == 0) {
			b.acc = 0; b.n = 0; b.marker = 0;
			while (b.p + 1 < b.end && !(b.p[0] == 0xff && b.p[1] >= 0xd0 && b.p[1] <= 0xd7)) b.p++;
			b.p += 2; left = ri;
			pred[0] = pred[1] = pred[2] = pred[3] = 0;
		}
		for (c = 0; c < nc; c++) {
			const struct jhuf *dcT = &hd[ctd[c]], *acT = &ha[cta[c]];
			int bh, bv;
			for (bv = 0; bv < cv[c]; bv++) for (bh = 0; bh < ch[c]; bh++) {
				int s = jd_sym(&b, dcT), v = 0;
				if (s < 0 || s > 15) goto out;
				if (s) { jd_fill(&b); v = (int)(b.acc >> (32 - s)); b.acc <<= s; b.n -= s; if (v < (1 << (s - 1))) v -= (1 << s) - 1; }
				int ac[3] = { 0, 0, 0 }, dq;
				pred[c] += v;
				dq = pred[c] * qdc[ctq[c]];
				for (k = 1; k < 64;) {
					int rs = jd_sym(&b, acT), r, sz, pos;
					if (rs < 0) goto out;
					r = rs >> 4; sz = rs & 15;
					if (!sz) { if (r != 15) break; k += 16; continue; }
					pos = k + r; k = pos + 1;
					jd_fill(&b);
					if (S == 2 && (pos == 1 || pos == 2 || pos == 4)) {
						int av = (int)(b.acc >> (32 - sz));
						if (av < (1 << (sz - 1))) av -= (1 << sz) - 1;
						ac[pos == 4 ? 2 : pos - 1] = av * qac[ctq[c]][pos == 4 ? 2 : pos - 1];
					}
					b.acc <<= sz; b.n -= sz;
				}
				if (S == 1) {
					v = 128 + ((dq + 4) >> 3);
					pl[c][(size_t)(my * cv[c] + bv) * pw[c] + mx * ch[c] + bh] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
				} else {
					int base = dq * 512 + 2048 + (128 << 12), hh = ac[0] * 464, vv = ac[1] * 464, xx = ac[2] * 420, q4[4], t;
					unsigned char *o = pl[c] + (size_t)((my * cv[c] + bv) * 2) * pw[c] + (mx * ch[c] + bh) * 2;
					q4[0] = base + hh + vv + xx; q4[1] = base - hh + vv - xx; q4[2] = base + hh - vv - xx; q4[3] = base - hh - vv + xx;
					for (t = 0; t < 4; t++) { int p4 = q4[t] >> 12; o[(t >> 1) * pw[c] + (t & 1)] = (unsigned char)(p4 < 0 ? 0 : p4 > 255 ? 255 : p4); }
				}
			}
		}
		if (ri) left--;
	}
	/* 밝기 평면을 그림 크기로 자르고, 색 평면은 4:2:0 크기로 맞춘다 */
	w8 = ((W * S + 7) / 8) * ch[0] / hmax; h8 = ((H * S + 7) / 8) * cv[0] / vmax;
	if (w8 > pw[0]) w8 = pw[0];
	if (h8 > ph[0]) h8 = ph[0];
	cw = (w8 + 1) / 2; chh = (h8 + 1) / 2;
	*Y = malloc((size_t)w8 * h8); *U = malloc((size_t)cw * chh); *V = malloc((size_t)cw * chh);
	if (!*Y || !*U || !*V) { free(*Y); free(*U); free(*V); goto out; }
	for (y = 0; y < h8; y++) memcpy(*Y + (size_t)y * w8, pl[0] + (size_t)y * pw[0], (size_t)w8);
	for (c = 1; c < 3; c++) {
		unsigned char *dst = c == 1 ? *U : *V;
		if (nc < 3) { memset(dst, 128, (size_t)cw * chh); continue; }
		for (y = 0; y < chh; y++) {
			int sy = y * 2 * cv[c] * ph[0] / (cv[0] * ph[0]), sy2;
			if (sy >= ph[c]) sy = ph[c] - 1;
			sy2 = (2 * cv[c] > cv[0] && sy + 1 < ph[c]) ? sy + 1 : sy;       /* 세로로 더 촘촘하면 두 줄 평균 */
			for (x = 0; x < cw; x++) {
				int sx = x * 2 * ch[c] / ch[0];
				if (sx >= pw[c]) sx = pw[c] - 1;
				dst[(size_t)y * cw + x] = (unsigned char)((pl[c][(size_t)sy * pw[c] + sx] + pl[c][(size_t)sy2 * pw[c] + sx] + 1) >> 1);
			}
		}
	}
	*ow = w8; *oh = h8; rc = 0;
out:
	for (c = 0; c < 4; c++) free(pl[c]);
	return rc;
}

/* EXIF 방향대로 평면을 돌린다 (3 = 180도, 6 = 시계 90도, 8 = 반시계 90도). 새 평면을 malloc 해 돌려주고 *w, *h 를 바꾼다 */
static unsigned char *jpg_rotate(const unsigned char *s, int *w, int *h, int orient)
{
	int W = *w, H = *h, x, y;
	unsigned char *d = malloc((size_t)W * H);
	if (!d) return NULL;
	if (orient == 3) { for (y = 0; y < H; y++) for (x = 0; x < W; x++) d[(size_t)(H - 1 - y) * W + (W - 1 - x)] = s[(size_t)y * W + x]; }
	else if (orient == 6) { for (y = 0; y < H; y++) for (x = 0; x < W; x++) d[(size_t)x * H + (H - 1 - y)] = s[(size_t)y * W + x]; *w = H; *h = W; }
	else if (orient == 8) { for (y = 0; y < H; y++) for (x = 0; x < W; x++) d[(size_t)(W - 1 - x) * H + y] = s[(size_t)y * W + x]; *w = H; *h = W; }
	else memcpy(d, s, (size_t)W * H);
	return d;
}
