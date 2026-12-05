# tools/focus: 어두운 곳 AF 도우미

| 파일 | 무엇 |
| --- | --- |
| nxfocus.c | 라이브 뷰 버퍼에서 선명도를 재고 (measure), 초점 모터를 옮기며 가장 선명한 자리를 찾아 세운다 (af), 화면 전체를 여러 장 더해 파일로 쓴다 (dump, 조사용). 머리말에 재는 법과 찾는 순서 |
| build.sh | zig 로 정적 ARM 빌드. 결과는 sd/nx500ex/bin/nxfocus |

카메라 쪽 스크립트는 sd/nx500ex/scripts/dark_af.sh (렌즈 스위치 확인, ISO 임시 자동, 초점 잠금, 팝업).
근거와 실기 수치: docs/research/2026-12-05-dark-af.md
