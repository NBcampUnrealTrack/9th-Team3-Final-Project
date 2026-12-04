# 철산 튜토리얼 전투장 배치와 검증

작업 브랜치는 `feat/tuto_map1205`이며 기준 커밋은 `df4bee91`이다. 인계서와 작업 전 `L_Tutorial.umap`의 SHA-256이 일치했다. 기존 장비, 철산의 전투 능력치와 학습 판정, 다른 레이드 맵은 수정 대상에서 제외했다.

## 배치

좌표 단위는 cm, 거리는 월드 XY 평면 기준이다. [원본·최종 탑뷰와 충돌 비교](../Saved/Audit/TutorialArena1205/Survey/TutorialArena-TopAndCollision-Released.png)는 두 맵을 같은 위치·폭 77m로 촬영했다. 상단은 장면 조명을 계산한 HDR을 동일한 −2EV로 표시한 검토용 정사영이고, 중단은 재질 기본색, 하단은 25cm 간격으로 측정한 실제 Pawn 충돌면이다. 플레이어 시점과 게임음은 아래 Standalone 영상에 담았다.

| 항목 | 작업 전 | 적용한 배치 |
| --- | --- | --- |
| 전투장 원호의 기준 중심 | (−3100, 0) | (−1600, 0). 입구를 고정한 채 전투장 쪽으로 중심을 옮겼다. |
| 일반 곡벽까지의 반경 | 10.0m | 25.0m. 월드 Z=−80에서 −45° 방향은 10.00→25.00m, −60°는 10.00→24.99m다. 통로 입술로 이어지는 부분은 폭을 유지하도록 보간했다. |
| 터널 PlayerStart | (−5550.00, −39.96, −137.98) | 같은 위치와 진입 방향 |
| `Tutorial_TunnelExit` | (−4190, 0, −30), 반크기 (95, 255, 285) | 같은 위치·크기·태그·오버랩 |
| 입구 폭 | 출구 중심에서 4.732m, A의 배관 단면에서 4.457m | 각각 4.729m와 4.457m. 모두 Z=−80에서 양옆을 향해 잰 충돌면 사이 너비다. |
| 배치된 `BP_Minotaur` | (−2860.00, −754.67, −31.85), 출구에서 15.292m | (−2537.49, −937.66, −38.15), 출구에서 19.000m. 발밑 바닥 Z=−250.38. 실제 컷 시작 시 플레이어와 보스 사이 거리는 진입 방향에 따라 다르다. |

전투장 몸체와 상단 덮개에 튜토리얼 전용 스태틱 메시를 사용했다. 높이·재질 슬롯·문틀 폭을 유지하고 바닥과 곡벽의 UV를 늘어난 실거리에 맞췄다. 기존 바깥 통로와 측면 개구부는 굽은 통로로 연결했다. 맞은편은 원래 터널 규격으로 직선을 연장했다.

검토용 조명 탑뷰에서는 최종 전투장 오른쪽 위 바닥에 직사각형 밝기 경계가 보인다. 같은 위치의 재질 기본색은 연속적이다. 바닥과 반대편 통로를 함께 보는 실제 플레이어 시점, 중앙·외벽의 토벌 카메라에서는 같은 경계가 재현되지 않았다. [실제 플레이어 높이의 바닥](../Saved/Audit/TutorialArena1205/Play/AfterClearCameraCenter/FinishFrames/Death_00001.jpg)

초안 재개방 때 원본 교차로의 `Tunnel_C` 등 소켓에 붙었던 부품 19개가 이동한 것을 발견했다. 교차로 교체 전에 월드 변환을 보존하고 새 부모에 연결해 수정했다. 측면 옆방의 설비·장식 131개는 방과 함께 이동·회전시켰다. 최종 레벨 저장 후 새 에디터에서 기존 액터의 위치·회전·스케일을 다시 대조했고, 계획값에서 허용 오차를 넘은 액터는 0개였다. [최종 충돌 단면 비교](../Saved/Audit/TutorialArena1205/Survey/Collision-Original-Released.png) · [재개방 후 좌표 검사](../Saved/Audit/TutorialArena1205/Map/release-world-transform-audit.json)

