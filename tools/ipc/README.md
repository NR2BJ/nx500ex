# tools/ipc: 색 처리 로더 (IPC 디버그 로더) 시험 도구

2026-12-03 실기에 쓴 것 그대로다 (docs/research/2026-12-03-ipc-loader-field-test.md). 기능으로 만들기 전의 시험용이라 경로가 고정되어 있다:
카메라 쪽 스크립트는 카드의 nx500ex/log/b1 에 올려 돌리고, PC 쪽은 작업 폴더의 cfg/<이름>/ 에 설정 파일을 만든다. 카메라 주소는 192.168.1.66.

| 파일 | 어디서 | 무엇 |
| --- | --- | --- |
| mkgamma.py | PC | 22점 톤 커브 gamma.txt 만들기 (X 는 0~16383, Y 는 0~1023) |
| mkcolor.py | PC | color.txt 만들기. 값은 레지스터에 들어가는 그대로 적고, d 는 실측 순정 값 |
| shots.sh | 카메라 | 폴더마다 읽기 모드로 한 장 찍고 끔 |
| rb.sh | 카메라 | 폴더마다 읽기 모드로 한 장 찍고 정지 사진용 레지스터를 파일로 남김 |
| rbget.py | PC | rb.sh 가 남긴 레지스터를 받아 CC, R2Y, SE 값으로 풀어 보여 줌 (값이 실제로 들어갔는지 확인) |
| jcmp.py, side.py | PC | 사진 통계 비교, 나란히 붙이기 (Pillow, numpy) |
| xwd2png.py | PC | 카메라 화면 캡처 (xwd) 를 라이브 뷰와 겹쳐 PNG 로 |
| tcget.py | PC | 되읽은 정지 사진 레지스터에서 톤 커브 두 벌 (X, Y, 기울기, 곡률) 과 CC, R2Y, SE 를 풀어 첫 폴더와 다른 것만 보여 줌 |
| make_base.py | PC | 기능용: 기반 톤과 색 프로필 (sd/nx500ex/base/tone/*.txt, base/color/*.txt), 선명화 프로필 목록 (base/sharps.txt) 과 메뉴 (scripts/gui_base*.NX500) 생성. 순정 곡선 값이 여기 들어 있다 |
| nxcc.c, build.sh | 카메라 (빌드는 PC, zig) | 기능용: 라이브 뷰 쪽 레지스터의 CC 를 읽어 color.txt 를 맞춰 주는 상주 프로그램 (sd/nx500ex/bin/nxcc). scripts/base.sh 가 띄운다 |
| nxee.c | 카메라 (빌드는 PC, zig) | 기능용: 정지 사진용 선명화 조정 표 (RAM) 의 모든 ISO 줄에 비율을 곱한다 (sd/nx500ex/bin/nxee). scripts/base.sh sharp 가 부른다. docs/research/2026-12-05-sharpening-table.md |
| keymap.py | PC | 로더 함수의 디스어셈블에서 키마다 구조체의 어느 비트에 들어가는지 뽑기. 결과가 wbee_map.txt, cfai_map.txt, lcac_map.txt |
| eeget.py | PC | 되읽은 선명화 레지스터를 키 이름별 표로 풀기, wbee.txt 만들기 |
| rdis.py | PC | 메모리에서 읽은 이미지 처리 펌웨어 (rtos.bin, 기준 0x80000000) 의 참조 찾기와 디스어셈블 (capstone) |

주의: color.txt 는 키 31개를 전부 넣는다. 쌍은 100개 이하. 적용했으면 rb.sh 로 되읽어 확인한다 (폴더 이름에 따라 안 읽힌 경우가 있었음).
펌웨어 덤프 (rtos.bin) 와 사진은 저장소에 넣지 않는다.
