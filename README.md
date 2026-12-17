# MyPaint

MyPaint는 한국어 MFC 그림 편집기다. **Custom Analysis**에서 그림의 일부를 선택하면 원본 해상도로 너비·높이와 빨강·초록·파랑·알파의 분포를 확인할 수 있다. 확대 화면의 체크무늬, 선택선, 핸들은 저장한 그림과 집계에서 제외한다.

## 빠른 시작

Windows x64에서 [MyPaint.exe](Release/MyPaint.exe)를 실행한다. `Ctrl+O`로 그림을 열고, 상단의 **색 → Custom Analysis → 레이어** 순서에서 **Custom Analysis**를 선택한다. 그림의 한 점을 클릭하면 분석 패널에 1×1픽셀의 RGBA 분포가 나타난다. 더 넓은 영역은 드래그로 지정한다.

## 사용

1. `Release\MyPaint.exe`를 실행한다. 이미지 또는 MyPaint 프로젝트를 명령행 인수로 전달해도 된다.
2. 연필이나 브러시로 그린다. 기본색·보조색, 굵기와 불투명도를 바꿀 수 있다. 텍스트는 캔버스에서 입력하고 `Ctrl+Enter`로 적용하거나 `Esc`로 취소한다.
3. **Custom Analysis**를 누르고 캔버스를 드래그한다. 한 번 클릭하면 1×1픽셀을 분석한다. 사각형 내부를 끌어 이동하고 모서리로 크기를 조절한다. `Esc`로 선택을 지운다.
4. 그래프에 마우스를 올리면 채널 값·개수·백분율이 표시된다. 패널에 포커스한 뒤 키보드로 좁은 창에서도 256개 구간을 확인할 수 있다.
5. **파일 → 레이어 프로젝트로 저장**은 레이어 이름·순서·가시성·활성 레이어·원본 색을 `.mypaint`에 보존한다. PNG·TIFF 저장은 보이는 레이어를 한 장으로 합성한다. JPEG·BMP·GIF는 흰 배경에 합성하며, 투명한 그림을 이 형식으로 저장할 때 확인창이 열린다.
6. 하단 배율 칸에 `71%`처럼 입력하고 Enter를 누른다. Esc는 입력을 취소한다. 그림이 들어가는 축은 가운데에 놓이고, 넘치는 축은 스크롤할 수 있다. 파일·편집·보기 메뉴는 F10과 방향키로 열 수 있다.

## 빌드와 배포

Visual Studio 2022의 데스크톱 C++ 도구, v143용 x64 MFC 및 Windows SDK가 필요하다. 개발자 PowerShell에서 다음 명령을 실행한다.

~~~powershell
MSBuild.exe .\MyPaint.sln /t:Rebuild /m /p:Configuration=Release /p:Platform=x64
Get-ChildItem -Force .\Release
dumpbin.exe /DEPENDENTS .\Release\MyPaint.exe
~~~

