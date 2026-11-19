# 보스별 등장 시네마틱

## 현재 보스별 동작

| 보스 | 접근 전 모습 | 시작 조건 | 등장 연출 |
|---|---|---|---|
| 잔열 | 입장부터 본체·부착물 표시 | 레이드 로딩과 플레이어·보스·카메라 준비 완료 즉시 | 얼굴 → 전진 → 포효 |
| 잔향 | 입장부터 본체·부착물 표시 | 레이드 로딩과 플레이어·보스·카메라 준비 완료 즉시 | 얼굴 → 전진 → 포효 |
| 흑관 | 상부 돌계단에서 대기 | PlayerStart에서 플랫폼 방향으로 720cm 앞에 있는 반경 350cm 구체 | 얼굴 → 스킬 11 도약·비행·착지 → 포효 |

흑관 맵의 에디터 좌표(cm)는 다음과 같다.

| 항목 | X | Y | Z |
|---|---:|---:|---:|
| 배치된 보스의 대기 위치 | -1320.00 | -980.00 | 186.04 |
| 접근 트리거 중심 | 13975.68 | -1442.02 | -6130.65 |
| 전투장 착지 캡슐 중심 | 11760.00 | -3370.00 | -5921.75 |

일반·어려움은 각 보스의 `DA_Intro_*`를 공유한다. `Start On Raid Ready`가 켜진 잔열·잔향은 맵의 `BossEntrance_Approach`를 활성화하지 않는다. 접근 방식인 흑관은 `Visible On Approach`로 대기 중 모습을 표시하며, 맵에 배치된 `BossEntrance_Approach`의 위치와 반경으로 재생 시점을 정한다. 흑관의 대기 위치는 레벨에 배치된 보스 위치다. 트리거의 `Flight Landing Point` 위젯으로 전투장 착지점을 조절한다. 세 보스 모두 시네마틱이 끝나거나 스킵된 뒤 전투 충돌·피해·락온·보스 HUD·AI와 제한 시간이 활성화된다.

### 흑관의 계단–배틀존 포물선

흑관 일반과 어려움은 같은 `DA_Intro_Heukgwan`을 사용한다. `Flight Duration`은 이륙부터 접지까지의 실제 시간(4.60초), `Jump Height`는 높은 쪽 끝점으로부터 정점까지의 높이(1,850cm)다. `Flight Progress`는 비행 시간 비율을 수평 경로 진행률로 변환하는 에디터 커브다. 아래 키들은 도착·출발 접선이 같은 비가중 3차 Hermite 보간을 사용한다.

| 시간 비율 | 0 | 0.18 | 0.40 | 0.62 | 0.84 | 1 |
|---|---:|---:|---:|---:|---:|---:|
| 경로 진행률 | 0 | 0.205 | 0.35 | 0.565 | 0.84 | 1 |
| 접선 기울기 | 1.15 | 0.90 | 0.70 | 1.22 | 1.19 | 0.52 |

시간과 진행률의 양 끝은 (0, 0), (1, 1)로 둔다. 중간 키는 두 축 모두 증가시킨다. 3차 구간의 접선은 양수로 두고 인접한 베지어 핸들이 교차하지 않게 한다. 유효하지 않은 커브는 재생 시작 시 경고를 기록하고 선형 진행률을 사용한다.

시작 캡슐 중심을 S, 착지 중심을 E, 정점 높이를 H, 진행률을 u라고 하면 캡슐은 `Lerp(S,E,u)`를 따라가며 Z에 `(sqrt(H−Sz)+sqrt(H−Ez))² · u · (1−u)`를 더한다. 높이 차가 큰 이 맵에서도 하나의 이차곡선이 두 끝점과 지정한 정점 높이를 지난다. 캡슐이 수평 이동을 담당하고 메시의 로컬 수직 포즈가 발의 도약과 접지를 표현한다.