배치 시험 중 입구 오른쪽(Y=+105)에서 플레이어가 그대로 서 있으면 철산이 4.28m 앞에서 멈췄다. 내비 경로는 완전했지만 반경 90cm·반높이 210cm인 철산의 캡슐이 `SM_Temp_Tunnel01b53`의 굽은 배관 밑에 실제로 닿았다. 원본 배관의 양 끝 접합점과 액터 위치를 유지하고, 튜토리얼용 메시의 걸리는 굴곡만 최대 90cm 올렸다. 같은 오른쪽 위치에서 철산이 공격해 다리 피해 8.7을 입혔다. 최종 문턱 폭은 그대로이며, 12개 단면 중 천장 배관을 통과하던 한 단면(Z=+100)만 넓어졌다. [배관 전후 단면](../Saved/Audit/TutorialArena1205/Map/EntrancePipe-BeforeAfter.png) · [입구 단면 수치](../Saved/Audit/TutorialArena1205/Map/release-aperture-widths.json)

### 참고도와 실제 지형의 차이

| 대조 지점 | 실제 맵에서 확인한 점 |
| --- | --- |
| 입구 문턱·트리거 | 참고도의 약 4.71m는 단면 위치에 따라 달라진다. 최종 트리거 중심에서는 4.729m이고, 60cm 뒤 A의 배관에서는 4.457m다. `Tutorial_TunnelExit`의 태그는 `Tutorial.TunnelExit`다. |
| 중앙 외벽·바닥 | `SM_Temp_Tunnel01b3`의 일반 원호는 25m다. 철산 배치점·중앙·외벽 처치점 바닥은 모두 Z=−250.38이었다. |
| 측면 통로 굽이 | `Tutorial_SideBend_SM_Temp_Tunnel01b13`의 B 바닥은 Z=−248.39다. 기존 바깥 통로로 이어지는 굽이와 판재 위로 캐릭터가 왕복했다. |
| 맞은편 터널 | `Tutorial_Opposite_SM_Temp_Tunnel01b4`의 C 바닥은 Z=−247.78이다. 원래 폭의 첫 직선에서 C가 닫힌다. |
| 기존 볼륨 ①~⑤ | `BlockingVolume`, `BlockingVolume2`~`5`에 대응한다. ③은 전투장이 열렸을 때 C를 통과할 수 있도록 북쪽 문설주에 두었다. 전투 중 문을 닫는 역할은 별도 게이트가 맡는다. |
| 보스와 입구 사이 | 바닥 내비게이션만 검사하면 오른쪽 입구의 머리 위 곡관 간섭이 드러나지 않았다. 국부 보정 전후를 같은 위치에서 실제 철산 캡슐로 비교했다. |

[원본 액터 좌표](../Saved/Audit/TutorialArena1205/Survey/Original/markers.json) · [최종 액터 좌표](../Saved/Audit/TutorialArena1205/Survey/Released/markers.json) · [바닥 충돌 위치와 법선](../Saved/Audit/TutorialArena1205/Map/new-ground.json)

## 통로와 차단

| 위치 | 중심 XY | 동작 |
| --- | --- | --- |
| A · 진입 터널 | (−4250, 0) | 터널 쪽에서 안쪽으로 실제 출입구 폭을 지나고 플레이어 캡슐 뒤끝까지 선을 넘었는지 검사한다. 컷이 문턱에서 시작하면 걸어 들어갈 기회를 준다. |
| B · 측면 통로 | (−3869.26, −2059.65) | 굽은 통로 안쪽의 진행 방향에 직각으로 막는다. |
| C · 맞은편 터널 | (1430, 0) | 첫 직선 중앙을 가로막는다. |

세 게이트는 함께 닫힌다. 닫힌 면은 Pawn을 막고 카메라 채널을 무시한다. 결과 확정이나 플레이어 사망 때 다시 열고, 새 시도에서는 열린 상태로 초기화한다. 후방의 기존 ②는 유지하고, ①·④는 측면 곡벽, ③은 C 옆 문설주, ⑤는 새 상단 경계에 사용했다.

측면 B에는 원본 통로의 15,216개 삼각형에서 파생한 곡면 충돌을 사용했다. 최종 재개방 검사에서 B의 양쪽으로 각각 26개, C에서 33개 플레이어 캡슐 이동 구간이 이어졌다. 철산 배치점에서 중앙, 남측, 외벽, 측면, 입구, 맞은편 터널까지 9개 목적지 모두 완전한 내비 경로를 얻었다. [B 양방향 측정](../Saved/Audit/TutorialArena1205/Map/release-side-travel-lanes.json) · [C와 철산 경로](../Saved/Audit/TutorialArena1205/Map/release-fixed-corridors.json)

격리된 게임 클라이언트에서 플레이어를 B의 시험 시작점에 한 번 배치하고, 이후 CharacterMovement 이동 입력으로 굽이와 목재 판자를 지나 기존 바깥쪽 터널까지 왕복했다. 65개 경유점을 모두 통과했다. 이동 46.38m, 11.33초였고 표본 85개 모두 걷기 상태였다. [B 왕복 로그](../Saved/Audit/TutorialArena1205/Map/standalone-side-receipt.json)

