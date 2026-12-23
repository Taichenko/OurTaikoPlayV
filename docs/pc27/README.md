# 混合模式、缺失场景与细节动画补齐 · 2026-12-22

针对「场景缺失、混合模式与原版不同、贴图缺细节动画」三项问题，在保留 05:20 已合入的 `OptionPanel` 逻辑、触摸、`PauseDrawer` 与 `#JPOSSCROLL` 基础上，完成全管线混合模式（含修复 `libvita2d` 内置加色混合缺陷）、彩虹加载过场、结算判定详情页与原版关键帧细节动画，并通过宿主与 Vita3K Vulkan 实机验证。

## 五屏定量对照（RGB MAE 0–255，越低越接近 PC 基准）

| 画面 | 修改前 | pc22 | pc25 | 本次 (pc27) | 对照图 / Vita3K |
|---|---:|---:|---:|---:|---|
| 入口 | 11.11 | 7.73 | 7.73 | **6.53** | [compare_credit](compare_credit.png) / [v_credit](v_credit.png) |
| 选曲轮盘 | 56.21 | 36.69 | 31.00 | **31.12** | [compare_select](compare_select.png) / [v_select](v_select.png) / [v_scroll](v_scroll.png) |
| 难度选择 | 41.60 | 19.83 | 11.79 | **11.83** | [compare_select_diff](compare_select_diff.png) / [v_diff](v_diff.png) |
| 演奏 | 62.36 | 60.72 | 35.85 | **35.47** | [compare_play](compare_play.png) / [v_play](v_play.png) |
| 结算 | 40.08 | 30.42 | 20.19 | **17.17** | [compare_result](compare_result.png) / [v_result](v_result.png) |

新增场景截图：
- 演奏选项面板：宿主 [option](option.png) / Vita3K [v_option](v_option.png)
- 歌曲加载过场：宿主 [loading](loading.png) / Vita3K [v_loading](v_loading.png)
- 结算判定详情页：宿主 [result_detail](result_detail.png) / Vita3K [v_result_detail](v_result_detail.png)
- 结算返回轮盘：Vita3K [v_return](v_return.png)

## 1. 混合模式修复（根因级）

- 新增 `GFX_BLEND_ALPHA / GFX_BLEND_ADD / GFX_BLEND_MULTIPLY / GFX_BLEND_SCREEN` 与 `gfx_set_blend()`（`port/app/src/gfx.h`、`gfx_soft.c`、`gfx_vita2d.c`）。
- **`libvita2d` 缺陷根因**：反汇编 `libvita2d.a` 确认 `blend_info_add` 硬编码为 `0f 11 11 11`（`ONE, ONE`），导致非预乘透明贴图（如 `scene/common_1.otanim` 的 `s3_1` 灯笼光晕与 `rainbow_bg_bottom.png`）在 Vita3K Vulkan 下忽略 `alpha` 炸成实心霓虹黄圆/纯白块。现改为在 `gfx_vita2d.c` 直接注册 `libvita2d` 自带 `color_f/texture_f/texture_tint_f` GXP 着色器，创建真实的 `SRC_ALPHA, ONE`（加色）与 `DST_COLOR, ONE_MINUS_SRC_ALPHA`（正片叠底）`SceGxmFragmentProgram`，在 `gfx_set_blend()` 中切换 `_vita2d_*FragmentProgram` 槽位。
- **`otanim.c` 混合模式**：此前 `rd_u8(&r); // blend mode` 被丢弃；现保存 `OtPart.blend` 并在绘制 `scene/common_0.otanim` (`s5_2`) 与 `scene/common_1.otanim` (`s3_1`) 的加色部件时启用 `gfx_set_blend(p->blend)`。
- **UI Additive 图层对齐上游 `UI Additive.mat` / `.txt`**：
  - 演奏 `HitRing`（`outer_good*.png` / `outer_ok*.png`）
  - 演奏 `ComboGlimmer`（`combo/gleam.png`）、`CellFade` 高亮、`tamashii_overlay.png`、`GaugeHitEffect` 三段色（黄 → 橙 → 红）
  - 结算 `ScoreRank` 放射光（`s36.png`）与星闪（`s46.png`）、皇冠 `shine_*` 与 `gleam.png`
  - 选曲焦点光晕 `glow.png` 与返回/选项按钮光环、加载过场 `rainbow_bg_bottom.png`、成绩板双闪光
- **顺带修复 `gfx_vita2d.c` 半透明圆角矩形重混缺陷**：原 `gfx_round_rect` 叠加 3 个矩形与 4 个圆，导致半透明框四角出现深/浅扇形重影（`v_loading`、`v_option`、`v_result_detail` 均复现）。改为单次不重叠 `TRIANGLE_FAN`（32 顶点），消除全部重影。

## 2. 缺失场景与界面修正