| 컷씬 시각 | 동작 |
|---|---|
| 0.00–0.90초 | 계단 위에서 흑관의 얼굴과 대기 자세를 보여준다. |
| 0.90–1.90초 | 스킬 11의 준비 자세를 따라 카메라가 물러난다. |
| 1.90–6.50초 | 포물선 비행. 정점을 통과하는 프레임에 플레이어 어깨너머로 컷을 바꾼다. 흑관과 배틀존 바닥을 함께 보면서 하강을 따라간다. |
| 6.50–7.375초 | 왼쪽 뒷발 접지에 착지음, 지면 먼지, 0.22초의 충격을 한 번 재생한다. 앞발과 몸통이 가라앉는 동안 어깨너머 구도를 유지한다. |
| 7.375–10.375초 | 1.40초 동안 포효하는 얼굴로 올라간다. 포효음은 7.615초에 시작한다. |
| 10.375–11.025초 | 플레이어 카메라로 복귀하고 전투를 시작한다. |

등장 전용 `AN_Intro_Heukgwan_JumpLanding`은 96fps, 6.25초다. 스킬 11에서 0.85–3.775초와 10.0833–13.7083초를 가져와 편집본의 2.625–2.925초에서 0.30초 동안 뼈별로 겹쳐 잇는다. 원본의 뒷발 접지 12.8333초가 편집본의 5.375초에 해당한다. 런타임에는 편집본의 공중 구간(1.0–5.375초)만 4.60초에 맞춰 약 0.951배속으로 샘플링하며 준비와 정착은 원속도로 재생한다. 비행 시간을 바꾸면 접지 프레임, 착지음, 흔들림, 포효와 전투 복귀 시간도 따라간다.

첫 시안에서는 왼쪽 뒷발이 정착 중 바닥을 따라 약 93cm 밀렸다. 최종 편집본은 두 뒷발과 두 앞발에 각자의 접지 시각을 적용해 두 관절 IK를 구워 둔다. 접지 직전에 보정을 섞으며 발바닥의 수평 위치를 고정하고, 원본의 수직 충격 흡수와 발 방향을 살렸다. 전투 중 실행되는 IK는 없다. 에디터에서 저장본을 다시 열어 96fps로 각 발의 접지부터 편집본 끝까지 검사했다. 메시 배율 12 기준 발가락 관절의 수평 이동과 원본 대비 높이 오차는 각각 최대 0.001cm였다.

어깨 카메라는 플레이어 발 기준 전방 −355cm, 오른쪽 145cm, 높이 78cm에서 시작한다. 플레이어 위치와 실제 착지면, 비행 중인 메시의 높이에 맞춰 시선과 화각을 조절한다. 기본 어깨 화각은 78°이며 포효 때 56°로 돌아간다. `Use Landing Shot`과 어깨 오프셋·화각·얼굴로 이동하는 시간은 흑관 등장 프로필의 Camera / Landing에서 조절한다.

접지 효과는 `hind_toe_01_02_L` 아래의 실제 지면에 정렬한다. 첫발이 닿는 프레임에 `NS_Heukgwan_WingGustDust`와 카메라 충격을 시작한다. 시작할 때 `S_Heukgwan_Landing_Thud`를 Quartz에 예약하고 같은 시계로 포즈를 샘플링한다. 포즈가 화면에 그려지는 지연을 고려해 오디오 경계는 6.550초, 포즈의 접지 경계는 6.500초로 설정했다. 접지 전 스킵하면 예약을 취소한다. 보조광은 등장씬 동안 흑관 옆에서 비추고 전투 복귀 중 사라진다.

| 흑관 프로필 설정 | 변경 전 | 변경 후 |
|---|---|---|
| 계단 위 대기 / 전투 카메라 복귀 | 0.50초 / 0.45초 | 0.90초 / 0.65초 |
| 첫 카메라 오프셋 (전방, 오른쪽, 위, cm) | (2700, 1500, 380) | (2450, 1250, 320) |
| 하강 촬영 | 보스 추적 | 정점부터 플레이어 어깨너머 |
| 포효 카메라 오프셋 (cm) | (3100, 1900, 280) | (2300, 1050, 180) |
| 접지 먼지 | 없음 | WingGustDust, 배율 (0.8, 0.8, 0.85) |
| 접지 흔들림 | 8cm, 0.20초 | 10cm, 0.22초 단발 감쇠 |
| 보조광 | 0 lm | 500 lm, 보스 상대 위치 (1050, −1100, 750)cm |
| 전체 길이 | 10.425초 | 11.025초 |

### 어깨너머 착지 검증