상면 촬영과 실제 게임 로그를 대조하다가 B의 `Tutorial_SideBend_SM_Temp_Tunnel01b13`·`…b14`에서 재질이 기본 체크무늬로 대체되는 것을 발견했다. 두 액터의 슬롯 2(`MI_Env_Decal_ConcreteEdge01a`)와 슬롯 3(`MI_Env_2ly_ConcreteFloor01a`)는 스플라인 메시용 셰이더가 필요했다. 공유 부모 재질 두 개에서 해당 사용 플래그만 켰다. 각 1회 출격 기준 해당 경고는 원본 0건, 확장 직후 2건, 수정 후 0건이었다. 실제 플레이어 카메라의 선로·바닥·벽 세 구도를 0.000002cm 이내로 재현해 재촬영했다. 어두운 통로에서 화면 전체의 평균 차이는 RGB 0.67~0.79/255였다. [실제 B 통로 전후](../Saved/Audit/TutorialArena1205/Play/Bend-SplineMaterial-A-B.jpg) · [위치와 런타임 경고 대조](../Saved/Audit/TutorialArena1205/Play/Bend-SplineMaterial-A-B.json) · [에디터에서 저장한 속성](../Saved/Audit/TutorialArena1205/Survey/Materials/saved.json)

게이트 런타임 검사 56개가 최종 맵에서도 통과했다. 열린 A·B·C는 양쪽에서 240cm씩 이동할 수 있었다. 닫힌 세 면 앞에서 구르기는 137.90cm 진행 후 정지했다. 보스를 바라본 상태의 같은 넉다운은 빈 공간에서 233.14cm, 문 앞에서는 26.0cm 밀린 후 멈췄다. 정지 위치에서 문 중심까지 62cm로 게이트 반깊이 20cm와 플레이어 반경 42cm의 합과 일치했다. 곡벽·모서리 5곳은 각 3방향으로 검사했다. 사망 재시작을 포함한 두 시도에서 각각 한 번만 닫혔다. 이 검사는 그래픽 출력을 끈 실제 게임에서 위치, Enhanced Input, GAS 이벤트, 개발 사망 명령을 주입했다. [최종 56개 검사](../Saved/Audit/TutorialArena1205/Gates/Runtime_051330/summary.json) · [탑뷰와 차단 볼륨 대조](../Saved/Audit/TutorialArena1205/Survey/TutorialArena-TopAndCollision-Released.png)

## 비가시 장식

| 조사 대상 | 근거와 적용 |
| --- | --- |
| `SM_WoodPallet01d` | 팔레트 맨 위 Z=−502.54, 그 위 바닥 Z=−250.38. 최상단 아홉 점 모두 바닥보다 2.52m 이상 낮다. 실제 파생 메시의 렌더 삼각형으로 입구·전투장·처치 시점 후보에서 검사한 시선 1,035개가 모두 막혔다. 독립 장식이며 숨김 상태의 그림자·간접광 옵션도 꺼져 있다. 게임 표시와 액터 충돌을 껐다. |
| 판재 3개·다른 팔레트·드럼통 | 낮은 북쪽 구역을 향해 열린 시선이 확인됐다. 해당 구역과 장식을 유지했다. |
| 맞은편 굽이 너머 등기구 2개 | 점광원 반경은 5m였으나 구역을 향한 일부 시선이 열렸다. 등기구와 조명을 유지했다. |
| 터널 외피·지지 바닥·천장·볼륨 | 바닥 지지, 이탈 방지, 보스 경로, 그림자와 반사에 쓰이는 구조를 유지했다. |

팔레트의 물리 시뮬레이션은 원래 꺼져 있었다. `Actor Hidden In Game`을 켜고 `Actor Enable Collision`을 껐다. 기존 메시의 충돌 프리셋은 `BlockAll`이다. 인접 조명은 같은 사양으로 유지했다. [액터의 변경 전후 값](../Saved/Audit/TutorialArena1205/Map/optimized-prop.json) · [실제 삼각형을 이용한 가시성 검사](../Saved/Audit/TutorialArena1205/Survey/geometry-visibility.json)

## 실행 기록

아래 비교는 개인 플레이 세이브와 분리된 슬롯에서 진행했다. 원본의 예전 실행 기록(1.54초 보행)은 다른 에디터 DLL에서 얻은 값이다. 이번 배치 전후의 연출 비교는 같은 소스의 철산 애니메이션이 적용된 상태를 기준으로 삼았다.

