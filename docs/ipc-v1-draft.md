# Richard GUI IPC v1 草案

## 1. 目标与范围

本草案用于支撑 M0-M1-M2 的最小可用闭环：
- 建立 Server 与 App 的连接和版本协商。
- 创建窗口并绑定共享内存缓冲。
- 提交 damage 并触发合成。
- 发送基础输入事件（鼠标、键盘）。
- 处理焦点、移动、关闭和无响应。

本草案是内部协议，不追求直接兼容 Wayland；设计风格参考“对象化 + 版本协商 + 请求/事件分离”。

---

## 2. 传输层

- 通道：Unix Domain Socket（SOCK_STREAM）。
- 字节序：little-endian。
- 对齐：消息头 8 字节对齐，payload 内部字段按自然对齐。
- 可靠性：由 stream 保证有序到达；应用层维护 seq 便于追踪。

---

## 3. 通用消息头

```c
struct MsgHeader {
    uint32_t magic;      // 'RGUI' = 0x49475552
    uint16_t major;      // 协议主版本
    uint16_t minor;      // 协议次版本
    uint16_t msg_type;   // 消息类型枚举
    uint16_t flags;      // ACK/ERROR/URGENT 等
    uint32_t length;     // header + payload 总字节数
    uint64_t seq;        // 发送端单调递增序号
    uint64_t object_id;  // 目标对象 ID, 0 表示连接级消息
};
```

约束：
- `magic` 不匹配立即断开连接。
- `major` 不匹配拒绝连接。
- `length` 小于头部大小或超过上限（建议 1MB）直接判协议错误。

---

## 4. 连接握手

### 4.1 App -> Server: HELLO_REQ

```c
struct HelloReq {
    uint16_t major;
    uint16_t minor;
    uint64_t client_caps;     // capability bitset
    uint32_t pid;
    uint32_t uid;
    char app_name[64];
};
```

### 4.2 Server -> App: HELLO_ACK

```c
struct HelloAck {
    uint16_t major;
    uint16_t minor;
    uint64_t server_caps;
    uint64_t app_id;
    uint32_t heartbeat_interval_ms; // 建议 1000
    uint32_t heartbeat_timeout_ms;  // 建议 2000
};
```

失败返回 `ERROR`，并附错误码。

---

## 5. 对象与生命周期

对象类型：
- `app_id`：连接级身份。
- `window_id`：窗口对象。
- `surface_id`：像素缓冲对象。

生命周期（窗口）：
1. `CREATE_WINDOW_REQ`
2. `CREATE_WINDOW_ACK`（返回 window_id/surface_id）
3. `MAP_WINDOW_REQ`（显示）
4. `COMMIT_DAMAGE_REQ`（循环）
5. `UNMAP_WINDOW_REQ`（隐藏）
6. `DESTROY_WINDOW_REQ`

Server 可在任意阶段发 `CLOSE_REQUEST_EVT`。

---

## 6. 核心消息枚举（v1）

连接级：
- `HELLO_REQ`
- `HELLO_ACK`
- `PING_EVT`
- `PONG_REQ`
- `HEARTBEAT_REQ`
- `ERROR_EVT`

窗口管理：
- `CREATE_WINDOW_REQ`
- `CREATE_WINDOW_ACK`
- `MAP_WINDOW_REQ`
- `UNMAP_WINDOW_REQ`
- `DESTROY_WINDOW_REQ`
- `SET_TITLE_REQ`
- `MOVE_WINDOW_EVT`
- `RESIZE_WINDOW_EVT`
- `FOCUS_CHANGED_EVT`
- `CLOSE_REQUEST_EVT`
- `CLOSE_ACK_REQ`

渲染提交：
- `COMMIT_DAMAGE_REQ`
- `COMMIT_DONE_EVT`

输入事件：
- `POINTER_MOTION_EVT`
- `POINTER_BUTTON_EVT`
- `KEY_EVT`

---

## 7. 关键消息结构

### 7.1 CREATE_WINDOW_REQ

```c
struct CreateWindowReq {
    int32_t x;
    int32_t y;
    uint32_t width;
    uint32_t height;
    uint32_t min_width;
    uint32_t min_height;
    uint32_t flags; // resizable/minimizable/closable bits
};
```

### 7.2 CREATE_WINDOW_ACK

```c
struct CreateWindowAck {
    uint64_t window_id;
    uint64_t surface_id;
    uint32_t width;
    uint32_t height;
    uint32_t pixel_format;   // ARGB8888=1
    uint32_t stride_bytes;
    uint32_t buffer_count;   // v1 固定 2
    int32_t shm_fd;          // 通过 SCM_RIGHTS 传递
    uint64_t shm_size;
};
```

