# D3D12Helper サンプル

D3D12Helperの主要機能を個別に確認できるサンプル集です。

| サンプル | 内容 | 主に使う機能 |
| --- | --- | --- |
| [`01_HelloDevice`](01_HelloDevice) | Device初期化、Adapter・Queue情報表示 | `D3D12Core` / `D3D12CoreConfig` |
| [`02_ComputeGrayscale`](02_ComputeGrayscale) | Compute grayscaleとCPU readback | `D3D12ComputePipeline` / SRV / UAV / Readback |
| [`03_HelloTriangle`](03_HelloTriangle) | Win32 windowへ三角形描画 | SwapChain / RTV / `D3D12GraphicsPipeline` |
| [`04_ParallelCompute`](04_ParallelCompute) | 複数threadでcommandを並列記録 | thread別Context / Descriptor / Fence |
| [`05_BufferCompute`](05_BufferCompute) | Structured BufferによるSAXPY | Buffer / Root Descriptor / Readback |
| [`06_UploadRingStreaming`](06_UploadRingStreaming) | 毎frame texture更新 | `D3D12UploadRing` / transfer helper |
| [`07_ProcessingFusedConvertResize`](07_ProcessingFusedConvertResize) | NV12→RGBA resizeを1 dispatchで実行 | `D3D12FusedProcessor` / YUV plane view |
| [`08_ProcessingP010Rgba16`](08_ProcessingP010Rgba16) | P010 / RGBA16F Processing | P010 plane / `D3D12FormatConverter` |
| [`09_ProcessingBlur`](09_ProcessingBlur) | Gaussian / Box blur | `D3D12Blurrer` |
| [`10_ProcessingRegionEffect`](10_ProcessingRegionEffect) | 円形・矩形region effect | `D3D12RegionEffectProcessor` |
| [`11_ProcessingRegionBlur`](11_ProcessingRegionBlur) | 領域内・領域外blur | `D3D12RegionBlur` |
| [`12_ProcessingColorAdjust`](12_ProcessingColorAdjust) | brightness / contrast / gamma / saturation | `D3D12ColorAdjuster` |
| [`13_ProcessingKernelFilter`](13_ProcessingKernelFilter) | 3x3 filter | `D3D12KernelFilter` |
| [`14_ProcessingMask`](14_ProcessingMask) | apply / blend / combine / invert mask | `D3D12MaskProcessor` |
| [`15_ProcessingThreshold`](15_ProcessingThreshold) | threshold / heatmap / color map | `D3D12ThresholdProcessor` |
| [`16_ProcessingPyramid`](16_ProcessingPyramid) | Downsample2x / Upsample2x | `D3D12PyramidProcessor` |
| [`17_ProcessingPyramidBlur`](17_ProcessingPyramidBlur) | Pyramid blur / region blur | `D3D12PyramidBlur` / `D3D12PyramidRegionBlur` |
| [`18_ProcessingCustomFusedShader`](18_ProcessingCustomFusedShader) | YUV→RGB→resize→独自effectを1 dispatchへ融合 | `YuvPrimitives.hlsli` / `D3D12ComputePipeline` |
| [`19_TypedCommandList`](19_TypedCommandList) | typed allocatorとcommand list生成 | `D3D12CommandAllocatorContext` / `CreateTypedCommandList<T>` |
| [`20_WebcamChromaKey`](20_WebcamChromaKey) | Webカメラのクロマキーをライブ調整 | `D3D12ChromaKeyProcessor` / Media Foundation |

## Webカメラでクロマキーを試す

リポジトリのルートで次を実行します。引数を省略すると最初のカメラを開きます。別のカメラを使う場合は実行時に `1`、`2` などの番号を渡してください。

```powershell
cmake -S . -B out/webcam -A x64 -DD3D12HELPER_BUILD_SAMPLES=ON
cmake --build out/webcam --config Release --target D3D12Sample_20_WebcamChromaKey
.\out\webcam\sample\Release\D3D12Sample_20_WebcamChromaKey.exe
```

**Open background...** から PNG、JPEG、BMP、TIFF などの背景画像を選べます。画像はカメラの解像度に合わせて伸縮し、選択前は単色のグレーを使います。実行中に別の画像へ切り替えられます。

左端のドロップダウンで、カメラの動作中に次の5方式を切り替えられます。2本のスライダーの値は方式ごとに保持されます。プレビューの背景をクリックすると、その位置の元映像からキー色を採取します。

| 表示名 | 背景判定と調整 |
|---|---|
| Hue + channel excess | 色相の許容角と、主色が他の色を上回る最小値。純緑キーの初期値は ±20°、G − max(R, B) ≥ 40（8ビット）です。 |
| Screen channel difference | 主色と他の2色の差を採取した背景と比較します。必要な強さの比率と、他の2色の重みを調整します。 |
| OBS-style CbCr distance | CbCr距離の許容半径と、周辺画素の影響を調整します。 |
| RGB polyhedron | RGB空間の背景領域の半径と前景色の保護強度を調整します。 |
| Local color unmixing | 近傍から推定した背景・前景色に対する背景の最小混合比と、色の再構成誤差の上限を調整します。 |