발 컷은 조우 후 1.30초, 얼굴 컷은 5.30초의 게임 프레임을 골랐다. 중앙 얼굴 상승 컷에서는 2.83초에 뿔 끝이 프레임을 벗어나 있었고, 2.93초에는 두 뿔과 눈·입이 함께 들어왔다. 3.7초 부근에는 원본과 확장본 모두 철산이 손을 얼굴 앞으로 올리며 잠시 가린다. 5.30초에는 두 뿔과 눈, 열린 입이 모두 보인다. [보행·포효 전후 캡처](../Saved/Audit/TutorialArena1205/Play/BeforeAfterEncounter.jpg) · [얼굴 상승 프레임](../Saved/Audit/TutorialArena1205/Play/FinalFirstReveal.jpg)

먼저 원본과 배치·카메라를 수정한 맵을 1280×720 Standalone에서 비교했다. 이 표와 발굽·가시선 정밀 검사는 B 통로의 재질 플래그를 저장하기 전에 수행했다. 동일한 방향으로 접근하고 조우 직후부터는 이동과 선제공격을 멈췄다. 세 방향 모두 컷 1회, 보행 2.08초, 전진 293.15cm였다. 보행 중 캡슐의 Z는 −38.15cm였고 실제 수평 속도는 140.69~140.74cm/s로 중간 정지나 역행이 없었다. 1.30초에는 화면에서 가까운 갈라진 발굽이 지면 가까이에 있고 반대 발의 밑면이 들려 있었다. 얼굴로 올라가는 카메라는 기존 0.48초와 FOV 53→68°를 사용했다. [세 방향 접지 비교](../Saved/Audit/TutorialArena1205/Play/FootstepContact-Lanes.jpg)

중앙 영상의 활성 음원을 대조했다. 발·얼굴 컷에서는 탐색곡 `BGM_TUT_001_Minotaur_Phase0_Explore_Loop`이 재생됐다. 조작 복귀 프레임에서 이동 입력 차단이 풀리고 전투곡 `BGM_TUT_001_Minotaur_Phase1_Combat_Loop`과 탐색곡이 함께 재생됐다. 첫 공격 때는 전투곡으로 전환이 끝났다. [이벤트별 카메라·이동 차단과 음원](../Saved/Audit/TutorialArena1205/Play/AfterHandoffSoloFilmCenter/Center/events.json)

첫 포효 음원은 조우 후 2.57~2.58초에 재생됐고, 포효 트랙의 0.000·1.400·2.750초 노티파이가 게임 로그와 실제 녹음에 남았다. 포효 진입 분기의 카메라 흔들림 요청값은 0.60이다. 흔들림의 독립 진폭과 실물 패드 진동은 미측정이다. 예전 `AN_Minotaur_WalkF`에는 `SC_Minotaur_Footstep` 노티파이가 있다. 이번 레벨 작업 전 이미 교체된 철산의 `AN_Cheolsan_046_Walk`에는 사운드·커스텀 노티파이 참조가 없었고, 배치 전후 세 방향 모두 보행 발소리 호출은 0건이었다. 기존 보행 클립을 그대로 사용했다.

| 진입 | 조우 시 실제 거리 전→후 | 조우→조작 복귀 전→후 | 복귀→철산 이동(배치 확인본) | 복귀→첫 공격 전→후 | 원본 / 배치 확인 영상 |
| --- | --- | --- | --- | --- | --- |
| 중앙 | 16.49→20.13m | 8.16→8.17초 | 0.03초 | 11.99→15.24초 | [기존](../Saved/Audit/TutorialArena1205/Play/BeforeFilmActual/Center/Encounter.mp4) · [배치 확인·게임음](../Saved/Audit/TutorialArena1205/Play/AfterHandoffSoloFilmCenter/Center/Encounter-Audio.mp4) |
| 왼쪽(Y=−105) | 16.00→19.69m | 8.15→8.16초 | 0.06초 | 12.17→15.95초 | [기존](../Saved/Audit/TutorialArena1205/Play/BeforeFilmActual/Left/Encounter.mp4) · [배치 확인·게임음](../Saved/Audit/TutorialArena1205/Play/AfterHandoffSoloFilmLeft/Left/Encounter-Audio.mp4) |
| 오른쪽(Y=+105) | 17.00→20.63m | 8.17→8.15초 | 0.05초 | 18.70→16.11초 | [기존](../Saved/Audit/TutorialArena1205/Play/BeforeFilmActual/Right/Encounter.mp4) · [배치 확인·게임음](../Saved/Audit/TutorialArena1205/Play/AfterHandoffSoloFilmRight/Right/Encounter-Audio.mp4) |