UE 5.8.4 `knightEditor Win64 Development`로 빌드하고, 격리 슬롯에서 일반 `Quest_0003`과 어려움 `Quest_Heukgwan_Hard`를 각각 출격했다. 실제 캐릭터에 접근 이동과 재출격 후 공중에서 Esc를 주입했다. 하강 중 어깨와 착지점이 검은 띠 안에 함께 들어왔고, 카메라와 흑관의 머리·몸통 사이를 가리는 지형도 검출되지 않았다. 정상 종료와 스킵 모두 전투 캡슐과 AI 복귀점이 (11760.000, −3370.000, −5921.752)cm에서 일치했다.

화면은 렌더러의 최종 프레임에서, 소리는 게임 마스터 믹스에서 녹화했다. 발이 닿은 첫 화면과 착지음 시작의 차이는 일반 720p에서 2.8ms 전, 어려움 1080p에서 15.7ms 후였다. 해당 장면의 렌더 프레임 간격은 약 36ms다. 스피커 같은 물리 출력 장치의 지연은 이 측정에 포함되지 않는다.

실행 영상과 파형 측정은 `D:/Unproject/KnightValidation/HeukgwanLandingShot_20261119_183846/`의 `NormalScreen` 및 `HardScreen`에 보관했다. 각 디렉터리의 `Heukgwan-Entrance.mp4`는 소리가 포함된 실제 화면이고, `Report.txt`에는 접근·착지·스킵·전투 복구 검사가 기록되어 있다. `AirSkip`에는 스킵 후 원래 착지음 재생 예정 시각을 넘어서까지 녹음한 게임 믹스가 있다.

일반·어려움은 각각 97/97개, 렌더러를 켜고 오디오 장치를 끈 일반 실행은 88/88개 검사를 통과했다. 별도 `-NullRHI` 실행은 레이드가 메시 텍스처를 미리 불러오는 중 언리얼 스트리밍 매니저 단언에서 종료됐다. 무음 실행 결과는 `SilentScreen`, 렌더러를 끈 진단 로그는 `SilentQuartz`에 있다.

### 이전 포물선 편집 검증 (어깨 카메라 적용 전)

검증 산출물은 `D:/Unproject/KnightValidation/HeukgwanArc_20261118_180916/`에 있다. `SideFinal/Heukgwan-Arc.mp4`는 어려움의 고정 측면 촬영이다. 촬영 전용 카메라의 근거리 클립으로 전경의 동굴 벽을 걷어내고, 런타임 캡슐 위치를 화면에 투영해 선을 겹쳤다. 같은 폴더의 `Heukgwan-Side.mp4`는 선을 넣기 전 영상이다. `CineFinal/Heukgwan-Cinematic.mp4`는 일반의 게임 카메라 촬영이다. 두 영상은 실제 1080p 렌더 프레임을 게임 시간에 맞춰 초당 30장으로 연결하고 프로젝트 착지음과 포효음을 재생 시각에 맞춰 합쳤다.

두 촬영에서 수평 비행 거리는 132.54m였다. 정점 샘플(3.167초)은 수평으로 43.13m 진행한 지점이었고 높이는 출발점보다 18.50m 높았다. 공중 샘플 138개에서 수평 진행률이 계속 증가했다. 도약 직후·정점·하강 중 최고·접지 직전의 수평 속도는 각각 33.82, 17.88, 36.69, 15.97m/s였다. 착지 후 포효 시작 전까지 캡슐 이동은 0cm, 왼쪽 뒷발 관절의 수평 변위는 최대 0.13cm였다. 출격·스킵은 격리된 프로필에서 캐릭터 이동과 컨트롤러 키 이벤트를 주입했다.

UE 5.8.4 `knightEditor Win64 Development` 컴파일·링크 성공(`BuildFinal.log`). 신규 렌더 검사 결과는 일반 게임 카메라 88/88, 어려움 측면 카메라 45/45다. 별도의 가변 프레임 실시간 실행에서 일반·어려움 각각 175/175를 통과했다. 각 난이도에서 한 번은 끝까지 재생하고 세 번 재출격해 상승·정점·하강 중 취소 입력을 주입했다.

| 난이도 | 정상 재생 실측 | 상승 / 정점 / 하강 스킵 시각 | 입력 후 전투 상태 복귀 |
|---|---:|---|---|
| 일반 | 10.487초 | 2.07 / 3.17 / 5.03초 | 0.429–0.439초 |
| 어려움 | 10.410초 | 2.07 / 3.19 / 5.00초 | 0.421–0.449초 |