- **歌曲加载过场 `OTPV_SCREEN_LOADING`**：staging 并接入 `global/rainbow_transition/{rainbow_bg,rainbow_bg_top,rainbow_bg_bottom,chara_center,chara_left,chara_right}.png`（0.5× 缩放），按 `loading_song.txt` 播放左右彩虹幕帘开合、双鼓角色跳跃与曲名/难度/自动演奏卡片，进入演奏即释放纹理。
- **结算第二页「判定详情」`ResultAnalysisView`**：staging `result/analysis_rounded.png`；演奏期间记录最多 4096 笔手动击打 `offset_ms` 与偏早/准确/偏晚统计；结算底部对齐上游 PR `#230` 改为 `‹ 成绩 | 判定详情 ›` 分段切换药丸与 `返回选曲`，支持 `←/→` 或 `L/R` 以 `CubicOut` 0.16 s（±65 px）滑动切换，绘制平均偏移/标准差/绝对平均三卡片、`±110 ms` 45 柱分布直方图、良/可/不可区间色带与均值线。
- **修正 `draw_option_panel` 遮挡与染色**：`mod_box.png` 改为先画（非默认值染黄），蓝箭头仅在当前行且画在 `mod_box` 上方，恢复左右箭头显示并带 5 px 弹跳位移；`option_cursor.txt` 60 帧呼吸脉冲。
- **修正 `render_select` 按钮光环贴图错误**：移除此前误将 `s_crown_clear.png` 拉大到 `168×168` 作为返回/选项按钮光环的 bug，改为加色金黄圆角光晕。

## 3. 贴图细节动画

- **入口**：按 `entry_bg.txt` 修正 19 帧 `street_lit` 闪光、两处灯笼光晕 120 帧呼吸（1.0 → 0.5 → 1.0）与四处烟花 `twinkle` 周期；移除常亮的 `credit_flash`，恢复日间原版画面。
- **选曲与难度**：`cursor_glow.txt` 精确 60 帧关键帧；`course_guide` 底部双鼓改为左右咔边交替敲击与咚面双槌敲击周期动画；`score_table` 切换难度 0.15 s 淡入与双闪光呼吸。
- **演奏**：补 `DrumSqueeze.anim`（击打 0.14 s 缩放 1.0 → 0.95 → 1.0）；`ComboGlimmer.anim`（≥100 连击三排错峰上升加色闪光）；`CellFade.anim`（新亮魂格 450 ms 淡入）；`GaugeHitEffect.anim`（黄/橙/红三阶段）；判定字/连打/气球计数补 `TextStretch.anim` 拉伸。
- **结算**：补 `result_bg_fuji.txt` 通关富士山压缩回弹；`result/bottom/chara_0/{0,1}.png` 通关交替应援帧；`rank_result` `s36`/`s46` 旋转/闪烁加色光效；`result/score/score_num.png` 0.45 s 滚动揭示。

## 验证记录

- **宿主（`fairy stage`）**：`./port/tools/preview.ps1 -Out C:/Temp/otp27/host -Songs C:/Temp/otp-reference01/Songs`，AUTO 456 良 / 0 可 / 0 不可 / 87 连打 / 1007340 分，`Result -> wheel OK`；新增输出 `option.png`、`loading.png`、`result_detail.png`。
- **VPK 构建与完整性**：`cmake -S port/app -B C:/Temp/otpv-vita -DCMAKE_C_FLAGS=-fno-inline-functions && cmake --build C:/Temp/otpv-vita` 零警告零错误；`dist/OurTaikoPlayV.vpk` 50,193,785 字节，531 条目 CRC 全部通过，SHA-256 `A965BCF07444086B5118B25EA4FE7A8FA199950ECC8BEC1B1B42229FA0C92043`。
- **Vita3K SDL 部署与实跑**：531/531 解包文件 SHA-256 一致；实跑 入口 → 轮盘 → 难度 → 演奏选项（实机开 AUTO、调速 1.1x 验证黄框与蓝箭头） → 彩虹加载过场 → 演奏（`AFTER PANDORA`，`common_1` 加色灯笼光晕与 `HitRing` 正常无炸色） → `DONDERFUL COMBO` 成功结算（700 良 / 0 可 / 0 不可 / 97 连打 / 1003700 分） → 判定详情页 → 返回轮盘；80 组 `OTPV_PERF` 稳态 `599~600`（`fps10=590~600`），`free_user=118489088` 无泄漏，日志零皮肤贴图缺失。
- **背景 1:1 滚动与返回回归**：
  - `host_select` `phase=4 y=318 err=3.9e-7`、`host_diff` `phase=8 y=318 err=4.7e-7`
  - `v_select` `phase=228 y=318 err=1.2e-7`、`v_scroll` `phase=294 y=318 err=1.6e-7`（横移 `66 px`）、`v_diff` `phase=380 y=318 err=1.3e-7`
  - `v_select` 与 `v_return` 中央轮盘区域平均 RGB 差 `0.000`。

## 仍未完成（保持诚实清单）

- **大型场景与模式**：尚无文件夹分类/搜索面板/排序、`Entry` 在线账号/双人模式、段位道场（`CourseSelect.Dan` / `Play.Dan` / `Result.Dan`）、对战/故事/练习模式完整流程、`kusudama` 大球演出、`game/ending/*` 演奏结束帷幕动画、90 帧里魔王翻面动画（`ura_change`）。
- **细粒度还原**：`otanim.c` 仍跳过非正交旋转部件；`entry_bg.txt` 与 `rank_result*.txt` 目前为提炼关键帧曲线而非完整 `.txt` 逐帧回放；`Result` 判定详情页缺直方图实机手动击打回放截图（本次为 `AUTO` 无偏移）、缺音频/判定偏移校准保存按钮；部分图集仍为日文（`difficulty.png`、`max_combo_ja.png`）；角色仍为 2D 静态图而非 3D 咚酱模型与表情状态机。
- **硬件真机**：尚未在 PS Vita 1000 实体机测试自定义 `SceGxmFragmentProgram` 兼容性、长时间滚动显存峰值、帧率与打击延迟。