중앙·왼쪽에서는 첫 공격까지 각각 3.25초, 3.78초 길어졌다. 복귀 후 AI는 0.03~0.06초에 접근을 시작했다. 첫 공격의 종류와 발동 거리는 실행마다 달랐다. 오른쪽은 배관을 고친 뒤 원본보다 2.59초 빨라졌다.

왼쪽에서 정면으로 돌아오던 기존 카메라는 문설주와 배관에 철산이 가려졌다. 수정한 카메라는 완전히 암전된 프레임에서 플레이어 카메라의 좌우 방향만 철산에 맞춘다. 왼쪽 실영상의 복귀 0.50초에는 철산의 몸통과 어깨가 보인다. 0.40초의 머리 시야선 1개는 입구 메시를 스쳤고 1.20초에는 머리·가슴·양쪽 쇄골까지 모두 열렸다. 중앙과 오른쪽은 첫 복귀 표본부터 네 지점으로 시야가 열렸다. [왼쪽 복귀 전후](../Saved/Audit/TutorialArena1205/Play/RestoreLeftBeforeAfter.jpg) · [세 방향 복귀 화면](../Saved/Audit/TutorialArena1205/Play/GameplayHandoff-Final.jpg) · [발·얼굴·복귀 장면](../Saved/Audit/TutorialArena1205/Play/Final-Lanes.jpg)

전체 렌더링으로 수행한 DX12 인라인 PIE는 중앙의 첫 공격까지 간 뒤 `DXGI_ERROR_DEVICE_HUNG`으로 종료되어 좌우 실영상은 각자 독립된 DX12 Standalone에서 검증했다. 최종 DLL의 에디터 PIE는 그래픽 출력을 끈 채 세 방향 모두 정상 종료했다. 실제 카메라와 뼈 좌표를 잇는 60개 가시선이 통과했고, 조작 복귀 후 정지해 있던 플레이어에게 15.60~16.00초 사이 자발 공격이 시작됐다. 물리 키보드·패드의 수동 조작이나 패키지 실행 검증은 수행하지 않았다. [NullRHI PIE 결과](../Saved/Audit/TutorialArena1205/Play/NativeReturnNullPIE_052759/NativeReturnResults.json) · [DX12 인라인 PIE 로그](../Saved/Audit/TutorialArena1205/Play/AfterFinalPIE/Editor.log)

중앙에서는 화면 캡처가 게임을 멈추지 않는 방식으로 보행 196프레임을 한 번 더 기록했다. 조우 후 1.30초에는 화면 왼쪽 발이 체중을 받는다. 오른쪽 뒤꿈치가 낮아진 뒤 1.42~1.44초에 밑창 전체가 지면과 평행해졌고, 약 1.62초부터 반대 발이 들렸다. 해당 구간의 최장 프레임 간격은 18.24ms였다. 접지 직후 0.10초에 캡슐은 14.12cm, 지지발의 `Toe0`는 수평 3.49cm 움직였다. 발굽 밑면의 미세한 미끄러짐까지 계측하지는 않았다. [발 클로즈업·원속도·무음](../Saved/Audit/TutorialArena1205/Survey/ReleasedFinishViews/PreCenter0/Footwork/Footwork-Realtime.mp4) · [접지 연속 프레임](../Saved/Audit/TutorialArena1205/Survey/ReleasedFinishViews/PreCenter0/Footwork/HeelDetail.png)

### 재질까지 저장한 최종본의 조우 영상

세 번 모두 각자 새 D3D12 Standalone 프로세스로 로비에서 튜토리얼에 출격했다. 아래 시간은 실제 진입 이벤트부터 측정한 게임 시간이다. 영상을 촬영하는 동안에는 보행·포효 스틸을 얻기 위한 동기 캡처도 껐다. 각 영상은 실제 게임의 1280×720 화면과 48kHz 스테레오 마스터 믹스를 담았다.

| 진입 방향 | 컷 시작 실제 거리 | 조우→조작 복귀 | 복귀→철산 이동 시작 | 복귀→첫 공격 | 게임음 포함 영상 |
| --- | ---: | ---: | ---: | ---: | --- |
| 중앙 | 20.18m | 8.17초 | 0.05초 | 15.71초 | [중앙 조우](../Saved/Audit/TutorialArena1205/Play/AfterHandoffMaterialSoloFilmCenter/Center/Encounter-Audio.mp4) |
| 왼쪽 | 19.70m | 8.17초 | 0.05초 | 15.91초 | [왼쪽 조우](../Saved/Audit/TutorialArena1205/Play/AfterHandoffMaterialSoloFilmLeft/Left/Encounter-Audio.mp4) |
| 오른쪽 | 20.63m | 8.15초 | 0.04초 | 16.11초 | [오른쪽 조우](../Saved/Audit/TutorialArena1205/Play/AfterHandoffMaterialSoloFilmRight/Right/Encounter-Audio.mp4) |