모든 스킵에서 동일한 착지점, 지면 높이, 전투 이동 모드·애니메이션·충돌·AI, 플레이어 카메라·입력·HUD, 검은 띠 제거와 이후 레이드 시계 진행을 확인했다. `ArcChecks.json`, `NormalFinal/Report.txt`, `HardFinal/Report.txt`에 기록했다. 전투용 스킬 11의 SHA-256은 Git LFS 원본과 일치한다. 물리 입력 장치 수동 조작과 패키지 실행은 미검증이다.

### 이전 제자리 도약 버전 검증 기록

총 7.70초다. `/Game/Knight/Cinematics/Intros/AN_Intro_Heukgwan_JumpLanding`은 전투 애니메이션 `/Game/Knight/Creatures/Heukgwan/Animations/Smoothed/AN_Heukgwan_Skill11_Fly`에서 필요한 구간만 96fps로 구운 3.75초짜리 등장 전용 시퀀스다.

| 컷씬 시각 | 동작 | 사용한 원본 구간 |
|---|---|---|
| 0.00–0.50초 | 계단 위 대기 자세 | 기존 대기 |
| 0.50–2.00초 | 몸을 낮춘 뒤 제자리에서 수직 도약 | 스킬 11의 0.85–2.875초, 1.35배속 |
| 2.00–3.50초 | 정점에서 곧바로 전투장으로 하강, 뒷발 접지 | 스킬 11의 11.033–12.833초, 1.20배속 |
| 3.50–4.25초 | 캡슐을 착지점에 고정하고 앞발과 몸통이 내려앉음 | 스킬 11의 12.833–13.733초, 1.20배속 |
| 4.25–7.25초 | 포효하고 몸을 내림 | 기존 등장용 Equip_RM의 5.75–10.55초, 1.60배속 |
| 7.25–7.70초 | 플레이어 카메라 복귀 및 전투 개시 | 기존 복귀 블렌드 |

스킬 11의 두 구간은 정점에서 0.18초간 뼈별로 교차 보간한다. 이때 도약 원본은 약 3.12초까지 겹친다. 에디터 포즈 샘플에서 뒷발 발가락이 원본 12.83초에 접지 높이에 이르고 앞발은 13.20초에 자세를 잡는다. 이 순서에 맞춰 디렉터가 계단 위 캡슐을 수평 이동 없이 1,350cm 높였다가 기존 착지점으로 보낸다. 원본의 수직 포즈는 살리고 로컬 루트의 수평 이동은 제거했다. 새 시퀀스는 루트 모션 추출이 꺼져 있고 노티파이가 없다. 첫 접지 때 착지음과 0.20초 감쇠 흔들림을 재생한다.

이번 편집에서 추가한 에셋은 `Content/Knight/Cinematics/Intros/AN_Intro_Heukgwan_JumpLanding.uasset`이며 `DA_Intro_Heukgwan.uasset`에 연결했다. 에셋 제작 경로는 `Tools/Editor/build_boss_intros.py`다. 재생 시간·수직 도약·하강·카메라 계산은 `Source/knight/Raid/knightRaidIntroDefinition.{h,cpp}`, `knightRaidIntroDirector.{h,cpp}`에, 제자리 상승·중간 이동·접지 검사는 `Source/knightDev/Private/knightBossIntroCheck.cpp`에 있다.

최종 빌드 및 캡처는 `D:/Unproject/KnightValidation/HeukgwanJump_20261118_164018`에 있다. UE 5.8.4 Win64 Development Editor 빌드에 성공했다. 격리 슬롯의 실제 레이드에서 일반 1080p와 어려움 1440p가 각각 86개 검사를 통과했다(`Framed1080/Report.txt`, `Hard1440/Report.txt`). 실제 지면과 뒷발 관절 사이 높이는 접지 직후 각각 34.3cm, 33.0cm였다. 스킬 11의 원본 접지 관절 높이 약 2.74cm와 배율 12를 적용한 값과 일치한다. 시험 영상에서 전경 지형이 도약을 가린 구간을 발견해 카메라를 계단 정면 쪽으로 옮기고 화각을 56도로 넓혔다. 최종 일반 연속 캡처에서 제자리 도약, 하강, 발 접지, 포효를 확인했다.