출력은 `Release\MyPaint.exe` 한 파일이다. 프로젝트는 정적 MFC, 정적 CRT(`/MT`), Unicode, C++14 및 Windows 하위 시스템을 사용한다. 프로젝트 소스와 내장 아이콘은 `MyPaint\`, 비식별 대화 기록은 `ai_sessions\`, 검사 소스와 결과는 `verification\`에 있다.

## 분석 규칙과 설계

| 대상 | 구현과 불변 조건 |
|---|---|
| 픽셀·레이어 | `PaintModel`이 위에서 아래로 읽는 straight RGBA8을 64×64 타일로 보관한다. 행 API의 유효 바이트 수는 `너비 × 4`다. 문서 복사본은 타일을 공유하고 편집 시 변경 타일만 복제한다. |
| 합성 | 표시 레이어가 하나면 완전 투명한 픽셀의 RGB도 유지한다. 여러 레이어를 합성해 알파가 0이면 RGB를 0으로 정한다. 화면·저장·분석이 같은 문서 합성 규칙을 사용한다. |
| 편집·파일 | `MyPaintDlg`와 자식 `PaintCanvas`가 입력을 소유한다. 변경 이력 예산은 128MiB이며 예산을 넘는 단일 편집은 이전 이력과 함께 보관 대상에서 빠진다. WIC가 읽은 BGRA를 straight RGBA로 변환한다. 저장은 같은 디렉터리에서 임시 파일 기록과 커밋을 마친 뒤 대상을 교체한다. |
| ROI | `PaintCanvas`가 스크롤·DPI·줌 역변환 후 양 끝 픽셀을 포함해 반열린 영역으로 정규화한다. 드래그 중 좌표를 갱신하고 확정 시 읽기 전용 문서 스냅샷을 작업자에게 보낸다. |
| 결과 전달 | `AnalysisWorker` 하나가 최신 요청을 처리한다. 행 단위 취소와 문서·편집·요청 번호를 검사한다. 창은 알림을 받은 뒤 작업자가 소유한 결과 슬롯을 읽는다. 종료 시 요청 차단·취소·join 후 창 자원을 해제한다. |
| 통계 | 채널별 256개 빈과 픽셀 수는 64비트다. 모든 픽셀이 각 채널에 한 번씩 들어간다. 투명 포함은 `histA[255] < pixelCount`로 계산한다. |

## 검증과 적용 범위

2차판은 문서와 선택선·분석 영역을 메모리에서 합성한 뒤 완성된 화면을 표시한다. Windows 11 실제 창에서 편집·줌·패널·창 크기 변경 17개 구간을 캡처한 결과, 흰 문서 패치의 동시 암전은 1차 3,855프레임 중 108개에서 최종 4,128프레임 중 0개로 줄었다. 별도의 최소화·복원 40회 시험에서는 창 전체 전환 중 118프레임 중 8개가 어두웠고 복원 호출 이후 70프레임은 모두 흰색이었다. [2차 수정 검증](verification/2차-수정-검증.md)

Windows 11 빌드 26300.10251의 한국어 그림판 11.2609.441.0을 기준으로 명령을 조사했다. MyPaint에는 고유한 메뉴·아이콘·색상과 `.mypaint` 형식을 적용했다. 배경 제거는 외곽에 연결된 유사색을 투명하게 처리한다. 여러 프레임이 있는 파일은 첫 프레임을 열고 새 파일 저장을 안내한다. 새 소식·로그인·Copilot은 명시적 제외 항목이다.

- 2×2 시험의 모든 1,024개 빈과 PNG 왕복을 확인했다. 반투명 녹색은 G=255와 A=128, 완전 투명 파란색은 B=255와 A=0을 보존했다. [기능 대조 및 측정값](verification/기능대조.md)
- Debug MFC 창의 100회 수명 시험, 강제 할당 실패 후 재요청, 읽기 전용 저장, 손상 이미지 열기 및 클립보드 왕복을 검증했다. [자원 검사](verification/자원검사.md)
- Windows 11 개발 PC에서 실행했다. 개발 도구가 없는 Windows 10·11 PC, 물리 모니터 간 DPI 전환 및 실물 프린터 출력은 미검증이다. 브러시별 질감과 기준 그림판의 모든 시각 상태에는 추가 대조가 필요하다.

## AI 작업 기록

[현재 MyPaint 개발 대화](ai_sessions/codex/sessions/2026/12/17/rollout-2026-12-17T22-04-46-01a2841a-e9ca-7b31-a9b4-8a6c9d6c1797.jsonl)는 로컬 Codex 세션의 비식별 JSONL 사본이다. 파일의 각 줄은 시간순 이벤트 하나를 담은 JSON 객체다. 제출 폴더의 `ai_sessions/codex/`에는 관련 하위 세션도 포함되며, `ai_sessions/gpt/`에는 웹 대화의 최신 누적본이 한 번만 들어 있다.

## 기술 근거

- WIC의 straight BGRA와 premultiplied BGRA를 구분했다. Microsoft의 WICViewer 샘플은 화면 변환과 디코더 수명 관리의 참고 자료로 사용했다. [WIC 픽셀 형식](https://learn.microsoft.com/en-us/windows/win32/wic/-wic-codec-native-pixel-formats) · [Microsoft WICViewerD2D](https://github.com/microsoft/Windows-classic-samples/blob/main/Samples/Win7Samples/multimedia/wic/wicviewerd2d/WicViewerD2D.cpp)
- MFC와 CRT 연결 방식을 각각 지정하고 최종 실행 파일의 DLL 수입 목록을 확인했다. [MFC 배포](https://learn.microsoft.com/en-us/cpp/windows/redistributing-the-mfc-library) · [MSVC 런타임 옵션](https://learn.microsoft.com/en-us/cpp/build/reference/md-mt-ld-use-run-time-library)
- 직접 그리는 좌표와 Windows 공용 대화상자를 구분해 DPI 처리를 구현했다. 공유 명령은 사용자가 선택하면 Windows 공유 창을 연다. [고해상도 데스크톱 앱](https://learn.microsoft.com/en-us/windows/win32/hidpi/high-dpi-desktop-application-development-on-windows) · [데스크톱 Windows 공유 UI](https://learn.microsoft.com/en-us/windows/apps/develop/ui/display-ui-objects)