[세 방향 발굽·포효·복귀·첫 공격 비교](../Saved/Audit/TutorialArena1205/Play/MaterialFinal-Encounter-Views.jpg) · [영상 길이·게임음·프레임 검증 기록](../Saved/Audit/TutorialArena1205/Play/MaterialFinal-Encounter-Receipt.json)

### 분노 후 회피와 재접근

현재 브랜치에서 분노 후 첫 회피 교육은 철산의 돌진 `AM_Minotaur_Ram`에 연결된다. 실제 로비 출격 후 위치와 분노 게이지를 시험용으로 설정했다. 분노 포효, 돌진, 우측 상단의 구르기 안내가 이어졌다. 3.17초 동안 수집한 32개 표본 모두 게임 시간·몽타주 재생 위치·두 캐릭터의 좌표가 같았다. Space를 한 번 주입하자 16ms 뒤 재개, 47ms 뒤 `AM_Knight_1H_Roll_BackRight`를 관찰했다. 돌진은 1.83초 동안 21.97m 이동했고, 철산이 재접근해 일반 공격 5·4·2를 이어 갔다. 마지막 두 캐릭터 간격은 1.32m였다. 이 검사는 NullRHI 실게임에서 UMG의 실제 가시성과 애니메이션을 관찰했다. [돌진·구르기·재접근 측정값](../Saved/Audit/TutorialArena1205/Map/EnragedRamRuntime/runtime-verdict.json)

Development Editor에서는 튜토리얼 게임 모드와 연관된 C++ 및 UHT 생성 모듈을 다시 컴파일했다. 중간 산출물에 오래된 클래스 레이아웃이 남았을 때 새 프로세스의 GC 중 크래시가 발생했고, 같은 DLL에서 타이틀 맵으로 재현했다. 의존 모듈을 다시 빌드한 후 타이틀과 튜토리얼 맵을 새로 열어 통과했다. 복귀 카메라까지 반영한 최종 DLL의 SHA-256은 `425a9a14799531ae57839035492cba272815b9f7534d1e939890d9e0949fa78d`다. [모듈 재빌드](../Saved/Audit/TutorialArena1205/BuildLayout.log) · [최종 빌드](../Saved/Audit/TutorialArena1205/BuildRelease.log)

### 처치 위치와 카메라

격리 슬롯의 실제 전투에서 위치와 철산의 체력 0 도달을 시험용으로 설정했다. 탈진 상태에서 일반 공격을 입력한 뒤 장착 무기 단절의 비상참을 실제로 발동해 사망 몽타주, 토벌 카메라, 결과 위젯과 지급액을 관찰했다. 다음 시간은 세 위치를 같은 방법으로 시험한 기능 검증 실행의 실시간이다. [실행 로그와 결과](../Saved/Audit/TutorialArena1205/Play/FinishSummary.json)

| 처치 지점 XY(cm) | 스킬 입력→사망 카메라 | 카메라→결과 위젯 | 해당 슬롯 골드 |
| --- | ---: | ---: | ---: |
| [중앙 (−1600, −800)](../Saved/Audit/TutorialArena1205/Play/AfterClearCameraCenter/Finisher.mp4) | 1.11초 | 9.44초 | 0→1,000 |
| [외벽 (−450, −1760)](../Saved/Audit/TutorialArena1205/Play/AfterClearCameraWall/Finisher.mp4) | 1.13초 | 9.45초 | 0→1,000 |
| [측면 통로 입구 (−3387, −1555)](../Saved/Audit/TutorialArena1205/Play/AfterClearCameraSide/Finisher.mp4) | 1.17초 | 9.39초 | 0→1,000 |

측면 처치의 카메라 중심은 벽 밖에 있었지만, 컷 시작 후 0.60~0.68초에 `SM_Pipe01a_4m15`와 `SM_Pipe01a_4m16`가 전경에서 철산을 가렸다. 25개 표본에서 머리 시야가 3번, 가슴 시야가 2번 막혔다. 튜토리얼 호출에서 실제 얼굴 뼈 `Bip001-Head`를 전달하고, 컷의 시작·중간·끝에서 얼굴과 가슴까지의 시야에 여유가 있는 궤도를 고르게 했다. 컷 안에서는 같은 방향을 유지한다. 같은 처치 좌표에서 다시 촬영한 25개 표본 모두 두 시야가 열렸고, 쓰러지는 동작과 결과창이 이어졌다. [같은 시각의 전후 화면](../Saved/Audit/TutorialArena1205/Play/FinishCompareSide.jpg) · [측면 실플레이 영상](../Saved/Audit/TutorialArena1205/Play/AfterClearCameraSide/Finisher.mp4) · [카메라 수정 빌드](../Saved/Audit/TutorialArena1205/BuildFinishCamera.log)