일반 2.75초, 어려움 2.77초에 Esc 입력을 주입한 재출격 검사에서 같은 착지점·AI 복귀 위치, 이동 모드·전투 애니메이션·충돌·카메라·HUD 복원 및 타이머 시작을 확인했다. 원본 스킬 파일은 Git LFS의 SHA-256과 일치했다. `Framed1080/HeukgwanJump.mp4`는 실제 렌더 프레임에 프로젝트의 착지·포효 음원을 재생 시각에 맞춰 합친 영상이다. 물리 입력 장치 수동 조작과 패키징 실행은 이번 검사에 포함하지 않았다.

### 앞선 15초 비행 버전 검증 기록

검증 산출물은 `D:/Unproject/KnightValidation/BossFlight_20261118/`에 있다. `audit.txt`에는 에디터에서 읽은 네 몽타주의 원본 구간·노티파이와 15초 포즈 샘플이 있다. `TriggerPlacement.json`은 실제 배치값, `build-final.log`는 Editor 빌드 결과다. `Verification/Quest_0003/`에서 흑관 일반을 녹화했고 `HeukgwanEntrance.mp4`는 실제 캡처 374장을 게임 시각에 맞춰 연결한 무음 영상이다.

잔열 어려움의 1440p 캡처에서 컷 직전 0044와 첫 클로즈업 0045, 이후 0046~0048을 비교했다. 첫 클로즈업부터 흰 장갑과 붉은 무늬가 보였다. 이전 단색 갈색 표면은 이 실행에서 재현되지 않았고, 이전 현상의 원인은 확정되지 않았다.

### 실행 검증

UE 5.8.4의 실제 게임 실행에서 일반 3종은 1920×1080, 어려움 3종은 2560×1440으로 검사했다. 각 퀘스트를 두 번 출격해 정상 재생과 재도전 후 스킵을 확인했다. 격리 슬롯에 퀘스트 선행 조건을 준비한 다음 실제 캐릭터 이동 입력으로 트리거에 들어갔다. 투사체 및 다른 Pawn의 겹침, 전투 전 피해, 락온과 보스 HUD 차단, 같은 시도의 재진입 차단, 복귀 후 카메라·조작·애니메이션·AI·충돌·HUD·타이머를 검사했다. 튜토리얼 맵까지 포함해 `Verification/Report.txt`의 479개 검사가 통과했다. 흑관의 비행 중 Esc 입력 시점은 일반 9.27초, 어려움 9.28초였다. 두 난이도 모두 정상 종료와 동일한 착지점에서 전투를 시작했다.

흑관 일반 단독 중단 검사는 `HeukgwanInterruption/Report.txt`에 있다. 206개 검사가 통과했다. 비행 중 패드 취소 키 이벤트, 컷씬 중 로비 이동, 접근 대기 중 로비 이동, 이후 재출격을 추가로 실행했다. 키보드·패드 입력은 게임 컨트롤러에 주입했다. 물리 장치 조작, 스피커 청취 및 패키징 환경은 검증 범위에서 제외했다.

최종 Win64 Development Editor 빌드 후 흑관 어려움을 1440p로 다시 출격했다. 정상 종료와 비행 중 스킵 모두 착지 좌표 및 전투 복구 검사를 통과했다. `FinalFlight/Report.txt`에 82개 통과, 실패 0개로 기록되어 있다.

### 변경 파일

- 에디터 저장 에셋은 `Content/Knight/Maps/L_Raid03.umap`, `Content/Knight/Cinematics/Intros/DA_Intro_Heukgwan.uasset`, `Content/Knight/Cinematics/Intros/DA_Intro_Janyeol.uasset` 세 개다.
- `Source/knight/Raid/`의 `knightRaidGameMode.{h,cpp}`, `knightRaidBossHold.{h,cpp}`, `knightRaidIntroDefinition.{h,cpp}`, `knightRaidIntroDirector.{h,cpp}`, `knightRaidIntroTrigger.h`에서 보스별 대기·재생·착지 설정을 처리한다. `Source/knight/Monster/knightMonsterCharacterBase.cpp`에서 전투 AI의 복귀 위치를 착지 위치에 맞춘다.
- 에디터 배치 및 프로필 설정 도구는 `Tools/Editor/place_boss_approach.py`, `Tools/Editor/build_boss_intros.py`다. 실행 검증은 `Source/knightDev/Private/knightBossIntroCheck.cpp`에 반영했다.

