/*
 * nxlutmix: 3D LUT 뱅크 파일 둘을 섞는다 (LUT 강도, 두 LUT 혼합). 카메라 안에서 돈다 (lut.sh 가 부름).
 *   nxlutmix <바탕.bin> <LUT.bin> <결과.bin> <퍼센트 0~100>
 * 결과 = 바탕 + (LUT - 바탕) x 퍼센트 / 100, 표 안의 바이트마다 (항목은 Cr, Cb, Y, 0 의 4바이트라 바이트 단위 보간이 곧 출력값 보간이다).
 * 뱅크는 0x4d00 바이트마다 표 하나 (17x17x17 x 4 = 19652 바이트) 가 있고 나머지 60 바이트는 표가 아니다: 그 부분은 LUT 쪽을 그대로 둔다.
 * 바탕을 카메라 원래 표 (conf/lut_orig_*.bin) 로 주면 강도 조절, 다른 LUT 로 주면 두 LUT 혼합. 두 파일의 크기가 다르면 실패 (2).
 */
#include <stdio.h>
#include <stdlib.h>

#define SLOT 0x4d00
#define TABLE (17 * 17 * 17 * 4)

int main(int argc, char **argv)
{
	FILE *a, *b, *o;
	static unsigned char x[SLOT], y[SLOT];
	int pct;
	size_t na, nb, i;
	if (argc != 5) { fprintf(stderr, "nxlutmix base.bin lut.bin out.bin percent\n"); return 1; }
	pct = atoi(argv[4]);
	if (pct < 0) pct = 0;
	if (pct > 100) pct = 100;
	a = fopen(argv[1], "rb"); b = fopen(argv[2], "rb");
	if (!a || !b) { perror("open"); return 2; }
	o = fopen(argv[3], "wb");
	if (!o) { perror(argv[3]); return 2; }
	for (;;) {
		na = fread(x, 1, SLOT, a); nb = fread(y, 1, SLOT, b);
		if (na != nb) { fprintf(stderr, "nxlutmix: size mismatch\n"); fclose(o); remove(argv[3]); return 2; }
		if (!na) break;
		for (i = 0; i < na && i < TABLE; i++) y[i] = (unsigned char)((x[i] * (100 - pct) + y[i] * pct + 50) / 100);
		if (fwrite(y, 1, nb, o) != nb) { perror("write"); fclose(o); remove(argv[3]); return 2; }
	}
	fclose(a); fclose(b);
	return fclose(o) == 0 ? 0 : 2;
}
