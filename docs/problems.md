目前项目已经比前一轮干净很多：IPC socket、会话程序路径、主题默认文案这些都已经外移了，所以现在的主要问题不是“到处都写死”，而是几个核心边界仍然过宽，另外还有少量平台/布局/策略常量仍然硬编码。下面按耦合和硬编码分别列。

**耦合点**
- 高：主运行时还是总枢纽。server_runtime.cc 里 MinimalServerRuntime 直接创建显示后端、输入后端、compositor、window manager、session registry、resource limiter，再把 IPC、主题布局和交互服务全部串起来；server_runtime.cc 还持有一整套运行时默认值。这个类目前仍然是系统级协调点，任何后端、会话或交互策略变化都会回到这里。
- 高：协议分发仍然是宽接口。client_message_dispatch.h 里的 ClientMessageDispatchContext 把 session registry、resource limiter、window manager、compositor 和一组回调全塞在一起。它已经不是“大函数”了，但仍然是消息协议和 GUI 策略之间的主要耦合层。
- 高：运行时客户端操作层也还是大桥接。runtime_client_ops.h 里的 RuntimeClientOpsContext 同时持有 listen fd、socket path、clients、session registry、resource limiter、window manager、compositor、interaction service 和 ping nonce。它把 IPC 接入、liveness、清理和消息入口都汇聚到一个上下文里，耦合被分层了，但还没真正变窄。
- 中：RuntimeInteractionService 仍然承载太多窗口策略。runtime_interaction_service.h 和实现 runtime_interaction_service.cc 里同时包含 focus、restore、minimize、drag、输入路由、taskbar 广播、关闭请求和窗口销毁。职责比以前清楚，但它仍然是“窗口交互总入口”。
- 中：主题加载和渲染还缠在一起。compositor.cc 和 theme_layout.cc 都在做 theme.toml 的发现，compositor 还继续负责默认值回退和绘制。主题文件格式一变，加载逻辑和渲染逻辑会一起受影响。
- 中：客户端库和服务端库的构建耦合偏重。CMakeLists.txt 里 rgui_client 直接链接 rgui_server。就当前 client runtime 的实现看，它主要依赖 common、platform 和 IPC 协议，这种链接关系值得再核对一下，避免客户端被服务端实现拖住。
- 低：主题路径发现是重复耦合点。compositor 和 theme_layout 都在用同一套仓库相对路径候选去找 theme.toml，这会把运行目录和仓库布局绑定到主题加载上，部署布局一变就要一起改。

**硬编码点**
- 高：IPC 默认 socket 路径还是写死的。runtime_paths.cc 的默认值是 /tmp/rgui-ipc-v1.sock，虽然有 RGUI_SOCKET_PATH 覆盖，但没有外部配置时仍然依赖这个固定路径。
- 高：平台设备节点硬编码。display_backend_fbdev.cc 直接打开 /dev/fb0；input_backend_evdev.cc 里有 /dev/input/mice，input_backend_evdev.cc 监视 /dev/input，input_backend_evdev.cc 扫描 /dev/input/event*。这部分是 Linux 平台绑定，不一定是 bug，但确实是明确的部署假设，换设备布局就会受影响。
- 中：会话程序路径仍然依赖当前目录和 demo 二进制名。session_programs.cc 在没有环境变量时回退到 "." 加 rgui_demo_background / rgui_demo_taskbar。它比以前好多了，但仍然把会话布局绑在工作目录和默认二进制命名上。
- 中：主题默认文案和字体仍然是固定字符串。theme_defaults.cc 里默认字体是 MS Sans Serif / Tahoma，默认窗口标题是 RGUI，默认 intro 是 MINIMAL WINDOW，默认 license 是 GPL V3。现在这些值已经集中到一个模块里，但本质上还是编译期默认。
- 中：Win98 主题本身的身份和大量布局值仍写在代码里。compositor.cc 固定了 win98-classic 和 1.0.0；compositor.cc 固定了 border、frame、titlebar、button、taskbar、menu 等一整组 metrics；compositor.cc 还固定了文本缩放和边距；compositor.cc 里还有 22 和 8 这样的排版间距魔法数。这些都属于主题默认值，即使可以从 theme.toml 覆盖，仍然是当前主题设计的硬编码面。
- 中：运行时策略常量仍是编译期常量。client_liveness.h 固定了 2 秒、5 秒、8 秒和 1 秒的 liveness 策略；server_runtime.cc 固定了 2ms 空闲睡眠；runtime_client_ops.cc 固定了 IPC backlog 8。这些不是功能错误，但它们还没有进入配置层。
- 中：窗口和交互布局的运行时默认值仍写死在 runtime 里。server_runtime.cc 固定了边框、标题栏、高度、按钮大小、taskbar 高度等默认几何；compositor.cc 还有 minimize_gap = 2 这样的局部魔法数。
- 低到中：协议里的 reason 值仍然用字面量传递。runtime_client_ops.cc 传 close request reason 1，runtime_interaction_service.cc 传 reason 2。若这些值只是协议语义，最好尽快换成命名常量或枚举，避免以后没人记得 1 和 2 分别代表什么。
- 低：测试里也有固定路径和固定文案。unix_socket_test.cc 固定了 /tmp/rgui_sock_...；fork_server_client_e2e_test.cc 固定了 /tmp/rgui-fork-e2e-...sock；compositor_test.cc 固定了 RGUI / MINIMAL WINDOW / GPL V3。这些是契约测试，问题不大，但会随着默认值变化一起改。