## 초기 구현 및 당시 검증 기록

2026-11-18, `feat/start_scene1118`, UE 5.8.4. 로딩 완료 직후 자동 재생하던 시작 조건만 접근 감지로 변경한다. 기존 얼굴 2초 → 전진 3초 → 포효 2.5초 → 복귀 0.5초, 보스별 애니메이션/사운드/카메라 프로필은 보존한다. 튜토리얼, 난이도 능력치·보상·해금, 세이브 구조는 변경하지 않는다.

## 생명주기

- 로딩 중 실제 레이드 보스를 등록할 때 `FknightRaidBossHold`가 원래 상태를 보관한다. 본체·부착 액터와 부착 컴포넌트의 표시, 숨김 그림자, 소리, tick, 액터 충돌과 이동을 정지한다.
- 로딩 해제 후 `Approach` 단계: 플레이어 이동·공격·카메라·일시정지는 정상 동작한다. 보스만 AI·타깃 갱신·공격·피해·락온에서 제외되고 보스 HUD도 바인딩하지 않는다. 레이드 시계는 0으로 유지한다.
- 별도 레벨 액터 `AknightRaidIntroTrigger`의 Pawn overlap이 실제 플레이어 `AknightCharacter`의 캡슐과 소유 플레이어 컨트롤러를 확인한다. GameMode는 현재 단계·트리거·범위·컨트롤러를 다시 검사한다. 투사체나 다른 Pawn은 시작할 수 없다.
- 감지 구체를 먼저 해제한 뒤 기존 Director를 시작한다. 첫 포즈, 카메라 POV, HUD 숨김, 입력 차단이 준비된 동일 프레임에 보스를 공개한다. 보스 전투 충돌과 타깃 판정은 연출 동안 계속 차단한다.
- 정상 종료/스킵에서 원래 전투 위치와 보스 충돌·타깃·AI, 플레이어 입력·HUD·카메라를 복원한 뒤 레이드 시계를 시작한다. 재접근은 재생하지 않는다.
- 로비 복귀/EndPlay는 Director와 임시 상태를 정리한다. 재출격하면 새 GameMode와 트리거가 생성되어 다시 숨김 대기한다. 시청 기록은 저장하지 않는다.
- 시작 트리거/보스가 잘못 구성되면 자동 재생으로 우회하지 않고 로그를 남기고 로비로 돌아간다.

## 에디터 설정 / 맵

세 맵의 World Outliner에서 `BossEntrance_Approach`를 선택한다. Actor Location으로 감지 중심, `Knight | Boss Entrance > Detection Radius`로 반경을 조절한다. 감지 구체는 보스 액터에 부착하지 않았으며 보스 충돌을 꺼도 동작한다. 기존 PlayerStart와 보스 위치는 변경하지 않았다.

좌표·거리 단위는 cm이다.

| 맵 | 중심 X / Y / Z | 반경 | 기존 PlayerStart와 중심 거리 |
|---|---|---:|---:|
| `/Game/Knight/Maps/L_Raid01` | -332615.91 / -382445.30 / 520.37 | 2400 | 3565.40 |
| `/Game/Knight/Maps/L_Raid02` | 4280 / -2310 / 210 | 2400 | 6267.69 |
| `/Game/Knight/Maps/L_Raid03` | 11760 / -3370 / -5883.96 | 2400 | 3508.68 |

Unreal MCP는 이 세션에 연결되어 있지 않아 실제 Unreal Editor Python commandlet으로 배치하고 세 `.umap`을 저장했다. 새 시네마틱·보스 복제 에셋은 만들지 않았다.

## 코드 및 도구

