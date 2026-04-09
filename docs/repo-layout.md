# Richard GUI 可扩展目录结构设计

## 1. 设计目标

这份目录结构的目标是：
- 新功能主要通过新增模块接入，而不是改动核心骨架。
- 平台差异（fbdev、DRM、未来调试后端）隔离在后端层。
- 协议升级可并行维护（v1、v2 共存）。
- Server 与 App 共享基础能力但不相互污染。
- 测试、工具、文档、发布产物各自独立。

---

## 2. 顶层目录蓝图

```text
richard-gui/
  cmake/
  config/
  docs/
  scripts/
  tools/
  third_party/

  proto/
    ipc/
      v1/
      v2/

  assets/
    fonts/
    cursors/
    themes/
      win98/

  src/
    common/
      base/
      log/
      time/
      mem/
      math/
      config/
      metrics/
      ipc/
      gfx/

    platform/
      linux/
        input/
        shm/
        socket/
        process/

    backend/
      display/
        fbdev/
        drm/
        sdl_stub/
      input/
        evdev/

    server/
      app/
      bootstrap/
      protocol/
      scheduler/
      compositor/
      wm/
      scene/
      input/
      taskbar/
      shell/
      resources/
      security/
      telemetry/

    client/
      runtime/
      protocol/
      widgets/
      gdi/
      appkit/

    apps/
      demo_desktop/
      demo_paint/
      demo_terminal/

  include/
    rgui/
      common/
      ipc/
      platform/
      backend/
      client/
      server/
      apps/

  tests/
    unit/
    integration/
    protocol/
    soak/

  benchmarks/
    compositor/
    ipc/

  packaging/
    systemd/
    udev/
    release/
```

---

## 3. 每层职责

### 3.1 src/common

放“与角色无关”的稳定基础能力：
- 日志、配置、时间、内存工具、指标采集。
- 像素格式、矩形运算、damage region 算法。
- IPC 编解码公共实现。

禁止：
- 不得依赖 `src/server` 或 `src/client`。

### 3.2 src/platform

放 Linux 原语封装：
- Unix Socket、epoll、共享内存、进程与权限辅助。

作用：
- 把系统调用细节隔离出来，业务层不直接碰 syscall。

### 3.3 src/backend

放显示与输入后端驱动适配：
- display 下按后端拆目录：fbdev、drm、sdl_stub。
- input 下按来源拆目录：evdev。

规则：
- 通过统一接口被 `server` 调用。
- 新增后端只增目录，不改上层业务逻辑。

### 3.4 src/server

只放“显示服务器领域逻辑”：
- 窗口管理、场景树、合成、输入路由、任务栏、资源配额与回收。

建议子模块关系：
- `scheduler` 驱动主循环。
- `input` 产生统一事件。
- `wm` 决定焦点与 Z-order。
- `compositor` 负责可见区域与最终合成。
- `protocol` 处理消息与会话状态机。

### 3.5 src/client

只放 App SDK/运行时：
- 客户端协议封装、buffer 管理、基础 widget 与绘制 API。

规则：
- App 开发应主要依赖 `client/appkit`，而不是直接操作协议细节。

### 3.6 src/apps

放示例或系统应用：
- 桌面壳、画图、终端等。

规则：
- 业务 App 不得反向依赖 Server 私有模块。

---

## 4. include 头文件策略（统一入口）

约定：所有 `.h/.hpp` 头文件统一放在 `include/rgui/**`，`src/**` 仅放 `.cc/.cpp/.c` 实现文件。

推荐映射：
- `include/rgui/common/**` 对应 `src/common/**`
- `include/rgui/platform/**` 对应 `src/platform/**`
- `include/rgui/backend/**` 对应 `src/backend/**`
- `include/rgui/server/**` 对应 `src/server/**`
- `include/rgui/client/**` 对应 `src/client/**`
- `include/rgui/apps/**` 对应 `src/apps/**`

