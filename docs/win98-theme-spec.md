# Win98 Theme Tokens 规范

本文档定义 Win98 复刻主题的 token 约定，`assets/themes/win98/theme.toml` 是唯一事实来源。

## 1. 设计目标

- 保持经典 Win98 视觉识别度。
- 让渲染层完全由 token 驱动，避免硬编码颜色和尺寸。
- 支持后续主题扩展，不改控件逻辑。

## 2. 使用原则

- 所有控件颜色必须来自 `[palette]`。
- 所有尺寸（边框、标题栏、按钮、任务栏）必须来自 `[metrics]`。
- 运行时先加载主题 token，再构建渲染上下文。

## 3. 渲染映射建议

- 桌面背景：`palette.desktop`
- 活动窗口标题栏：`active_title_start` 到 `active_title_end` 线性渐变
- 非活动窗口标题栏：`inactive_title_start` 到 `inactive_title_end`
- 标题栏文字：`active_title_text` 或 `inactive_title_text`
- 窗口主体：`window_face`
- 3D 斜角：高光使用 `button_highlight`，阴影使用 `button_shadow` 与 `button_dark_shadow`
- 选中态：`selection_bg` + `selection_text`

## 4. 控件行为约定

- 按钮按下时内容偏移 `button.pressed_offset_px`。
- 焦点虚线框内缩 `button.focus_rect_inset_px`。
- 任务栏固定底部，遵循 `taskbar.*` 配置。
- M3 阶段时钟默认关闭（`show_clock = false`）。

## 5. 实现清单（建议顺序）

1. 加载并解析 `theme.toml`。
2. 在 `src/common/config` 提供主题读取接口。
3. 在 `src/common/gfx` 实现 `BevelPainter`，仅消费 token。
4. 在 `src/server/compositor` 和 `src/server/taskbar` 接入 token 渲染。

## 6. 扩展策略

- 新主题目录按 `assets/themes/<theme_name>/theme.toml` 组织。
- 新增 token 时只增字段，不重命名旧字段。
- 协议或配置层使用能力位标识主题特性，避免老版本崩溃。