## 비가시 팔레트 정리 전후의 성능

스플라인 재질 누락을 발견하기 전에도 같은 절차를 한 번 실행했다. 당시 중앙 입구 P95는 15.36→16.24ms, 외벽 포효의 최대 프레임 중앙값은 21.38→41.69ms였다. 아래 최종 측정에는 두 부모 재질을 저장하고 게임 경고가 사라진 버전을 사용했다. [재질 보정 전의 첫 측정](../Saved/Audit/TutorialArena1205/Survey/ReleasedPerformance/performance.md)

확장과 카메라 보정을 마친 같은 레벨에서 `SM_WoodPallet01d` 하나의 표시와 충돌만 바꿔 비교했다. i5-10400F·RTX 3060 Ti에서 Development Standalone, DX12, 1280×720, High, 렌더 스케일 100%로 고정했다. 중앙·외벽 처치 각각 정리 전과 후에 예열 1회와 본 측정 3회를 수행했다. 16회 모두 결과창에 도달했고, 기록된 53,127프레임을 구간 이벤트와 대조했다. 본 측정 12회의 첫 공격은 모두 같은 `AM_Minotaur_Attack3`였고 부위 피해가 기록됐다. 이를 위해 첫 패턴 가중치와 처치 위치·치사 신호를 시험에서 통제했다. 확장 전후 레벨 전체의 성능 차이는 이 표에서 측정하지 않았다.

| 구간 | 중앙 처치 P95 전→후(ms) | 중앙 판정 | 외벽 처치 P95 전→후(ms) | 외벽 판정 |
| --- | ---: | --- | ---: | --- |
| 터널 | 14.34→13.71 | 변화 없음 | 13.66→14.78 | 변화 없음 |
| 입구 | 14.33→15.37 | 변화 없음 | 14.59→14.62 | 변화 없음 |
| 보행 | 15.15→16.11 | 변화 없음 | 15.23→15.90 | 변화 없음 |
| 얼굴·포효 | 13.24→13.90 | 변화 없음 | 13.22→14.95 | 변화 없음 |
| 복귀·접근 | 15.19→14.83 | 개선(P95) | 15.26→14.82 | 변화 없음 |
| 첫 교전 | 15.17→15.09 | 변화 없음 | 14.75→15.32 | 변화 없음 |
| 처치 전환 | 37.27→33.87 | 보류(회당 9~12프레임) | 39.16→32.83 | 보류(회당 10~12프레임) |
| 처치 컷 | 14.47→14.12 | 변화 없음 | 13.85→14.05 | 변화 없음 |

수치는 세 실행의 중앙값이며 판정에는 인계서에서 지정한 구간별 지표와 반복 간 범위를 적용했다. 중앙에서 조작이 돌아온 뒤 첫 교전 전까지 P95가 15.19→14.83ms로 줄었다. 나머지 판정 가능한 13개 구간은 반복 변동 안에 있었다. 가장 긴 단발은 정리 전 외벽 세 번째 실행의 첫 교전(26.754초)에서 164.03ms였고, 같은 프레임에 기록된 Game/Draw/GPU는 5.57/11.77/7.88ms였다. 이 한 프레임의 지연 원인은 특정하지 못했다. 팔레트 정리로 전반적인 성능 향상을 확인하기는 어렵다. [전후 각 3회의 측정값과 변동 폭](../Saved/Audit/TutorialArena1205/Survey/MaterialVerifiedPerformance/ThreeRuns.md) · [구간별 프레임·스레드 시간 및 피크](../Saved/Audit/TutorialArena1205/Survey/MaterialVerifiedPerformance/performance.md) · [렌더링·물리·광원 카운터](../Saved/Audit/TutorialArena1205/Survey/MaterialVerifiedPerformance/EngineCountersSummary.csv)

같은 자세에서 팔레트 표시를 전환해 보행·포효·첫 공격을 비교했다. 처치 컷은 첫 섬광이 걷힌 뒤 0.60초 시점에 중앙과 외벽에서 추가 촬영했다. 두 처치 위치 모두 정리 전후 채널 차이(0~255)의 95백분위가 1이었다. [동일 구도 비교](../Saved/Audit/TutorialArena1205/Survey/MaterialVerifiedPerformance/VisibilityComparison.jpg) · [비교 수치](../Saved/Audit/TutorialArena1205/Survey/MaterialVerifiedPerformance/VisibilityDifferences.json)

