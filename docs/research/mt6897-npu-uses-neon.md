> **Name:** the report says APU, the name of MediaTek. We call it the NPU.
>
> **Report by Gemini Neon, 2026-12-27, read only. Not a result:** no model has run on this APU yet. The state of the APU is in [npu.md](../issues/npu.md).
> The report judged the driver draft of commit `12c58cd`. Checked after it by the APU thread:
>
> - **Good:** MT6897 is in Google's list of chips for LiteRT with NeuroPilot. The compiler library in the vendor files names `BATCH_MATMUL`, `DEPTH_TO_SPACE`,
>   `LAYER_NORMALIZATION`, `GELU` and `SOFTMAX`. A name is no proof that the MDLA runs the operation.
> - **Too sure:** "guaranteed to compile" (O1). The report itself says that a table as a second input must be checked first.
> - **No source:** "100x the throughput of a CPU core" (O3), and the times under 50 ms (O1) and 50 to 150 ms (O5).
> - **Wrong proof:** the Gemma 3 1B link (C5) is a model for the Google Tensor NPU, not for MediaTek.
> - **MVPU, too strict:** the stock kernel driver compares a hash to find the stock programs. It does not refuse each unknown program, so own programs are not
>   excluded there (`mvpu_driver.c`, `get_ptn_hash`). A public compiler for them is not known, and the firmware can still refuse them.
> - **Before the next APU test:** the open question about 30 mA in sleep ([power.md](../issues/power.md)) needs two long sleeps without an APU test.

# MT6897 APU Opportunities on the Linux TB375FC Tablet

> **Epistemic labels used throughout:** **FACT** = verified directly in this checkout, live read-only hardware sysfs/proc on this tablet, public GPL kernel source, or cited external documentation. **INFERENCE** = engineering conclusion drawn from those facts. **GUESS** = unmeasured hypothesis or speculative idea awaiting hardware tests. No MT6897 APU benchmark numbers are invented; unmeasured performance and energy figures are marked **unknown**.

---

## 0. Ground Truth: This Tablet & Its APU Stack