最後の2方式では隣のドロップダウンで前景色を3つまで選んで採取できます。初期の前景色は黒・中間灰・白です。

背景と判定した画素には指定画像の同じ位置の色をコピーし、前景には元のカメラ画素を使います。**Remove isolated dots** （初期状態はオフ）で周囲8画素と異なる孤立点を除去できます。表示は合成、元映像、二値マット（白が前景、黒が背景）から選べます。終了は Esc またはウィンドウの閉じるボタンです。

**Capture** を押すと、その時点のカメラフレームを元の解像度で保存します。保存先は起動時の作業フォルダ内の `captures/<日時>/` で、ボタンの右にフルパスを表示します。どの表示モードからでも、元画像 `original.png`、背景を上書きした画像 `composite.png`、上書き位置 `overwrite_mask.png` の3枚と、同じフレームに使用した方式・しきい値・採取色・背景画像パス・孤立点除去の設定を記録した `parameters.json` を取得できます。保存マスクでは、孤立点除去の設定を反映した最終判定で **白（255）が上書き、黒（0）が元画像を保持** です。

カメラ入力には Windows の Media Foundation を使用します。クロマキーは GPU、プレビューは処理結果を読み戻して GDI で表示します。

## 学習順の目安

- **01→02**: 初期化、GPU command、結果回収の基本。
- **03**: 描画loop、Present、Graphics PSO。
- **04**: Core共有と並列command記録。
- **05**: Buffer計算と独自Root Signature。
- **06**: 高fpsの連続Upload。
- **07～17**: 用意済みProcessing pass。
- **18**: HLSL primitiveをincludeして、アプリ側で単一dispatchへ処理を融合。
- **19**: Command Allocator所有とCommand List interface選択の分離。

APIの詳細は[`../doc`](../doc)を参照してください。Processing Layerは[`../doc/D3D12Processing.md`](../doc/D3D12Processing.md)、custom fused shaderは[`../doc/D3D12ProcessingWorkflow.md`](../doc/D3D12ProcessingWorkflow.md)、typed command listは[`../doc/GenericGpuFoundationPhase3TypedCommandList.md`](../doc/GenericGpuFoundationPhase3TypedCommandList.md)に記載しています。

---

## 必要環境

- Windows 10 / 11
- Direct3D 12対応GPU、またはWARP
- Visual Studio 2019以降
- CMake 3.20以降
- DXC利用時は`dxcompiler.dll`、必要に応じて`dxil.dll`

---

## ビルド

リポジトリrootで実行します。

```bat
cmake -S . -B out/build/default -G "Visual Studio 17 2022" -A x64 ^
  -DD3D12HELPER_BUILD_SAMPLES=ON ^
  -DD3D12HELPER_BUILD_TESTS=ON

cmake --build out/build/default --config Release --parallel
```

Visual Studio generatorでは、実行ファイルは`out/build/default/sample/<Config>/`に生成されます。

```text
out/build/default/sample/Release/D3D12Sample_01_HelloDevice.exe
out/build/default/sample/Release/D3D12Sample_02_ComputeGrayscale.exe
...
out/build/default/sample/Release/D3D12Sample_18_ProcessingCustomFusedShader.exe
out/build/default/sample/Release/D3D12Sample_19_TypedCommandList.exe
```

---

## 実行例

```bat
out\build\default\sample\Release\D3D12Sample_01_HelloDevice.exe
out\build\default\sample\Release\D3D12Sample_07_ProcessingFusedConvertResize.exe
out\build\default\sample\Release\D3D12Sample_08_ProcessingP010Rgba16.exe
out\build\default\sample\Release\D3D12Sample_18_ProcessingCustomFusedShader.exe
out\build\default\sample\Release\D3D12Sample_19_TypedCommandList.exe
```

`RESULT: OK`を出すサンプルは、GPU実行・同期・readbackまたはcommand lifecycle確認まで完了しています。

環境依存機能を必要とするサンプルは、対応FormatやUAV/SRV capabilityがない場合に処理をskipして正常終了することがあります。

---

## 自分のプロジェクトへの組み込み

CMakeを使う場合:

```cmake
set(D3D12HELPER_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
set(D3D12HELPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(path/to/D3D12Helper)
target_link_libraries(MyApp PRIVATE D3D12Helper::D3D12Helper)
```

Visual Studioへ直接追加する場合:

1. include pathに`include/`と`include/D3D12Helper/`を追加する。
2. `src/*.cpp`をcompile対象へ追加する。
3. Processingを使う場合は`shaders/D3D12Processing/`を配置する。
4. DXCを使う場合はruntime DLLをexe横またはPATH上へ配置する。