- `Source/knight/Raid/knightRaidIntroTrigger.{h,cpp}`: 독립적인 에디터 배치 감지 구체.
- `Source/knight/Raid/knightRaidBossHold.{h,cpp}`: 원래 보스·부착물 상태 보관, 숨김, 시뮬레이션과 표시·충돌의 단계별 복원.
- `Source/knight/Raid/knightRaidGameMode.{h,cpp}`, `knightRaidTypes.h`: 접근 대기/재생/전투와 취소 정리.
- `Source/knight/Raid/knightRaidIntroDirector.cpp`: 이동 관성 제거, 첫 카메라 POV를 공개 전에 갱신. 하드 컷 시 렌더러의 이전 카메라 temporal history를 초기화한다.
- `Source/knight/AI/knightBossAIController.cpp`, `Monster/knightMonsterTargetingComponent.cpp`, `Monster/knightMonsterCharacterBase.cpp`: 숨겨진 레이드 보스의 AI·타깃·피격 차단.
- `Source/knight/AbilitySystem/Abilities/knightGameplayAbility.cpp`, `Attributes/knightCoreAttributeSet.cpp`: 대기 중 플레이어의 조작은 유지하면서 보스의 공격·직접 GAS 피해를 차단.
- `Source/knightUI/Foundation/knightUISubsystem.cpp`: 보스 상태 UI 노출 시점.
- `Source/knightUI/ViewModels/knightVM_BossStatus.cpp`: Unbind에서 캐시된 표시 값도 초기화. 첫 실행 검사에서 재출격 후 `bHasMonster`가 남는 결함을 확인하여 수정했다.
- `Tools/Editor/audit_boss_approach.py`, `place_boss_approach.py`: 실제 배치 조회·검증·저장.
- `Source/knightDev/Private/knightBossIntroCheck.cpp`, `Tools/Editor/check_boss_intro.ps1`: 명시적으로 격리된 UserDir/저장 네임스페이스에서만 실행하는 실제 출격 검사.

## 검증 기록

산출물 루트: `D:/Unproject/KnightValidation/BossApproach_20261118_140936/`.

테스트는 선행 퀘스트 완료 기록을 **격리 프로필**에 준비한다. 출격은 실제 GameFlow, 접근은 기존 PlayerStart에서 `AddMovementInput`을 주입한 캐릭터 이동과 실제 overlap이다. 재진입 검사만 테스트 위치 이동을 사용한다. Esc/패드는 Controller InputKey에 주입한다. 물리 장치 수동 조작과 구분한다.

`JanyeolRegression1080/Report.txt`: **181 checks / 0 failures**. 정상 종료, Esc/패드 취소 스킵, 소비된 범위 재진입, 연출 중 이동, 접근 대기 중 이동, 재출격을 6회 연속 검사했다. 첫 시도에서 발견한 재출격 HUD 캐시 결함은 `Unbind()`에서 실제 FieldNotify 값까지 초기화하여 해결했고 이 실행에서 회귀 검증했다.

`Build9.log` / `Build9.exit.txt`: 최종 코드의 `knightEditor Win64 Development`, UE 5.8.4, MSVC 14.44.35225 / Windows SDK 10.0.26100.0, 기본 Unity/Adaptive Unity 구성으로 컴파일·링크 성공(exit 0). 엔진 코드는 수정하지 않았다.

```powershell
D:/Unreal/UE_5.8/Engine/Build/BatchFiles/Build.bat knightEditor Win64 Development D:/Unproject/knight/knight.uproject -WaitMutex -NoHotReloadFromIDE
```

`TriggerPlacement.log`: 세 맵 모두 Map Check 오류/경고 0. `TriggerPlacement.json`에 실제 저장된 액터 경로·좌표·PlayerStart 거리 기록.

`BossMatrix/Report.txt`: **365 checks / 0 failures**. 잔향·흑관 일반, 잔열·잔향·흑관 어려움 각각 정상 종료와 Esc 스킵으로 실제 입장했다. 일반은 1920×1080, 어려움은 2560×1440에서 렌더링했다. 마지막에는 별도 신규 튜토리얼 슬롯으로 실제 `L_Tutorial`에 입장하여 시네마틱/레이드 GameMode 없음, 조작 가능, 미완료 유지도 확인했다.