### Hardware context that shapes every trade-off (**FACT**)
* **CPU:** 4× Cortex-A510 (up to 2.2 GHz) + 4× Cortex-A715 (up to 3.35 GHz), ARMv9 with `i8mm`, `bf16`, `sve2`, `svei8mm`, `svebf16` (`lscpu`). Sustained 6-core builds thermally throttle clocks down to ~0.5 GHz and stutter the desktop unless throttled via `cargo-gentle.sh` ([desktop.md](../issues/desktop.md#L186-L246)).
* **GPU:** Arm Mali-G615 MC6 on mainline `panthor` (265–1400 MHz; theoretical ~1.075 TFLOPS FP32 / ~2.15 TFLOPS FP16 — [nanoreview.net](https://nanoreview.net/en/soc/mediatek-dimensity-8300), [fsl-specs.com](https://fsl-specs.com/mobile-processor/mediatek-dimensity-8300-specs/)). Powers off after 50 ms idle, but while awake it drives a **2944×1840 @ 120 Hz** panel (5.2× the pixel rate of 1080p60) plus `bunt-comp` translucent blur ([screen-on-power.md](../issues/screen-on-power.md#L183-L185), [desktop.md](../issues/desktop.md#L489-L491)).
* **Memory:** **7.4 GiB total RAM** (typically only ~2–3 GiB available during daily use, backed by 3.86 GB zram `zstd` + swap) ([kernel.md](../issues/kernel.md#L397-L398)). Memory scaling (`mtk_dvfsrc.scale=2 scale_dram=6`) saves ~57 mA screen-on ([screen-on-power.md](../issues/screen-on-power.md#L121-L130)).
* **Display, Touch & Pen:** 12.7" 2944×1840 with 30–120 Hz VRR (`0380` on), 10-point touch, active pen. **Crucial quirk:** pen hover, position, tilt, and contact work, but **pressure is currently random** (fixed-pressure fallback installed) ([status.md](../status.md#L22), [desktop.md](../issues/desktop.md#L596-L667)).
* **Cameras:** Front camera works (face unlock). Rear **OV13B10** gives 30 fps frames via `libcamera` **software ISP** (drops frames), **no autofocus (`TB375FC_REAR_LENS=0`), no color tuning (`uncalibrated.yaml`), no flash**, and only **one camera open at a time** ([tb375fc-rear-camera.md](../research/tb375fc-rear-camera.md#L12-L86)).
* **Audio, Video, Sensors & Power:** 4 speakers (0 dB tuning), working mic (`UL0`/`UL1`), Bluetooth audio; hardware video **decode** (H.264/HEVC/VP9/AV1, 1 session, **never start with built-in panel off** — [status.md](../status.md#L52), [kernel.md](../issues/kernel.md#L332-L335)); ambient light (`tb375fc-als`, 1 Hz) and accelerometer (`tb375fc-accel`, 10 Hz via SCP), **no gyro/magnetometer exposed**; deep sleep is ~12–13 mA (**open 30 mA anomaly** after first GPS+APU test evening — [power.md](../issues/power.md#L18-L35)).

### APU & open-compiler status (**FACT**)
* **Open compiler check:** Still **no open-source compiler** for MediaTek MDLA 5.0 (no native backend in Apache TVM, MLIR, or IREE; MediaTek's ISA and firmware remain closed — [mediatek.com](https://genio.mediatek.com/doc/iot-aihub/ai_hub/related_resource.html), [mediatek.com](https://genio.mediatek.com/doc/iot-aihub/ai_hub/ai-workflow/neuron-sdk.html)). The practical paths for custom models are:
  1. On-device JIT/AOT compilation via stock `libneuron_adapter_mgvi.so` in the bionic chroot ([mt6897-npu.md](../research/mt6897-npu.md#L28)), or
  2. Host-side AOT compilation via MediaTek NeuroPilot 7 (`ncc-tflite`) / Google **LiteRT NeuroPilot Accelerator** (`ai-edge-litert-sdk-mediatek`), which explicitly lists MT6897 ([developers.google.com](https://developers.google.com/edge/litert/next/mediatek), [googleblog.com](https://developers.googleblog.com/mediatek-npu-and-litert-powering-the-next-generation-of-on-device-ai/)).
* **Sub-units in public GPL driver (`lmod/drivers/misc/mediatek/apusys/`):**
  * **MDLA 5.0 (2 cores, 1 firmware unit):** Fixed-function INT8/FP16 matrix/convolution engine; supports INT8/INT4 quantized weights and FP16 activations/layers under NeuroPilot 7 ([mediatek.com](https://www.mediatek.com/press-room/mediateks-new-dimensity-8300-chipset-redefines-premium-experiences-in-5g-smartphones), [github.com](https://github.com/google-ai-edge/LiteRT/issues/9250)).
  * **MVPU (1 unit, 64 PEs):** Currently **masked out** in the drafted driver ([mdw.c](../../apu/driver/mdw.c#L1424-L1426)). Public GPL source reveals `MVPU_SECURITY`: MVPU kernels are hash-checked against `mvpu_algo.img` and kernel-side buffer relocation/validation (`mvpu_driver.c`, `mvpu_sec.c`), so arbitrary hand-written MVPU code is **not** straightforward without stock kernel bundles or firmware bypass (which we won't do).
  * **EDMA (2 units):** **Not masked out** in [mdw.c](../../apu/driver/mdw.c#L1425). Public GPL `edma_driver.h` exposes hardware strided 2D/3D copy (`NORMAL`), `FILL`, **numerical quantize/scale (`NUMERICAL`)**, **hardware YUV↔RGB format conversion & plane unpack (`FORMAT`)**, and **compress/decompress** (`COMPRESS`/`DECOMPRESS`), driven on MT6897 by the RISC-V firmware (`edma_rv.c`). Exact RISC-V subcmd wire layout from userspace is **unverified**.
  * **Memory:** 6 MB VLM + 3 MB local SRAM reported by firmware ([npu.md](../issues/npu.md#L27)), plus 34-bit IOMMU space over `dma-buf` (which [mdw.c](../../apu/driver/mdw.c#L583-L619) already imports zero-copy!).

---

## 1. Conventional Uses: Where the APU Wins (and Where It Loses)

### Why the APU actually wins on *this* tablet (**INFERENCE**)
This tablet already has a fast CPU (4× Cortex-A715 with `i8mm`/`bf16`) and a beefy GPU (Mali-G615 MC6). The APU is **not** automatically better just because something is "AI." It wins in four specific regimes:
1. **Desktop & 120 Hz isolation:** Heavy CPU inference steals scheduler/thermal headroom and forces clock throttling (just like Rust builds did before `cargo-gentle.sh`). Heavy Mali GPU compute competes directly with `bunt-comp` compositing and blur on a 2944×1840@120 Hz display. The APU is an independent compute island.
2. **Sustained or continuous workloads (audio, camera, background indexing):** Fixed-function INT8 MAC arrays + 6 MB VLM SRAM keep intermediate activations on-chip instead of hammering LPDDR5X or heating the CPU cluster (**INFERENCE**; energy unmeasured).
3. **High arithmetic-intensity INT8/FP16 convolutions & dense GEMMs** (vision CNNs, batched embeddings, speech encoders, compact transformers) where static shapes avoid CPU fallback.
4. **Zero-copy pipelines with `dma-buf` + `sync_file` fences:** Frames from `libcamera`, `mt6897_vdec`, or `bunt-comp` can enter the APU without CPU copies (already drafted in [mdw.c](../../apu/driver/mdw.c#L583-L619) and [mdw.c](../../apu/driver/mdw.c#L1239-L1254)).

### Strong Conventional Uses

#### C1. Local Voice Dictation & Meeting Transcription (especially for hands-free Linux/T3 Code)
* **What the owner would see:** Press a shortcut/tile (or hold a key) and dictate cleanly into T3 Code, Helium, or notes offline, or transcribe a 1-hour recorded meeting/lecture in the background without fanless thermal throttling or desktop lag.
* **Model / computation:** **Moonshine Tiny** (~27M params, ~27 MB INT8 — [github.com](https://github.com/pierre-cheneau/finetune-moonshine-asr), [huggingface.co](https://huggingface.co/papers/2509.02523)) or **OpenAI Whisper-tiny / Whisper-base** (39M / 74M params, ~40–75 MB INT8 — [huggingface.co](https://huggingface.co/openai/whisper-tiny)); optionally gated by CPU-side **Silero VAD** (~260K–300K params, ~1–2 MB — [github.com](https://github.com/snakers4/silero-vad)).
* **Why the APU:** Whisper/Moonshine audio encoders are dense conv+attention blocks. Running batch transcription or continuous dictation on CPU heats the tablet and competes with Chromium/T3 Code; offloading the encoder (and fixed-shape decoder steps) to MDLA keeps the desktop snappy and cool (**INFERENCE**).
* **What is missing:** `/dev/apusys` + chroot daemon, compiled `.dla` encoder/decoder graphs (fixed sequence windows), Wayland text-input / `wtype` / clipboard bridge.
* **Main reason it may fail:** Autoregressive decoder KV-cache / dynamic shapes or unsupported transformer ops (LayerNorm/RoPE/GELU) without MVPU enabled could force the decoder back to CPU (though MDLA encoder + CPU decoder is still a clean hybrid win).
* **Ratings:** Value: **High** | Effort: **Medium** | Confidence: **Medium-High**

#### C2. Real-Time PipeWire Microphone Noise Suppression & Video-Call Portrait Matting
* **What the owner would see:** Crisp voice on calls/recordings in noisy cafés or rooms (keyboard clatter removed) and smooth 30 fps webcam background blur/replacement in Firefox/Chromium without spinning up the CPU or hurting 120 Hz UI rendering.
* **Model / computation:** **DeepFilterNet3** (~2.14M params, ~4–5 MB FP32 / ~2 MB INT8 — [ifeanyidike.com](https://ifeanyidike.com/blog/2026/deepfilternet-vs-rnnoise-voice-pipeline/)) for 48 kHz audio; **MODNet (MobileNetV2)** (~6.3M params, ~6–25 MB) or **MediaPipe Selfie Segmentation** (~106K params, ~224–454 KB — [qualcomm.com](https://aihub.qualcomm.com/models/mediapipe_selfie), [forasoft.com](https://www.forasoft.com/learn/ai-for-video-engineering/articles-ai/mediapipe-selfie-segmentation-webgpu-background-blur)) for front camera frames.
* **Why the APU:** Video calls already load the tablet heavily (hardware decode + WebRTC software encode + `libcamera` software ISP + browser JS + 120 Hz compositing). Offloading neural denoising/matting prevents thermal throttling during 1-hour calls, and continuous 30–50 Hz invocation amortizes the APU's 1000 ms power-down timer completely (**INFERENCE**).
* **What is missing:** PipeWire filter-chain plugin / virtual V4L2/PipeWire camera node bridging `dma-buf`s to the chroot APU daemon.
* **Main reason it may fail:** DeepFilterNet3 uses GRU/complex-STFT ops that may not compile cleanly to MDLA-only without MVPU; for tiny Selfie Segmentation (106K params), IPC overhead per frame must stay <2 ms or CPU/Mali wins.
* **Ratings:** Value: **High** | Effort: **Medium** | Confidence: **Medium-High** (high for matting, medium for DeepFilterNet3 ops)

#### C3. Offline Semantic Indexing of Local Notes, PDFs, Code & Photos (Batch Embedding Engine)
* **What the owner would see:** Instant local semantic search across `~/Projects`, PDFs, Markdown notes, and photo albums (triggered from `⌘+Space` Fuzzel or Files) that indexes thousands of chunks/photos silently on battery without warming up the tablet.
* **Model / computation:** **all-MiniLM-L6-v2** (~22.7M params, ~23 MB INT8 — [inferencebench.io](https://inferencebench.io/models/sentence-transformers/all-minilm-l6-v2/)) or **bge-small-en-v1.5** (~33.4M params, ~34 MB INT8 — [bge-model.com](https://bge-model.com/bge/bge_v1_v1.5.html)) for text; **Apple MobileCLIP-S0** (53.8M total: 11.4M image + 42.4M text — [huggingface.co](https://huggingface.co/apple/MobileCLIP-S0)) for photos/screenshots.
* **Why the APU:** Large batches of fixed-length token/image windows are the *sweet spot* of MDLA 5.0: zero interactive latency constraint, huge arithmetic intensity, zero CPU stutter for foreground apps, and batching amortizes wake/sleep power (**INFERENCE**).
* **What is missing:** Background indexer daemon (inotify + SQLite/vec store), compiled fixed-batch `.dla` models, Fuzzel/CLI frontend.
* **Main reason it may fail:** Transformer attention/LayerNorm ops may require MVPU or suffer INT8 embedding quality degradation (cosine drift) without careful INT16/FP16 mixed-precision calibration.
* **Ratings:** Value: **High** | Effort: **Medium** | Confidence: **Medium-High**

#### C4. Offline Document & Screenshot OCR Pipeline (PDFs, Scans, Clipboard Grab)
* **What the owner would see:** Drag a box on screen (or point at a scanned PDF/book page) and immediately copy selectable text—working offline, multi-language, and fast even on 200-page scanned PDFs.
* **Model / computation:** **PaddleOCR PP-OCRv4 mobile** (`PP-OCRv4_mobile_det` ~4.7 MB + `en_PP-OCRv4_mobile_rec` ~6.8 MB / general ~11 MB — [github.com](https://github.com/PaddlePaddle/PaddleOCR/blob/main/docs/version2.x/ppocr/model_list.en.md), [huggingface.co](https://huggingface.co/PaddlePaddle/en_PP-OCRv4_mobile_rec)).
* **Why the APU:** Pure/mostly CNN backbones (PPLCNetV3/MobileNetV3) map cleanly onto MDLA 5.0 INT8, and batch-OCR of multi-page PDFs is compute-heavy on CPU.
* **What is missing:** `.dla` compilation (fixed input buckets for detector/recognizer), screenshot/PDF tile wrapper, clipboard integration.
* **Main reason it may fail:** Variable-width text line crops in the recognition stage require padding to a few fixed bucket widths, and CTC/sequence heads may fall back to CPU (minor impact if the conv backbone runs on MDLA).
* **Ratings:** Value: **High** | Effort: **Low-Medium** | Confidence: **High**

#### C5. Compact On-Device SLM for Offline Quick-Assist / Commit Summaries / Shell Help
* **What the owner would see:** Instant offline text cleanup, log summarization, translation, or `⌘+Space` shell-command lookup on a plane/train with no network, using <1 GB RAM.
* **Model / computation:** **Gemma 3 1B** (~1B params, <1 GB in INT4 `w4a16_int8kv` via LiteRT-LM — [googleblog.com](https://developers.googleblog.com/mediatek-npu-and-litert-powering-the-next-generation-of-on-device-ai/), [huggingface.co](https://huggingface.co/litert-community/Gemma3-1B-IT-Tensor-NPU)) or **Qwen2.5-1.5B INT4** (~0.9–1.0 GB RAM).
* **Why the APU:** Prompt prefill (compute-bound MatMul) is much faster and cooler on APU than CPU; MediaTek explicitly tuned APU 780 / NeuroPilot 7 + LiteRT for quantized SLMs ([mediatek.com](https://www.mediatek.com/tek-talk-blogs/mediatek-dimensity-9300-and-8300-now-optimized-for-google-gemini-nano), [google.com](https://developers.google.com/edge/litert/next/mediatek)).
* **What is missing:** LiteRT-LM / NeuroPilot 7 LLM runtime inside the bionic chroot, likely MVPU enablement for transformer ops, and verification of memory coexistence with browsers/T3 Code.
* **Main reason it may fail:** **Token decode is DRAM-bandwidth bound**, not compute bound—so with `mtk_dvfsrc.scale` active and 7.4 GiB total RAM, `llama.cpp` on 4× Cortex-A715 `i8mm` may already achieve comfortable tok/s for a 1B model with far less runtime complexity, while LiteRT's MT6897 LLM path may require NeuroPilot 8/Android ABI bits not present in the stock vendor libraries.
* **Ratings:** Value: **Medium** | Effort: **High** | Confidence: **Low-Medium**

---

### Popular Ideas That Are a **POOR Fit** on This Tablet

| Popular Idea | Why it's a poor fit on *this* TB375FC |
|---|---|
| **7B–10B Local LLMs** (despite MediaTek's "up to 10B" marketing) | **FACT:** Total RAM is **7.4 GiB**, with only ~2–3 GiB free alongside Firefox/Helium/T3 Code/Wayland. A 7B INT4 model needs ~4.5–5.5 GB + KV cache, triggering heavy zram/swap thrashing. |
| **On-Device Stable Diffusion / Image Generation** | **INFERENCE:** 1.5–3 GB RAM pressure, tens of seconds of sustained high power/heat on a fanless slab, complex multi-stage U-Net+VAE+CLIP graphs needing MVPU/FP16—low daily value vs a remote host. |
| **Replacing Face Unlock (`face-engine`) on the APU** | **FACT/INFERENCE:** Face unlock already works and runs briefly for ~1 s at unlock using tiny models (e.g., YuNet ~76K params / MobileFaceNet ~1M params — [kornia.org](https://www.kornia.org/playground/models/face-detection-yunet/), [qualcomm.com](https://aihub.qualcomm.com/models/mobile_facenet)). Porting `pam_buntos_face.so` to talk to a root bionic chroot adds attack surface and latency for ~zero battery savings. |
| **Tiny Ultra-Low-Rate Models Alone (e.g., Silero VAD or OpenWakeWord at 1 Hz)** | **INFERENCE:** Silero VAD is ~260K params ([cekura.ai](https://www.cekura.ai/blogs/what-is-silero-vad)); OpenWakeWord classifiers are ~1.5–2 MB ([github.com](https://github.com/dscripka/openWakeWord/blob/main/docs/models/timers.md)). Waking the APU triggers a **1000 ms firmware auto-off timer** ([npu.md](../issues/npu.md#L23))—calling the APU once per second keeps it powered 100% of the time, burning far *more* power than 1% of a Cortex-A510 core. |
| **"Always-On While Asleep" Voice Wake / Background Watcher** | **FACT:** Deep sleep (`s2idle`) turns off INFRA, VCORE, 26 MHz, and radios to achieve ~12 mA ([power.md](../issues/power.md#L6-L17)), and `sleep_event()` refuses suspend while the APU has power ([fw.c](../../apu/driver/fw.c#L611-L621)). The APU cannot run during deep sleep. |
| **General FP32 / Irregular-Control-Flow Scientific Code** | **FACT/INFERENCE:** MDLA 5.0 is fixed-function INT8/FP16; FP32 ops or branchy graphs fall back to CPU or fail `.dla` compilation ([proventusnova.com](https://proventusnova.com/blog/mediatek-genio-inference-offline-neuropilot)). Mali-G615 Vulkan compute (1 TFLOPS FP32) is far better for arbitrary FP32 shaders. |

---

## 2. Off-the-Wall & TB375FC-Specific Uses (10 Distinct Ideas)

### Group A — Non-AI Computation on Tensor & DMA Silicon

#### O1. Exact Brute-Force INT8 Vector Search Engine ("GEMM-as-a-Database") *(Non-AI)*
* **What the owner would see:** Instant (<50 ms, **GUESS**) exact semantic search across 250,000+ code chunks, manpages, docs, browser bookmarks, and photo embeddings from `⌘+Space` Fuzzel—with **zero** HNSW graph RAM overhead and zero index-rebuild pauses when files change.
* **Model / computation:** **Pure non-AI matrix-vector / matrix-matrix multiply:** compile a trivial 1-layer TFLite graph `Y = X @ W^T` (or `Conv2D 1×1`) in INT8/FP16 where the database of $N \times 384$ normalized INT8 vectors (e.g., 250k × 384 = **96 MB**—fits easily in RAM!) is passed as a dynamic input `dma-buf` tensor (not baked weights!), returning top scores to CPU `argpartition`. (Related non-AI GEMM/NPU literature: [arxiv.org](https://arxiv.org/html/2410.22595v1)).
* **Why the APU:** Exact brute-force scan is 100% dense INT8 GEMM. Unlike HNSW (which bloats RAM 3–5× on a 7.4 GiB tablet and scatters cache misses), a flat INT8 `dma-buf` table streams linearly through MDLA 5.0's systolic MAC arrays. Warm start is 0.6 ms—fast enough for search-as-you-type!
* **What is missing:** A 1-op `MatMul` `.dla` accepting *two* runtime input buffers (must check Neuron supports non-constant weights in `BatchMatMul` / `FullyConnected`), plus a thin SQLite/Fuzzel query client.
* **Main reason it may fail:** Single-query `1 × D` × `D × N` has arithmetic intensity ~1 op/byte (DRAM-bandwidth bound, not compute bound), so Cortex-A715 `i8mm` NEON may match MDLA unless searching batches of queries or multi-vector (ColBERT-style) matrices.
* **Ratings:** Value: **High** | Effort: **Low** | Confidence: **High** (guaranteed to compile; speed vs CPU is the key experiment)

#### O2. Interactive 12.7" Pen-Driven 2D PDE / Fluid / Acoustic Stencil Sandbox *(Non-AI)*
* **What the owner would see:** A real-time scientific/creative playground tailored to the 12.7" 120 Hz pen screen: draw walls, heat sources, acoustic chambers, or chemical reagents with the stylus and watch a high-res 2D wave equation, Gray-Scott reaction-diffusion, or Navier-Stokes fluid solver evolve smoothly at 60–120 steps/sec while the tablet stays cool.
* **Model / computation:** **Pure non-AI finite-difference stencil solver** expressed as a loop of fixed-weight depthwise/standard `Conv2D` (3×3 or 5×5 Laplacian/advection kernels) + elementwise `Add`/`Mul`/`Clip` in FP16 (unrolled $K=8\text{–}32$ solver iterations per APU submission to keep ping-pong tiles inside the **6 MB VLM SRAM**!). (Analogous to systolic-array stencil/PDE acceleration in [arxiv.org](https://arxiv.org/abs/2605.24016), [arxiv.org](https://arxiv.org/html/2611.12944v1)).
* **Why the APU:** Unrolling 16–32 stencil steps in one compiled `.dla` graph lets MDLA's layer-fusion engine hold intermediate grid tiles inside the 6 MB on-chip VLM rather than round-tripping to DRAM every step—leaving the Mali GPU 100% free to render colormaps/overlays at 120 Hz.
* **What is missing:** TFLite graph generator for unrolled stencil steps, `dma-buf` sharing directly from APU output into a Mali OpenGL/Vulkan texture (`EGL_EXT_image_dma_buf_import`), simple Wayland stylus canvas app.
* **Main reason it may fail:** FP16 dynamic range/precision limits (especially for stiff PDEs or pressure-Poisson convergence), or Mali-G615 FP16 compute shaders may already be fast enough at moderate grid sizes (512×512) with less effort.
* **Ratings:** Value: **Medium** (niche/creative/demo) | Effort: **Low-Medium** | Confidence: **High**

#### O3. Hardware-Accelerated `libcamera` Front-End & Learned ISP for the Rear OV13B10 *(EDMA + Tiny CNN)*
* **What the owner would see:** The rear 13 MP OV13B10 camera stops dropping frames at 30 fps and produces clean, denoised, color-balanced photos/video—directly fixing the current `libcamera` software-ISP bottleneck (`uncalibrated.yaml`, dropped frames) ([tb375fc-rear-camera.md](../research/tb375fc-rear-camera.md#L12-L86)).
* **Model / computation:** Two-part path:
  1. **EDMA (`EDMA_PROC_FORMAT` / `NUMERICAL`, non-AI):** Offload 10-bit packed Bayer unpacking, strided plane tiling, and YUV↔RGB conversion using the two EDMA engines exposed in `edma_driver.h` (if accessible from userspace/Neuron).
  2. **MDLA Learned ISP:** **MicroISP / LiteISP**-class 4-channel RGGB-to-RGB demosaic + denoise + color-matrix CNN (5K–50K params, **10–50 KB INT8** — [arxiv.org](https://arxiv.org/html/2303.04336v2), plus standard ISP literature) operating directly on zero-copy V4L2/libcamera `dma-buf`s.
* **Why the APU:** **Unique to Linux on TB375FC!** Because MediaTek's proprietary hardware ISP (`camsys`/`imgsys`) has no open Linux driver, `libcamera` currently burns CPU cores doing software debayering and still drops frames at 30 fps. MDLA 5.0 is literally sitting next to the camera IOMMU with zero-copy `dma-buf` import and 100× the pixel-convolution throughput of a CPU core (**INFERENCE**).
* **What is missing:** Verification of V4L2/`libcamera` `dma-buf` sg-table alignment with `apu_map()`, a `libcamera` software-ISP backend (or PipeWire filter) delegating to the APU daemon, and a pre-trained RGGB→RGB `.dla` calibrated for OV13B10.
* **Main reason it may fail:** 10-bit RAW Bayer bit-unpacking isn't a standard TFLite op (so either EDMA `unpack_shift`/`bit_num` or a tiny NEON unpack step is needed before MDLA), and INT8 quantization can introduce subtle color banding/posterization in smooth skies unless FP16 or 16-bit activations (INT16×INT8) are used.
* **Ratings:** Value: **High** | Effort: **High** | Confidence: **Medium**

#### O4. Zero-CPU 4-Speaker Room-Correction / Binaural HRTF Convolution & Spectrogram DSP *(Non-AI)*
* **What the owner would see:** Richer, room-corrected sound from the tablet's 4 built-in speakers (or binaural crossfeed/reverb for headphones) plus a silky 120 Hz real-time audio spectrum analyzer—with ~0% CPU overhead during music playback (even with a dark screen!).
* **Model / computation:** **Pure non-AI signal processing:** express long multi-channel FIR filters (e.g., 4 channels × 4096-tap room/HRTF impulse responses) as fixed-weight `Conv1D` or partitioned block-FFT/DFT via fixed **FP16 MatMul** (`W_dft @ frame` — see systolic-array DFT/FFT via MatMul in [arxiv.org](https://arxiv.org/html/2502.09785v1)).
* **Why the APU:** Runs cleanly in PipeWire audio blocks (e.g., 1024–2048 samples = 21–42 ms chunks, way above the 0.6 ms wake time) with constant low-latency deterministic execution; showcases tensor silicon doing classical DSP.
* **What is missing:** PipeWire filter module bridging PCM blocks to the APU daemon, FP16 support verification in Neuron for audio precision (INT8 has only ~48 dB dynamic range—too noisy for hi-fi audio!).
* **Main reason it may fail:** **Energy & precision trap:** FP16 gives ~60–70 dB SNR (borderline for hi-fi; FP32 NEON FFT convolution on one Cortex-A510 core already takes <1% CPU and avoids waking the APU rail continuously every 21 ms!). Better as a high-channel-count / spectrogram / multi-IR stress test than a battery saver.
* **Ratings:** Value: **Low-Medium** | Effort: **Low-Medium** | Confidence: **Medium**

---

### Group B — Exploiting This Tablet's Exact Form Factor, Compositor & Quirks

#### O5. Broken-Pressure Stylus Rescue: Synthetic Calligraphy Pressure + Ink-to-LaTeX Co-Processor
* **What the owner would see:** Two tightly paired superpowers for the 12.7" stylus:
  1. **While writing:** Since real pen pressure is currently hardware-broken/random on this tablet ([desktop.md](../issues/desktop.md#L596-L667)), a tiny neural model infers smooth, expressive **synthetic pressure** from the signals that *do* work (`x, y, velocity, acceleration, tilt_x, tilt_y, hover-to-contact delta`) and predicts 1–2 frames ahead to hide 120 Hz latency!
  2. **On pen lift / lasso:** Handwritten equations, diagrams, or margin notes turn straight into LaTeX/Markdown/SVG on the clipboard.
* **Model / computation:**
  * *Synthetic pressure / stroke predictor:* tiny custom 1D-TCN (~20K–100K params, <100 KB INT8) trained on public stylus datasets (or recorded with a working tablet) — **GUESS** on achievable realism, **FACT** that position/tilt/contact work at 120 Hz.
  * *Handwriting & Math OCR:* **TrOCR-small** (~61.3M params: 23M encoder + 38.3M decoder — [qualcomm.com](https://aihub.qualcomm.com/mobile/models/trocr)) and **UniMERNet-tiny** (~441 MB FP32 / ~110 MB INT8 — [github.com](https://github.com/opendatalab/unimernet)) for equations.
* **Why the APU:** The tiny TCN alone is actually *better* on CPU (120 Hz tiny inference shouldn't pin the APU rail on), **but** the heavy vision-transformer encoder of TrOCR / UniMERNet on pen-lift bursts is a classic MDLA workload (fast 50–150 ms burst on wake, then auto-powers off after 1 s!). Combining both inside a `bunt-comp` / note-app stylus helper directly solves an actual open pain point on *this* tablet.
* **What is missing:** `bunt-comp` / `libinput` hook or note-app plugin, compiled TrOCR/UniMERNet `.dla`, and a trained stroke-pressure TCN (if keeping the pressure part).
* **Main reason it may fail:** Autoregressive decoders in TrOCR/UniMERNet may need MVPU or CPU fallback; synthetic pressure can never truly replace pressing harder while stationary (it's velocity/tilt-based artistry, not force sensing).
* **Ratings:** Value: **High** (for math/note-taking) | Effort: **Medium-High** | Confidence: **Medium**

#### O6. Fixed-Focus Rear Camera Computational Document & Whiteboard Deblur Scanner
* **What the owner would see:** Point the tablet at a whiteboard, book page, or receipt—even when the fixed-focus rear OV13B10 (`TB375FC_REAR_LENS=0`, sharp at only one distance — [tb375fc-rear-camera.md](../research/tb375fc-rear-camera.md#L81-L82)) captures it slightly soft—and get a crisp, deblurred, perspective-corrected, searchable PDF/Markdown page in under a second.
* **Model / computation:** **NAFNet** lightweight restoration variant (~1–5 MB INT8 — [arxiv.org](https://arxiv.org/html/2506.19845v1), [quadric.ai](https://app.quadric.ai/docs/26.12/model-demos/nafnet-deblurring)) for defocus deblur + **DocLayout-YOLO-nano** (~10–15 MB — [github.com](https://github.com/opendatalab/DocLayout-YOLO)) for page/table/figure boxes + **PP-OCRv4 mobile** (~11.5 MB). Optional bonus: **Depth Anything V2 Small** (24.8M params, ~25 MB INT8 — [github.com](https://github.com/DepthAnything/Depth-Anything-V2)) to flatten curved open book pages!
* **Why the APU:** High-resolution image restoration (NAFNet on 1024×1024 tiles) and dense layout/depth models are brutally slow on CPU (many seconds per page) and starve the display on Mali, whereas MDLA chews through tiled Conv2D bursts and immediately powers back off 1 s later.
* **What is missing:** Capture UI (or CLI), tiled NAFNet + DocLayout-YOLO `.dla` compilation, calibration check for NAFNet's `SimpleGate` elementwise multiply under INT8.
* **Main reason it may fail:** Severe optical defocus destroys high spatial frequencies that no lightweight deblurring net can honestly recover without hallucinating characters; also fixing `TB375FC_REAR_LENS` autofocus in `libcamera` would eventually make the deblur stage less necessary (though layout+dewarp+OCR remains huge value!).
* **Ratings:** Value: **High** | Effort: **Medium** | Confidence: **Medium-High**

#### O7. Zero-Copy 2944×1840 Video & Remote-Desktop Super-Resolution Pipeline
* **What the owner would see:** Stream 720p/1080p YouTube/anime/remote-desktop (Tailscale/Moonlight/VNC) over Wi-Fi and display razor-sharp upscaled frames on the **2944×1840** screen—potentially using *less* total battery than decoding and downloading 4K streams, or rescuing crisp text in low-bitrate screen shares.
* **Model / computation:** **QuickSRNetSmall** (~33.3K params, **~42 KB INT8** — [huggingface.co](https://huggingface.co/qualcomm/QuickSRNetSmall), [arm.com](https://developer.arm.com/ai/models/hugging-face/Arm/qai-quicksrnetsmall-int8-ethos-u-executorch-alif-dk-e8/quicksrnetsmall-int8-pte)) or **QuickSRNetMedium** (~61K params, **~74 KB INT8** — [qualcomm.com](https://aihub.qualcomm.com/models/quicksrnetmedium)) or **ESPCN** (<100 KB INT8).
* **Why the APU:** QuickSRNet is **pure Conv2D + ReLU1 + DepthToSpace (pixel-shuffle)** specifically designed for W8A8 mobile NPUs! Because `mt6897_vdec` outputs `dma-buf` frames and [mdw.c](../../apu/driver/mdw.c#L1239-L1254) already supports `sync_file` input/output fences, frames can go `VDEC → (zero-copy dma-buf + fence) → MDLA 2× SR → (fence) → Panthor / bunt-comp` with zero CPU pixel touches!
* **What is missing:** Integration into `mpv`/GStreamer/VA-API or `bunt-comp` surface pipeline; verifying `DepthToSpace` op support on MDLA 5.0; strict panel-on guard (never start VDEC with screen off!).
* **Main reason it may fail:** **Power math & bandwidth:** Running MDLA at 30–60 fps on 1080p→2160p RGB frames moves huge memory bandwidth (could cancel out `mtk_dvfsrc` savings and cost more mA than simply letting `mt6897_vdec` decode native 1440p/4K, since 4K hardware decode only takes 1–2 ms CPU/frame — [kernel.md](../issues/kernel.md#L276-L281)). Needs an A/B `measure-power.sh` test to see if it saves energy or is purely a quality upgrade for low-bitrate video/remote-desktop.
* **Ratings:** Value: **Medium** | Effort: **Medium-High** | Confidence: **Medium-High** (for working); **Low-Medium** (for net battery savings)

#### O8. Touchless 12.7" Stand Mode: Air-Gesture & Attention-Aware `bunt-comp` Extension
* **What the owner would see:** When the keyboard cover is detached or folded back (`SW_TABLET_MODE` already tracked by `bunt-comp` — [tb375fc-rotation.md](../research/tb375fc-rotation.md#L21)) and the tablet sits on a kitchen counter, music stand, or desk:
  * Wave left/right to turn a PDF/recipe/sheet-music page; raise a palm to pause/play MPRIS media without touching the glass with messy hands.
  * Attention-aware power saver: notice when nobody has looked at the screen for 20 s and gently dim backlight (saving **143–670 mA**! — [screen-on-power.md](../issues/screen-on-power.md#L48-L68)) and lock VRR to 30 Hz, waking immediately when the owner looks back.
* **Model / computation:** **MediaPipe Hand Landmarker** (~3.77M params total, ~7.5–7.8 MB FP16 — [qualcomm.com](https://aihub.qualcomm.com/models/mediapipe_hand), [huggingface.co](https://huggingface.co/litert-community/MediaPipe-HandLandmarker-Full)) or **MoveNet Lightning** (~2.8–2.9 MB INT8 — [huggingface.co](https://huggingface.co/nxp/movenet-imx)) sampled at 3–5 Hz (strictly opt-in via a Control Center toggle + visible camera LED/indicator!).
* **Why the APU:** Only *this* project owns both the tablet's custom compositor (`bunt-comp`) and its auto-brightness/VRR stack. Offloading 5 Hz palm/pose tracking keeps CPU/GPU idle; **caveat:** the front camera + `libcamera` software ISP itself draws real power, so this only saves net power when opt-in for stand mode (or when dimming saves >150 mA backlight!).
* **What is missing:** Opt-in Control Center tile, low-fps front-camera pipeline (must yield gracefully to apps/face-unlock since only one camera client can stream), D-Bus gesture/MPRIS hook into `bunt-comp`.
* **Main reason it may fail:** Front camera + `libcamera` soft-ISP + APU 1000 ms keep-awake timer might burn 100–250 mA continuously (**GUESS**), defeating the attention-dimming energy gain unless sampled in burst windows (e.g., check 1 frame every 10 s for presence, 5 Hz only in explicit "Stand Gesture Mode").
* **Ratings:** Value: **Medium** | Effort: **Medium** | Confidence: **Medium**

#### O9. Headphone Safety Alert & Polyphonic Instrument-to-MIDI Practice Slate
* **What the owner would see:** Two audio-centric tablet modes using the working built-in mics (`UL0`/`UL1`) while awake:
  1. **Headphone transparency alert:** Wearing Bluetooth headphones while coding, get a subtle BuntOS notification toast when the tablet hears a doorbell, smoke alarm, kettle whistle, knocking, or someone calling your name.
  2. **Musician's 12.7" slate:** Set the tablet on a piano/desk as a sheet-music display; play guitar/piano/voice and capture instant offline polyphonic MIDI notes / chord charts directly alongside the score.
* **Model / computation:** **YAMNet** (~3.73M params, **~4.0 MB INT8** MobileNetV1, 521 AudioSet sound classes — [huggingface.co](https://huggingface.co/chayuto/yamnet-mel-int8-tflm)) and **Spotify Basic Pitch** (<17K params, **<1 MB** — [spotify.com](https://basicpitch.spotify.com/about), [dev.to](https://dev.to/linmingren/i-built-an-audio-to-midi-converter-that-runs-on-your-laptop-using-spotifys-ai-1cka)).
* **Why the APU:** YAMNet is a textbook MobileNetV1 depthwise-separable Conv2D network over mel-spectrogram patches—near-100% MDLA-native! Batching 3–5 seconds of audio per wake avoids keeping the APU pinned on (letting the 1000 ms auto-off timer shut the APU down for ~75% of the duty cycle — **INFERENCE**). *(Honest note: Basic Pitch at <17K params is tiny enough that CPU easily runs it too; APU shines if chaining Basic Pitch + source separation or YAMNet continuous monitoring.)*
* **What is missing:** PipeWire capture ringbuffer + mel-spectrogram frontend, compiled YAMNet `.dla`, desktop notification / MIDI export helper.
* **Main reason it may fail:** Ambient mic noise / speaker echo causing false-positive alerts (fixable with PipeWire echo-cancel/AEC reference), or the 1000 ms APU power-off tail making 1 Hz polling less power-efficient than running YAMNet on Cortex-A510 unless batched to 3–5 s intervals.
* **Ratings:** Value: **Medium** | Effort: **Low-Medium** | Confidence: **High** (YAMNet is one of the easiest MobileNetV1 `.dla` targets on earth)

#### O10. Zero-Cloud, Compositor-Triggered Visual Screen Recall ("Private Local Memory")
* **What the owner would see:** Forgot a terminal error, chart, or web page you saw in Helium/T3 Code two days ago? Hit `⌘+Space`, type *"that DMA timeout table"* or *"green graph from yesterday"*, and jump to the timestamped local snapshot—100% offline, encrypted/user-private, and zero stutter during 120 Hz scrolling.
* **Model / computation:** **PP-OCRv4 mobile** (~11.5 MB) + **MobileCLIP-S0 image encoder** (11.4M params, ~12 MB INT8 — [huggingface.co](https://huggingface.co/apple/MobileCLIP-S0)) + **Idea O1** (exact INT8 MatMul search).
* **Why the APU:** Because we control **`bunt-comp`**, we don't need dumb 1 fps screenshot polling! `bunt-comp` already knows exact window-focus changes and screen damage (e.g., idle desktop only drew 4 changes in 12 s — [frames.md](../issues/frames.md#L56)). Capture only on meaningful settled content changes (with a per-app privacy denylist for password managers/incognito/lockscreen!), batch 10–20 frames every few minutes, and run OCR + CLIP embeddings in one cool APU burst.
* **What is missing:** Opt-in `bunt-comp` / `wlr-screencopy` damage-triggered sampler with strict privacy denylist, chroot APU worker, SQLite FTS5 + INT8 vector store, viewer UI.
* **Main reason it may fail:** Privacy/storage discomfort (owner must want opt-in screen history and trust disk security—remember `/home` is currently unencrypted and the bootloader is unlocked! — [fingerprint.md](../issues/fingerprint.md#L64-L66)), plus occasional RAM spikes if models stay resident.
* **Ratings:** Value: **High** (if desired by owner) | Effort: **Medium-High** | Confidence: **High** (technically)

---

### Special Note on MVPU (`UNIT_MVPU = 6`) (**FACT + INFERENCE**)
* **What MVPU actually unlocks:** The 64-PE vector processor (`MVPU_PE_NUM = 64` in `mvpu_cmd_data.h`) is MediaTek's complement to MDLA 5.0 for **non-matrix / elementwise / geometric / vision-DSP ops** that MDLA cannot express efficiently: dense optical flow, image warping (`GridSample`), bilateral/guided filtering, non-standard transformer activations/norms (`LayerNorm`, `RMSNorm`, `GELU`, `Softmax`, `ScatterND`, `ResizeBilinear`), and custom `MTKEXT_*` operators ([context7.com](https://context7.com/mediatek-neuropilot/tflite-neuron-delegate)).
* **The hard catch (FACT from `mvpu_driver.c` / `mvpu_sec.c`):** On MT6897, MVPU is guarded by kernel-side security checks that verify kernel hashes against stock `mvpu_algo.img` and patch buffer relocations per-command. So **MVPU is NOT an open DSP for arbitrary custom C/vector kernels**—its realistic value on Linux is **unlocking full NeuroPilot operator coverage** (so transformers like Whisper/Moonshine/MiniLM/Gemma and models with Resize/Softmax don't fail or fall back to CPU!).

---

## 3. Top 4 Ideas to Try First (Once a Stock `.dla` Works)

Pick experiments that **progressively de-risk the stack** (custom compile → zero-copy `dma-buf` → sustained power vs CPU → daily utility):

| Priority | Idea | Why try it first | Smallest Kill-or-Confirm Experiment (½–2 days each) |
|---|---|---|---|
| **1** | **O1: Exact INT8 Vector Search via 1-Op MatMul (Non-AI)** | Simplest possible custom TFLite graph (1 op, zero MVPU risk). Immediately proves custom model compilation + dynamic input buffers + raw MDLA throughput + energy vs Cortex-A715 `i8mm`. | Build a 1-op INT8 `BatchMatMul` / `FullyConnected` TFLite model (16×384 query × 384×100,000 database ≈ 38 MB). Compile via `libneuron_adapter_mgvi.so` (or `ncc-tflite`). Compare latency + `measure-power.sh ab` mA + `mtk_dvfsrc` DRAM level against `numpy`/OpenBLAS/NEON on CPU. **Kill if:** dynamic RHS fails to compile, or APU is slower/hungrier than CPU `i8mm`. |
| **2** | **C4 / O6-lite: On-Demand OCR (`PP-OCRv4_mobile_det` + `rec`)** | Pure CNN backbones (highest probability of running on MDLA 5.0 *without* MVPU) and immediate daily Linux value (screenshot/PDF/rear-camera text grab). | Compile `PP-OCRv4_mobile_det` (640×640 INT8) and `en_PP-OCRv4_mobile_rec` (48×320 INT8) to `.dla`. Run on 10 real OV13B10 captures + 10 `bunt-comp` screenshots; check character accuracy vs ONNX Runtime CPU and measure end-to-end latency (including 0.6 ms wake + IPC) + battery mA. **Kill if:** INT8 drops OCR accuracy badly or unsupported resize/reshape ops block compilation without MVPU. |
| **3** | **O7 / O3-lite: Zero-Copy `dma-buf` Pipeline (`QuickSRNetSmall`, 42 KB INT8)** | Tiny pure-Conv2D model (42 KB!) that directly stress-tests the **most valuable architectural feature** of this tablet: zero-copy `dma-buf` + `sync_file` fence chaining from `libcamera` or `mt6897_vdec` into `/dev/apusys` across the chroot boundary. | Feed 100 real 720p `dma-buf` frames from `/dev/dma_heap/system` (or `libcamera` OV13B10) into `QuickSRNetSmall` via `SCM_RIGHTS` fd passing into the chroot daemon, chaining output `sync_file` fence. Measure fps, zero-copy verification (no IOMMU faults, no memcpy), and A/B `measure-power.sh` mA vs Mali GL/CPU. **Kill if:** `dma-buf` import fails alignment/cache checks, or per-frame overhead + power exceeds Mali-G615. |
| **4** | **C1: Local Speech Dictation (`Moonshine Tiny` 27M or `Whisper-tiny` 39M encoder)** | Highest day-to-day ergonomic win on a Linux tablet (hands-free dictation into T3 Code & browser without OSK) and first real test of **transformer ops** on MDLA 5.0 without MVPU. | Export only the fixed-window audio **encoder** of Moonshine-tiny or Whisper-tiny (INT8/FP16) and attempt Neuron compilation. If it compiles, run 5 minutes of audio and compare RTF, accuracy, SoC temperature, and `measure-power.sh ab` mA vs `whisper.cpp` on CPU. **Kill (for now) if:** LayerNorm/GELU/Attention requires MVPU first—which immediately tells you whether MVPU bring-up is worth prioritizing! |

*(Bonus weekend proof-of-concept once #1 works: **O9 YAMNet** (4 MB INT8 MobileNetV1) or **O2 2D Gray-Scott Stencil** (unrolled 16× `Conv2D` FP16)—both are tiny, visually/audibly dramatic, and need no MVPU.)*

---

## 4. What Must Be Measured or Decided NOW in the Driver & Runtime Path

Reading [fw.c](../../apu/driver/fw.c) and [mdw.c](../../apu/driver/mdw.c) reveals concrete design forks that are cheap to get right **now** and painful to retrofit later:

### 1. Measure Real Power, Idle Tail, DVFSRC Coupling, and Deep Sleep (Before Building Daemons)
* **Measure APU active vs idle-tail power (`measure-power.sh ab`):** We know warm start is ~0.6 ms and firmware auto-powers off after **1000 ms** ([npu.md](../issues/npu.md#L23)), triggered by `nudge_fn()` 50 ms after work finishes ([fw.c](../../apu/driver/fw.c#L325-L355)). Measure:
  1. Active mA during a 10 s MDLA loop vs idle-while-waiting-1000ms mA.
  2. Does a real `MSG_MIDWARE` command start the firmware's 1000 ms timer itself (so `nudge_fn()` is only a safety net)?
  3. Does `power_dtime` in `rv_cmd` ([mdw.c](../../apu/driver/mdw.c#L973)) let us tune that 1000 ms idle tail down (e.g., 100–200 ms) for 1–5 Hz workloads?
  4. **DVFSRC interaction:** When the APU runs, does the firmware raise DRAM/VCORE level (`mtk_dvfsrc.scale` floor 6 → 8), and does it **cleanly release** that vote after APU power-off? (If it sticks at level 8, that silently costs +57 mA screen-on!).
  5. **Close the open 30 mA deep-sleep anomaly** ([power.md](../issues/power.md#L18-L35)) with an isolated APU-only before/after sleep check so we know with certainty that APU power-cycling leaks 0 mA in `s2idle`.

### 2. Preserve & Harden Zero-Copy `dma-buf` + `sync_file` Fences Across the Chroot Boundary
* **Good news in [mdw.c](../../apu/driver/mdw.c):** `mem_map()` already imports arbitrary external `dma-buf` fds (`dma_buf_get`) and `cmd_run()` already accepts an input `sync_file` fence and returns an output `sync_file` fence! **Do not lose this in the Linux↔chroot bridge.**
* **Decide NOW for the chroot daemon protocol:** Use a Unix domain socket with **`SCM_RIGHTS` fd passing** for input/output `dma-buf`s and `sync_file` fences—never serialize megabyte tensors/frames over TCP or copied socket streams. This single decision keeps Ideas **C2, O1, O2, O3, O7, and O10** alive.
* **Fix/verify 3 specific items in the drafted driver:**
  * `MDW_MEM_IOCTL_FLUSH` and `MDW_MEM_IOCTL_INVALIDATE` currently return `-EINVAL` in [mdw_ioctl()](../../apu/driver/mdw.c#L1349-L1360) (only `ALLOC`, `MAP`, `UNMAP` are wired). Check whether `libapu_mdw.so` uses those ioctls or `DMA_BUF_IOCTL_SYNC` on the buffer fd (which `exp_ops` *does* implement), and wire them if needed so cached buffers don't silently fail or go stale.
  * `apu_map()` ([fw.c](../../apu/driver/fw.c#L570)) rejects any sg-entry with `sg_dma_address(sg) >> 35` or non-page-aligned offset/len. Test importing real `dma-buf`s from **`panthor` (Mali GPU)**, **`mt6897_vdec` (VA-API)**, **`libcamera`**, and **`/dev/dma_heap/system`** early!
  * `table_add()` ([mdw.c](../../apu/driver/mdw.c#L502-L511)) monotonically adds 128 MB / 512 MB APUMMU region bits and never clears them until the session closes; and `idr_alloc(&s->cmds, c, 1, 64)` ([mdw.c](../../apu/driver/mdw.c#L1150)) caps each `/dev/apusys` fd at 63 cached commands. That's fine **if** the daemon opens a dedicated `/dev/apusys` session per client/model lifecycle instead of multiplexing everything onto one immortal fd.

### 3. Multi-Client Concurrency, Priorities & Hang Recovery
* **Don't single-thread the daemon:** The RISC-V firmware already supports `priority` (0..31), `hardlimit`, `softlimit`, `power_plcy`, `boost`, `min_boost`, `max_boost`, and preemption (`was_preempted` in `mdw_subcmd_exec_info`, [mdw_uapi.h](../../apu/driver/mdw_uapi.h#L168))—and `mdw.c` already passes all of them through! Expose at least two priority tiers in the daemon (**interactive/realtime** for audio/camera/compositor/search vs **background/batch** for indexing/OCR) using separate `/dev/apusys` sessions so a background indexer never blocks interactive work.
* **Fix hang/sleep interaction before daily use:** In [fw.c](../../apu/driver/fw.c#L150-L159), a single command exceeding `cmd_timeout` (30 s) calls `apu_fail()`, permanently wedges `/dev/apusys`, pins the kernel module, and **blocks system sleep** until root writes `1` to `parameters/recover`. For a daily-driver tablet:
  * Ensure the daemon hooks `systemd-logind` `PrepareForSleep` (and screen-off) to immediately pause background queues so `sleep_event()` ([fw.c](../../apu/driver/fw.c#L611-L621)) doesn't time out after 8 s and abort suspend.
  * Keep a safe timeout/recovery path tested so one bad experimental `.dla` cannot strand the tablet awake overnight.
* **Device permissions:** `/dev/apusys` is `mode = 0600` ([mdw.c](../../apu/driver/mdw.c#L1399)). Keeping `/dev/apusys` root-only behind a carefully sandboxed chroot broker daemon (with Unix socket permissions for `ray`, matching the fingerprint service pattern) is safer than exposing raw IOMMU/firmware ioctls to every desktop app.

### 4. Lock Down the Custom-Model Compilation Path Early
* **Test `libneuron_adapter_mgvi.so` on-device compilation right after Step 4** ([mt6897-npu.md](../research/mt6897-npu.md#L59-L60)). Specifically verify:
  1. Can we feed standard TFLite (`.tflite`) or Neuron C API graphs into `libneuron_adapter_mgvi.so` inside the chroot and **cache the resulting `.dla` binary to disk** (so apps pay compile cost once, not every boot)?
  2. Alternatively, does Google's public LiteRT MediaTek AOT SDK (`ai-edge-litert-sdk-mediatek` targeting MT6897) produce `.dla` / compiled bundles compatible with the tablet's stock `libneuron_runtime.7.so` ABI?
  3. Record an **exact operator compatibility matrix** on this tablet (with MVPU off): INT8 Conv2D, DepthwiseConv2D, FP16 Conv2D, `BatchMatMul` with two dynamic inputs, `DepthToSpace`, `ResizeBilinear`, `Softmax`, `LayerNorm`, `GELU`, `GLU`/`SimpleGate`.

### 5. Decide When (or Whether) to Bring Up MVPU, EDMA Direct Access, and SLBC
* **MVPU:** Keep it off for Steps 3–5 to minimize risk, **but** treat Experiment #4 (Whisper/Moonshine/MiniLM) as the trigger: if modern transformers fail or fall back heavily to CPU without MVPU, plan MVPU bring-up (porting the minimal `mvpu_algo.img` / `MSG_MVPU_TX` setup without bloating the driver).
* **EDMA:** Since EDMA is already left enabled in `dev_mask` ([mdw.c](../../apu/driver/mdw.c#L1425)), verify during Step 4 whether stock `.dla` files already emit EDMA subcmds cleanly without needing `MSG_EDMA_TX` init (public `edma_rv.c` suggests `MSG_EDMA_TX` is only for log-level—**INFERENCE**). Only invest in direct non-AI EDMA format/numerical submission if `libcamera` Soft-ISP offload (Idea **O3**) becomes a priority.
* **SLBC (`MDW_MEM_TYPE_SYSTEM_*`) & `MDW_UTIL_IOCTL_SETPOWER`:** Safe to defer initially (`mdw_ioctl` currently returns `-EINVAL` for `SETPOWER` and masks out `SYSTEM_*` memory). Revisit only if benchmarks show DRAM bandwidth saturation on video-SR or LLM workloads, or if we want explicit OPP/clock capping (`min_boost`/`max_boost`) to keep sustained APU workloads cool and quiet on battery.