可见性分层：
- `include/rgui/**/public/**`：稳定对外接口（SDK/API）。
- `include/rgui/**/internal/**`：仓库内部接口（不对外承诺兼容）。

限制：
- 禁止在 `src/**` 新增头文件，避免后期迁移和 include 路径混乱。
- 不稳定实现细节也放在 `include/rgui/**/internal/**`，通过构建系统控制可见性。

---

## 5. 协议版本与兼容策略

`proto/ipc/v1` 和 `proto/ipc/v2` 并存：
- 旧客户端继续走 v1。
- 新能力在 v2 增加 capability bit。
- 编解码生成物输出到 `src/common/ipc/generated`（可选）。

这样升级协议时不需要重排目录。

---

## 6. 依赖方向约束（必须执行）

建议固定依赖方向：

- `apps -> client -> common/platform`
- `server -> backend/platform/common`
- `backend -> platform/common`
- `platform -> common`
- `common -> (none)`

禁止反向依赖：
- `common` 依赖 `server/client`
- `client` 依赖 `server`
- `backend` 依赖 `server` 领域对象

这条是避免后期大重构的核心。

---

## 7. 按里程碑落目录（最小落地）

### M0（鼠标）

新增：
- `src/server/bootstrap`
- `src/server/scheduler`
- `src/server/input`
- `src/server/compositor`
- `src/backend/display/fbdev`
- `src/backend/input/evdev`
- `src/common/gfx`

### M1（单窗口）

新增：
- `src/server/wm`
- `src/server/protocol`
- `src/client/runtime`
- `src/client/protocol`
- `proto/ipc/v1`

### M2（多窗口）

新增：
- `src/server/scene`
- `src/server/resources`
- `src/server/security`
- `tests/integration`

### M3（任务栏）

新增：
- `src/server/taskbar`
- `src/apps/demo_desktop`
- `assets/themes/win98`

---

## 8. 命名与文件规则

- 头文件统一放在 `include/rgui/**`，实现文件统一放在 `src/**`。
- 模块头文件命名：
  - `public/<module_name>.h`（稳定接口）
  - `internal/<module_name>_internal.h`（内部接口）
  - `public/<module_name>_types.h`（领域类型）
- 模块实现命名：`<module_name>_impl.cc`。
- 模块入口统一命名：`<module_name>_service.cc`。
- 版本化协议头命名：`ipc_v1_*.h`，位置在 `include/rgui/ipc/public/v1/`。
- 不在顶层堆放 utils，统一进 `src/common/base`。

---

## 9. 构建系统分层

建议 CMake 按库拆分：
- `rgui_common`
- `rgui_platform_linux`
- `rgui_backend_display_fbdev`
- `rgui_backend_input_evdev`
- `rgui_server`
- `rgui_client`
- `rgui_app_*`

收益：
- 依赖关系在链接层可见。
- 未来替换后端不影响上层 target。

构建约束：
- `target_include_directories` 只暴露 `include/` 根目录。
- 内部头通过 `include/rgui/**/internal/**` 引用，外部应用仅允许引用 `public/**`。

---

## 10. 你后续加功能时的放置规则

- 新显示后端：放 `src/backend/display/<name>`。
- 新输入来源：放 `src/backend/input/<name>`。
- 新 IPC 版本：放 `proto/ipc/vX`，并在 `src/common/ipc` 增加编解码入口。
- 新窗口策略：放 `src/server/wm/policies`。
- 新系统 UI（任务栏、开始菜单）：放 `src/server/shell` 或 `src/server/taskbar`。
- 新示例应用：放 `src/apps/<app_name>`。

只要遵守上面的依赖方向，通常不需要为了新功能重构主干。

---

## 11. 下一步建议

按此结构，先只创建 M0/M1 需要的目录与空 target：
- 建立 `common/platform/backend/server/client` 五层骨架。
- 给每层加最小编译单元（空实现也可）。
- 让 CI 先跑通“空骨架可编译”，再逐模块填功能。