| 항목 | 결과 / 근거 |
|---|---|
| 접근 전 대기 | 실제 PlayerStart에서 자유 이동, 보스/부착물 숨김, 충돌/피해/타깃/AI 차단, 보스 HUD 없음, 시계 정지 확인 |
| 트리거 독립성 | 보스 충돌을 끈 상태에서 실제 캐릭터 이동으로 진입. 비플레이어 Character와 Pawn 채널의 모의 투사체 overlap은 무시 |
| 첫 진입/중복 진입 | 실제 overlap으로 시작. 활성 연출 재호출 및 종료 후 범위 재진입은 재생하지 않음 |
| 정상 종료/스킵 | 원래 보스 위치, 충돌/타깃/AI, 카메라/HUD/입력 복구, 검은 띠 제거, 이후에만 시계 증가 |
| 재도전/중간 이동 | 대기 중·연출 중 로비 복귀 및 6회 연속 재출격에서 상태 잔류 없음 |
| 난이도 | 실제 등장 전후 체력 보존. 잔열 8500/12750, 잔향 6000/9000, 흑관 9000/13500. 공격력·보상 데이터 미수정 |
| 튜토리얼 | 실제 맵 입장 후 접근 연출 및 조작 차단 없음 |

**남은 시각적 문제:** 잔열의 첫 공개 렌더 프레임에 표면이 갈색 단색처럼 보이고 다음 프레임부터 정상 재질이 나타난다. 직전 일반 플레이 화면에는 보스가 없고 첫 공개 시 카메라/포즈는 맞지만, 재질의 첫 프레임 표현은 해결되지 않았다. 원인은 확정하지 않았다. `CameraCut1440`의 현재 최종 코드 경로는 **71 checks / 0 failures**이나 이는 기능 검사 통과이며 해당 시각적 문제의 해결을 의미하지 않는다.

추가 진단 실행 `FinalMatrix/Report.txt`도 **365 checks / 0 failures**였다. LOD 강제 설정, 최초 공개 렌더 동기화 실험에서도 이 현상은 남아 효과 없는 변경은 제거했다. 최종 코드에는 강제 LOD나 렌더 스레드 동기화가 없다. 최종 코드 재빌드는 위 `Build9`로 확인했다.

### 실제 렌더 캡처

- `BossApproach_Final.mp4`: 잔열 어려움의 접근 대기 → 실제 이동/범위 진입 → 정상 시네마틱 종료 → 전투 시작. `FinalMatrix/Quest_Janyeol_Hard/FrameTimes.csv`의 게임 시간으로 연결한 무음 영상(2560×1440 캡처를 1920×1080으로 출력). 렌더 동기화 진단 실행의 영상으로, 진단 변경 제거 전후 위 첫 프레임 현상은 동일했다.
- `FinalMatrix/Quest_Janyeol_Hard/Frame_0044.png`, `Frame_0045.png`, `Frame_0046.png`: 공개 직전 / 갈색 첫 공개 / 정상 재질 프레임 비교.
- `JanyeolRegression1080/`, `BossMatrix/`, `CameraCut1440/`, `FinalMatrix/`: 각 실행의 `Report.txt`, 런타임 로그와 보스별 캡처.
- `DiffCheck.txt`, `DiffCheck.exit.txt`: 최종 `git diff --check` 결과(exit 0).

보존 확인: `ProtectedBefore.json` / `ProtectedAfter.json`의 기존 사용자·검증 저장 파일 **45개 모두 SHA-256 동일**. 테스트 저장은 외부 `BossIntroTest/Saved/SaveGames/`에만 작성했다. Editor commandlet이 `Saved/Config/WindowsEditor/EditorPerProjectUserSettings.ini`의 에디터 자동 메타데이터를 갱신했으며, 프로젝트 `Config/` 설정은 수정하지 않았다.

### 검증 한계

- 실제 게임 프로세스의 렌더링과 주입 입력을 검사했다. 물리 마우스/키보드/게임패드 수동 조작은 수행하지 않았다. Computer Use는 사용하지 않았다.
- 렌더 캡처는 `-game -RenderOffscreen` 실행이며 패키지 실행 검증은 아니다. 패키징/커밋/푸시 없음.
- 이번 검사는 `-nosound`로 실행했다. 기존 포효 사운드와 프로필 참조는 보존했지만 실제 청취는 미검증이다.
- 보상 정산 전체·실제 공격 피해량 재측정은 이번 시작 조건 변경의 검사 범위가 아니다.
- 런타임 로그의 엔진 초기화 구간에는 `LogAutomationTest: Error: Condition failed` 15건과 기존 CommonUI 진단이 있다. 위 통과 수치는 명시적인 `BossIntroCheck` 결과이며, 전체 로그가 오류/경고 없는 상태라는 뜻은 아니다. 원문 로그를 보존했다.
