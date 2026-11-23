# L_Raid03 외부 에셋 출처

흑관 맵 `L_Raid03` 바닥·폴리지 작업(#889)에서 Fab으로 받아 쓴 에셋과, 같은 작업에 쓴 기존 외부 팩을 정리한다.

## Fab (Quixel Megascans)

에디터 Fab 창에서 Medium(2K) 품질로 받았다. 받은 뒤 `Content/Fab`에서 `Content/Knight/Environment/Megascans`로 옮겼고, 이름은 바꾸지 않았다. Fab 페이지 ID는 각 에셋의 가져오기 기록에 남아 있는 값이다.

| 에셋 | Megascans ID | Fab 페이지 | 프로젝트 위치 | 쓰는 곳 |
| --- | --- | --- | --- | --- |
| Forest Rocky Ground | wc2hbd0 | [976486ee-…](https://www.fab.com/listings/976486ee-3be9-4c78-8599-e6a5104423f6) | `Megascans/GroundSlabs/Forest_Rocky_Ground_wc2hbd0` | 바닥 돌판 `FT_Raid03_Slab_Forest` |
| Forest Rock Shelf | wjsqdii | [cb78628a-…](https://www.fab.com/listings/cb78628a-5502-4134-a77d-986a34882462) | `Megascans/GroundSlabs/Forest_Rock_Shelf_wjsqdii` | 바닥 돌판 `FT_Raid03_Slab_Shelf` |
| Icelandic Rocky Ground | tb5aefeda | [4177cc3c-…](https://www.fab.com/listings/4177cc3c-b793-4bf8-a631-dd965e05fc6f) | `Megascans/GroundSlabs/Icelandic_Rocky_Ground_tb5aefeda` | 바닥 돌판 `FT_Raid03_Slab_Ice1` |
| Icelandic Rocky Ground | slulJ | [8a683469-…](https://www.fab.com/listings/8a683469-eaf3-4d5f-a34b-564d2c3ce9e2) | `Megascans/GroundSlabs/Icelandic_Rocky_Ground_slulJ` | 바닥 돌판 `FT_Raid03_Slab_Ice2` |
| Sandstone Rocky Ground | vmhdcfa | [0d095b25-…](https://www.fab.com/listings/0d095b25-18c4-4b7a-b17f-b9516be4a5e5) | `Megascans/GroundSlabs/Sandstone_Rocky_Ground_vmhdcfa` | 바닥 돌판 `FT_Raid03_Slab_Sand1` |
| Sandstone Rocky Ground | vmhccgv | [cc78563e-…](https://www.fab.com/listings/cc78563e-5fbc-4b1f-84fb-af9b33f8f7ed) | `Megascans/GroundSlabs/Sandstone_Rocky_Ground_vmhccgv` | 바닥 돌판 `FT_Raid03_Slab_Sand2` |
| Sandstone Rocky Ground | vd3oeic | [080b2ac1-…](https://www.fab.com/listings/080b2ac1-bf23-42f3-b6b3-8d7e23adefd7) | `Megascans/GroundSlabs/Sandstone_Rocky_Ground_vd3oeic` | 바닥 돌판 `FT_Raid03_Slab_Sand3` |
| Dry Grass | tbbqejqr | [472c99c7-…](https://www.fab.com/listings/472c99c7-2d67-4190-9ad4-3bb04cfc80f3) | `Megascans/DryGrass` (재질·텍스처) | 마른 풀 `FT_Raid03_DryGrass_A~E` (메시는 `Raid03/Foliage/SM_Raid03_DryGrass_*`로 복사, 재질은 `MI_Raid03_DryGrass`) |

`Megascans/Master`(M_MS_* 재질, QMF_* 함수, 기본 텍스처, `QMPC_GlobalFoliageActor`)는 위 에셋을 받을 때 Fab이 함께 가져온 Megascans 공용 재질이다. 위 에셋의 재질이 이것을 부모로 쓴다.

### 라이선스

Fab Standard License를 따른다. 패키지한 게임 안에 넣어 배포하는 것은 되지만, 원본 에셋 파일 자체를 다시 배포하거나 판매할 수는 없다. 정확한 조건은 [Fab EULA](https://www.fab.com/eula)를 확인한다.

### 받았지만 쓰지 않아 지운 것

아래는 받은 뒤 시험하고 쓰지 않기로 해서 프로젝트에서 지웠다. 다시 쓸 때는 Fab에서 새로 받는다.

- 3D: Stones and Pebbles Pack (ukinbhhiw), 크게 키우면 줄무늬 덩어리처럼 보임
- 데칼: Rock In Gravel (sdvrb3l), Dirt Pile (slqqqld), Rock In Ground (senfwnn, sengabn), Forest Floor Compost (teiotnh)
- 표면: Soil And Gravel (omfqp0, omfqu0), Round Gravel (okosX0)

## 이번 작업에 쓴 기존 외부 팩

새로 받지 않고, 프로젝트에 이미 있던 팩을 다시 썼다.

| 팩 | 에셋 | 쓰는 곳 |
| --- | --- | --- |
| DragonCave | `SM_InfernoRock05~07`, `MI_InfernoRock01` | 자갈 폴리지의 돌·큰 돌 (`FT_Raid03_Gravel_Rock*`, `Boulder*`). `MI_InfernoRock01`은 폴리지 사용 플래그를 켜서 저장함 |
| DragonCave | `SM_InfernoRock02~04` 등 | 북쪽 협곡 낙석, 벽 틈·만 보강 바위 (`Raid03_N_*`, `Raid03_WallFill344_*`, `Raid03_CrackFill344_*`, `Raid03_E_BayFill_*`) |
| UnrealNormandy | `SM_Stone_00A~03A`, `SM_DebrisScatter_00A/01A` | 자갈 폴리지의 작은 돌·잔해 판 (`FT_Raid03_Gravel_Stone*`, `Carpet*`). 재질은 폴리지 타입에서 `MI_InfernoRock01`로 덮어씀 |