### 같은 구간의 연출·충돌 판정

| 구간 | 화면·소리 | 충돌·경로 |
| --- | --- | --- |
| 터널·입구 | 세 방향에서 각 1회 등장. 출구의 탐색곡 확인 | 문턱에서 컷이 시작돼도 진입 가능. 캡슐 전체 통과 후 A·B·C 차단 |
| 보행 | 발을 번갈아 디디는 순서 확인. 걸음 소리 누락은 원본에서도 관찰 | 캡슐 이동 중 멈춤·역행 없음. 밑창의 미세 미끄러짐은 미확인 |
| 얼굴 상승·포효 | 얼굴 구도와 게임음 확인. 손이 얼굴 앞을 지나는 자세는 원본에서도 관찰 | 게이트의 Camera 무시 확인 |
| 복귀·접근 | 왼쪽 복귀 첫 화면에서 몸통이 보임. 0.4초 머리 시야선 한 곳은 입구에 스침 | 오른쪽 국부 배관 보정 후 정지한 플레이어에게 정상 접근 |
| 첫 교전 | 양쪽 처치 조건의 본 측정 12회 모두 같은 첫 공격과 피해를 기록 | 측면 왕복, 외벽과 게이트 구르기·넉백 차단 확인 |
| 처치 전환·처치 연출 | 중앙·외벽·측면 모두 실제 무기 스킬 명중 후 사망 컷과 결과창 표시 | 측면 배관 가림 보정 후 25개 표본에서 머리·가슴 시야 확보 |

## 변경한 레벨과 에셋

| 경로 | 변경 내용 |
| --- | --- |
| `Content/Knight/Maps/L_Tutorial.umap` | 전투장과 연결 통로, 철산 배치, 차단 볼륨, 장식과 내비게이션을 저장했다. 최종 SHA-256은 `d23eab7656b1317fb470823d4cc40509dd1386455bc339e9b02ba35781a01e4f`다. |
| `Content/Knight/Environment/Tutorial/SM_TutorialArena_Junction.uasset` | 고정 폭 통로를 확장된 지면·벽에 잇는 교차로 |
| `Content/Knight/Environment/Tutorial/SM_TutorialArena_Crown.uasset` | 확장된 교차로의 상단 구조 |
| `Content/Knight/Environment/Tutorial/SM_TutorialArena_SideCollision.uasset` | 꺾인 측면 통로의 바닥·벽·천장 충돌 |
| `Content/Knight/Environment/Tutorial/SM_TutorialArena_EntrancePipe.uasset` | 철산의 입구 접근에 여유를 주는 국부 곡관 |
| `Content/UndergroundTunnel/Materials/Master/M_Env_Advanced_2lyr.uasset` | 굽은 B 통로에 콘크리트 바닥을 그릴 수 있도록 `Used with Spline Meshes`를 꺼짐에서 켜짐으로 저장했다. |
| `Content/UndergroundTunnel/Materials/Master/M_Env_Decal_Mesh.uasset` | 같은 통로의 콘크리트 가장자리 재질에 필요한 `Used with Spline Meshes`를 꺼짐에서 켜짐으로 저장했다. |
| `Source/knight/Tutorial/KnightTutorialGameMode.cpp` · `.h` | 캡슐 전체가 출입구를 통과했는지 검사하고 세 게이트의 닫힘·복원을 관리한다. |
| `Source/knight/Raid/knightRaidFinishPresentation.cpp` · `.h` | 튜토리얼 토벌 컷에서 사용할 얼굴 뼈와 배관 뒤 가림을 고려해 촬영 방향을 고른다. |
| `Source/knight/Tutorial/KnightTutorialEntrance.cpp` · `.h` | 암전 중 플레이어 카메라의 좌우 방향을 철산에 맞춰 문설주 가림을 줄인다. 등장과 처치 연출이 철산의 같은 얼굴 뼈를 사용한다. |

저장한 파생 메시 네 개는 새 에디터 프로세스에서 각 컴포넌트의 실제 참조와 에셋 레지스트리 양쪽에서 확인했다. 최종 맵을 다시 열었을 때 Map Check는 오류 0건·경고 0건이었다. 맵과 비교본의 해시, 영상, 로그는 작업 공간의 `Saved/Audit/TutorialArena1205`에 있다. [에셋 참조](../Saved/Audit/TutorialArena1205/Map/release-asset-references.json) · [저장본 해시](../Saved/Audit/TutorialArena1205/Map/release-save-receipt.json) · [맵 재개방·Map Check 로그](../Saved/Audit/TutorialArena1205/Survey/ReleasedTop/Top.log)