说明：
- `shm_fd` 必须通过 Unix Socket 附件传递，消息体只做占位语义。

### 7.3 COMMIT_DAMAGE_REQ

```c
#define MAX_DAMAGE_RECTS 32

struct Rect {
    int32_t x;
    int32_t y;
    uint32_t w;
    uint32_t h;
};

struct CommitDamageReq {
    uint64_t window_id;
    uint32_t buffer_index;   // 0/1
    uint32_t rect_count;     // <= 32
    struct Rect rects[MAX_DAMAGE_RECTS];
};
```

约束：
- `rect_count > 32` 视为协议错误。
- rect 越界可由 Server 裁剪后继续处理。

### 7.4 POINTER_MOTION_EVT

```c
struct PointerMotionEvt {
    uint64_t ts_ns;          // monotonic
    int32_t screen_x;
    int32_t screen_y;
    int32_t local_x;         // 相对目标窗口客户区
    int32_t local_y;
    uint64_t target_window_id;
    uint32_t buttons_mask;
};
```

### 7.5 POINTER_BUTTON_EVT

```c
struct PointerButtonEvt {
    uint64_t ts_ns;
    uint32_t button;         // 1=left,2=right,3=middle
    uint32_t state;          // 0=release,1=press
    int32_t screen_x;
    int32_t screen_y;
    int32_t local_x;
    int32_t local_y;
    uint64_t target_window_id;
};
```

### 7.6 KEY_EVT

```c
struct KeyEvt {
    uint64_t ts_ns;
    uint32_t linux_keycode;
    uint32_t state;          // 0=release,1=press,2=repeat
    uint32_t modifiers;      // shift/ctrl/alt/super bitset
    uint64_t target_window_id;
};
```

---

## 8. 状态机

### 8.1 连接状态机

- `CONNECTED`
- `HELLO_DONE`
- `ACTIVE`
- `CLOSING`
- `CLOSED`

规则：
- 只有 `HELLO_DONE` 之后才允许窗口相关请求。
- 任意状态收到致命协议错误进入 `CLOSING`。

### 8.2 窗口状态机

- `CREATED`
- `MAPPED`
- `FOCUSED`（可叠加标记）
- `MINIMIZED`
- `UNMAPPED`
- `DESTROYED`

规则：
- `DESTROYED` 后任何 `window_id` 消息都返回 `ERR_BAD_STATE`。

---

## 9. 错误码

```c
enum ErrorCode {
    ERR_OK = 0,
    ERR_BAD_MAGIC = 1,
    ERR_BAD_VERSION = 2,
    ERR_BAD_LENGTH = 3,
    ERR_BAD_STATE = 4,
    ERR_BAD_OBJECT = 5,
    ERR_PERMISSION = 6,
    ERR_RESOURCE_LIMIT = 7,
    ERR_INVALID_PAYLOAD = 8,
    ERR_INTERNAL = 255,
};
```

`ERROR_EVT` 建议携带：
- `error_code`
- `failed_seq`
- `message[96]`

---

## 10. 心跳与无响应

默认策略：
- App 每 1000ms 发送 `HEARTBEAT_REQ`。
- Server 超过 2000ms 未收到心跳，标记无响应。
- 5000ms 发送 `CLOSE_REQUEST_EVT`。
- 8000ms 强制回收窗口与共享内存。

---

## 11. 资源配额（默认）

- 每 App 最多 16 个窗口。
- 每 App 共享内存总量 128MB。
- 每 App 每秒消息数 2000。

超限行为：
- 返回 `ERR_RESOURCE_LIMIT`。
- 连续超限可触发降级或断连策略（实现可配置）。

---

## 12. 安全与健壮性要求

- 对所有 `length`、`rect_count`、`buffer_index` 做边界校验。
- 仅允许同用户或受控组进程连接 socket（可配置）。
- 断连时按“窗口 -> surface -> shm -> app”顺序回收。
- 记录 `seq` 便于复盘异常消息链路。

---

## 13. v1 实现优先级

P0：
- Hello/HelloAck
- CreateWindow + shm fd 传递
- CommitDamage
- PointerMotion/PointerButton
- FocusChanged

P1：
- KeyEvt
- Resize/Move 事件
- CloseRequest/CloseAck
- Heartbeat/Ping/Pong

---

## 14. 与 Wayland 的关系

- v1 不直接兼容 Wayland 协议。
- 内部对象模型和版本协商方式向 Wayland 设计思想靠拢。
- 后续可通过“Wayland 前端适配层 -> 内部 IPC”实现兼容，不推翻核心实现。
