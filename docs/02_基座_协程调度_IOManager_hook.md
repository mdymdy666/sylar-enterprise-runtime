# 基座：协程调度、IOManager 与 hook
本页是基座最重要的深讲页，目标是说明为什么同步写法可以跑在异步事件驱动之上。
## 总类依赖图
```mermaid
classDiagram
  class Fiber { +m_id +m_state +m_ctx +m_stack +swapIn() +swapOut() +YieldToHold() }
  class Scheduler { +m_fibers +m_threads +m_activeThreadCount +m_idleThreadCount +schedule() +run() +idle() }
  class IOManager { +m_epfd +m_tickleFds +m_pendingEventCount +m_fdContexts +addEvent() +idle() }
  class FdContext { +fd +events +read +write +triggerEvent() }
  class EventContext { +scheduler +fiber +cb }
  class FdCtx { +m_isSocket +m_sysNonblock +m_userNonblock +m_recvTimeout +m_sendTimeout }
  class FdManager { +get() +del() }
  class Timer { +m_ms +m_next +m_cb +cancel() +refresh() }
  class TimerManager { +m_timers +addTimer() +listExpiredCb() }
  class hook { +do_io() +connect_with_timeout() }
  Scheduler --> Fiber
  IOManager --|> Scheduler
  IOManager --|> TimerManager
  IOManager --> FdContext
  FdContext --> EventContext
  hook --> IOManager
  hook --> FdManager
  FdManager --> FdCtx
  TimerManager --> Timer
```
说明：这张图用于定位 `总类依赖图` 的上下游依赖和讲解入口。
## Fiber 状态机
```mermaid
stateDiagram-v2
  [*] --> INIT
  INIT --> READY: schedule
  READY --> EXEC: swapIn
  EXEC --> HOLD: YieldToHold
  EXEC --> READY: YieldToReady
  EXEC --> TERM: callback returns
  EXEC --> EXCEPT: exception
  HOLD --> READY: event/timer callback schedules fiber
  TERM --> [*]
  EXCEPT --> [*]
```
说明：这张图用于定位 `Fiber 状态机` 的上下游依赖和讲解入口。
## Scheduler 调度循环图
```mermaid
flowchart TB
  Run["Scheduler::run"] --> Pick["从 m_fibers 取 Fiber/cb"]
  Pick --> Execute["swapIn 或执行 cb"]
  Execute --> State{"Fiber 状态"}
  State -->|READY| Reschedule["schedule 重新入队"]
  State -->|HOLD| Wait["等待事件或定时器唤醒"]
  State -->|TERM/EXCEPT| Finish["释放执行机会"]
  Pick -->|无任务| Idle["idle"]
  Idle --> Tickle["tickle 或 epoll_wait 返回"]
  Tickle --> Run
```
说明：这张图用于定位 `Scheduler 调度循环图` 的上下游依赖和讲解入口。
## IOManager epoll 注册图
```mermaid
flowchart LR
  A["hook do_io 遇到 EAGAIN"] --> B["IOManager::addEvent(fd, READ/WRITE)"]
  B --> C["取 FdContext"]
  C --> D["保存 EventContext: scheduler/fiber/cb"]
  D --> E["epoll_ctl ADD/MOD"]
  E --> F["Fiber::YieldToHold"]
  F --> G["IOManager::idle epoll_wait"]
  G --> H["FdContext::triggerEvent"]
  H --> I["Scheduler::schedule 原 Fiber"]
```
说明：这张图用于定位 `IOManager epoll 注册图` 的上下游依赖和讲解入口。
## hook read/recv/connect/sleep 时序图
```mermaid
sequenceDiagram
  participant App as App Fiber
  participant Hook as hook read/recv/connect/sleep
  participant Fd as FdManager/FdCtx
  participant IO as IOManager
  participant Ep as epoll/timer
  App->>Hook: read/recv/connect/sleep
  Hook->>Fd: 查询 fd 是否 socket、是否用户非阻塞、超时
  Hook->>Hook: 调真实系统调用
  Hook-->>Hook: EAGAIN / EINPROGRESS / sleep timer
  Hook->>IO: addEvent 或 addTimer
  Hook->>App: Fiber::YieldToHold
  IO->>Ep: epoll_wait / timer wait
  Ep-->>IO: fd ready / timer expired
  IO->>App: schedule saved Fiber
  App->>Hook: 从 yield 后继续，重试原调用
```
说明：这张图用于定位 `hook read/recv/connect/sleep 时序图` 的上下游依赖和讲解入口。
## Timer 到期唤醒协程时序图
```mermaid
sequenceDiagram
  participant Hook as sleep/usleep/nanosleep hook
  participant TM as TimerManager
  participant IO as IOManager
  participant Sch as Scheduler
  participant F as Fiber
  Hook->>TM: addTimer(ms, cb)
  Hook->>F: YieldToHold
  IO->>TM: getNextTimer
  IO->>IO: epoll_wait(timeout)
  IO->>TM: listExpiredCb
  TM->>Sch: schedule(cb)
  Sch->>F: 恢复原 Fiber
```
说明：这张图用于定位 `Timer 到期唤醒协程时序图` 的上下游依赖和讲解入口。
## FdContext 与 EventContext 内部类依赖
```mermaid
classDiagram
  class IOManager
  class FdContext { +fd +events +read +write +getContext() +resetContext() +triggerEvent() }
  class EventContext { +scheduler +fiber +cb }
  IOManager --> FdContext: m_fdContexts
  FdContext --> EventContext: read/write
  EventContext --> Scheduler: scheduler
  EventContext --> Fiber: fiber
  EventContext --> function: cb
```
说明：这张图用于定位 `FdContext 与 EventContext 内部类依赖` 的上下游依赖和讲解入口。
## 关键成员变量表
| 类 | 成员变量 | 读写函数 | 作用 | 源码链接 |
|---|---|---|---|---|
| Fiber | m_id | 构造 / GetFiberId | 唯一标识协程 | [fiber.h](../sylar/fiber.h#L13) |
| Fiber | m_state | swapIn / YieldToHold / MainFunction | 调度状态机核心 | [fiber.cc](../sylar/fiber.cc#L118) |
| Fiber | m_ctx | 构造 / swapIn / swapOut | ucontext 执行上下文 | [fiber.h](../sylar/fiber.h#L13) |
| Fiber | m_stack | 构造 / 析构 | 协程独立栈 | [fiber.h](../sylar/fiber.h#L13) |
| Scheduler | m_fibers | schedule / run | 待执行任务队列 | [scheduler.cc](../sylar/scheduler.cc#L149) |
| Scheduler | m_threads | start / stop | 调度线程集合 | [scheduler.cc](../sylar/scheduler.cc#L62) |
| Scheduler | m_activeThreadCount | run | 活跃线程计数 | [scheduler.h](../sylar/scheduler.h#L12) |
| Scheduler | m_idleThreadCount | idle / run | 空闲线程计数 | [scheduler.cc](../sylar/scheduler.cc#L278) |
| IOManager | m_epfd | addEvent / idle / stopping | epoll 实例 fd | [iomanager.cc](../sylar/iomanager.cc#L123) |
| IOManager | m_tickleFds | tickle / idle | 唤醒 epoll_wait 的 pipe | [iomanager.cc](../sylar/iomanager.cc#L314) |
| IOManager | m_pendingEventCount | addEvent / triggerEvent / stopping | 未完成事件计数 | [iomanager.cc](../sylar/iomanager.cc#L123) |
| IOManager | m_fdContexts | contextResize / addEvent | fd 到 FdContext 的索引 | [iomanager.cc](../sylar/iomanager.cc#L304) |
| FdContext | fd | contextResize / addEvent | 对应文件描述符 | [iomanager.h](../sylar/iomanager.h) |
| FdContext | events | addEvent / delEvent / triggerEvent | READ/WRITE 注册集合 | [iomanager.cc](../sylar/iomanager.cc#L70) |
| FdContext | read | getContext / triggerEvent | 读事件上下文 | [iomanager.cc](../sylar/iomanager.cc#L14) |
| FdContext | write | getContext / triggerEvent | 写事件上下文 | [iomanager.cc](../sylar/iomanager.cc#L14) |
| EventContext | scheduler | addEvent / triggerEvent | 事件恢复到哪个调度器 | [iomanager.cc](../sylar/iomanager.cc#L70) |
| EventContext | fiber | addEvent / triggerEvent | 恢复哪个 Fiber | [iomanager.cc](../sylar/iomanager.cc#L70) |
| EventContext | cb | addEvent / triggerEvent | 无 Fiber 时执行的回调 | [iomanager.cc](../sylar/iomanager.cc#L70) |
| FdCtx | m_isSocket | init / hook | 判断是否接管为 socket IO | [fd_manager.cc](../sylar/fd_manager.cc#L14) |
| FdCtx | m_sysNonblock | init / hook | 系统层非阻塞标志 | [fd_manager.h](../sylar/fd_manager.h) |
| FdCtx | m_userNonblock | fcntl hook | 用户显式非阻塞标志 | [hook.cc](../sylar/hook.cc#L427) |
| FdCtx | m_recvTimeout | setTimeout / getTimeout | 读超时 | [fd_manager.cc](../sylar/fd_manager.cc#L51) |
| FdCtx | m_sendTimeout | setTimeout / getTimeout | 写超时 | [fd_manager.cc](../sylar/fd_manager.cc#L51) |
| TimerManager | m_timers | addTimer / listExpiredCb | 按时间排序的定时器集合 | [timer.cc](../sylar/timer.cc#L116) |
## 函数到成员变量关系表
| 函数 | 读成员 | 写成员 | 下游行为 | 源码 |
|---|---|---|---|---|
| Fiber::YieldToHold | 当前 Fiber | m_state=HOLD | 让出执行权 | [fiber.cc](../sylar/fiber.cc#L195) |
| Scheduler::schedule | m_rootThread | m_fibers | 任务入队并 tickle | [scheduler.h](../sylar/scheduler.h#L24) |
| Scheduler::run | m_fibers | m_activeThreadCount/m_idleThreadCount | 执行 Fiber 或 idle | [scheduler.cc](../sylar/scheduler.cc#L149) |
| IOManager::addEvent | m_fdContexts/m_epfd | events/EventContext/m_pendingEventCount | epoll_ctl 注册事件 | [iomanager.cc](../sylar/iomanager.cc#L123) |
| FdContext::triggerEvent | events/EventContext | 清理对应事件 | schedule fiber/cb | [iomanager.cc](../sylar/iomanager.cc#L70) |
| IOManager::idle | m_epfd/m_timers | 触发事件后递减 pending | epoll_wait 后调度回调 | [iomanager.cc](../sylar/iomanager.cc#L335) |
| hook::do_io | FdCtx 超时/非阻塞 | TimerInfo/cancelled | 注册事件并 Yield | [hook.cc](../sylar/hook.cc#L96) |
| connect_with_timeout | FdCtx/user timeout | WRITE 事件和 timer | 连接就绪后 getsockopt | [hook.cc](../sylar/hook.cc#L252) |
## 为什么阻塞系统函数能非阻塞使用
- hook 替换系统调用入口，应用仍然调用 read/recv/connect/sleep 等熟悉接口。
- socket fd 被 FdManager 识别后设置为系统非阻塞，EAGAIN 和 EINPROGRESS 成为可调度事件。
- do_io 不让 OS 线程阻塞，而是把 READ/WRITE 事件注册到 IOManager 的 epoll。
- 当前 Fiber 调用 YieldToHold 让出执行权，Scheduler 可以继续运行其他 Fiber。
- IOManager::idle 在没有普通任务时进入 epoll_wait，同时把 Timer 的下次到期时间作为 timeout。
- 事件触发后，FdContext::triggerEvent 读取当初保存的 EventContext，再 schedule 原 Fiber 或 cb。
- Fiber 恢复时，它的独立栈和 ucontext 保留在 do_io 的调用现场，所以可以从 yield 后继续重试原系统调用。
- sleep/usleep/nanosleep 通过 Timer 生成回调，到期后同样进入 Scheduler，恢复效果与 fd 事件一致。
## 为什么时间到了或事件触发后能继续原来的调用
- EventContext 保存 scheduler、fiber、cb，这是事件恢复的最小闭包。
- FdContext 的 read/write 两个 EventContext 分别保存 READ 与 WRITE 等待者。
- Timer 回调和 fd 事件回调最终都进入 Scheduler::schedule。
- 恢复的是当初 yield 的 Fiber，不是重新执行新的函数。
- Fiber 的栈保存 do_io 或 sleep hook 的局部变量，因此 errno、timeout、cancelled 等状态能继续被判断。
- 应用代码看起来像同步阻塞，底层实际是异步事件驱动。
## 关键代码片段：do_io 的调度骨架
```cpp
// 摘要化展示，完整实现见 sylar/hook.cc
while (true) {
    ssize_t n = fun(fd, args...);
    if (n == -1 && errno == EINTR) continue;
    if (n == -1 && errno == EAGAIN) {
        IOManager::GetThis()->addEvent(fd, event);
        Fiber::YieldToHold();
        continue;
    }
    return n;
}
```
## 关键代码片段：事件恢复骨架
```cpp
// 摘要化展示，完整实现见 sylar/iomanager.cc
void FdContext::triggerEvent(Event event) {
    EventContext& ctx = getContext(event);
    if (ctx.cb) ctx.scheduler->schedule(&ctx.cb);
    else ctx.scheduler->schedule(&ctx.fiber);
    resetContext(ctx);
}
```
## 测试与验证命令
| 命令 | 证明点 |
|---|---|
| ./bin/test_iomanager | IOManager 事件注册和调度可用 |
| ./bin/test_hook | sleep/read 等 hook 行为可被协程调度 |
| ./bin/test_socket_with_iomanager | socket 与 IOManager 配合 |
| ./bin/test_fiber_state | Fiber 状态转换 |
| ./bin/test_fiber_extended | 协程扩展场景 |
## 面试官可能追问
1. 为什么 hook 后还要保留用户非阻塞语义？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
2. EAGAIN 为什么不是错误而是调度信号？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
3. IOManager::tickle 为什么需要 pipe？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
4. FdContext 同时注册 READ 和 WRITE 时如何避免覆盖？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
5. Timer 到期和 fd ready 同时发生时先处理谁？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
6. Fiber 栈保存了哪些调用现场？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
7. Scheduler 的 idle Fiber 为什么不能退出得太早？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
8. connect 超时如何避免事件晚到后误恢复？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
9. close fd 时如何处理已注册事件？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
10. 锁粒度如何避免 epoll 回调里长时间持锁？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
11. 为什么要区分 cb 和 fiber？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
12. 这套设计和线程池阻塞 IO 相比优势在哪里？
回答要点：从 hook 入口、FdCtx 状态、IOManager 事件、Scheduler 恢复和测试证据五步回答。
### 协程调度 IOManager hook 追源码讲解卡 001
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 1 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 002
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 2 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 003
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 3 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 004
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 4 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 005
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 5 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 006
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 6 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 007
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 7 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 008
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 8 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 009
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 9 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 010
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 10 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 011
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 11 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 012
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 12 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 013
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 13 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 014
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 14 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 015
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 15 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 016
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 16 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 017
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 17 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 018
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 18 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 019
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 19 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 020
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 20 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 021
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 21 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 022
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 22 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 023
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 23 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 024
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 24 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 025
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 25 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 026
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 26 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 027
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 27 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 028
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 28 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 029
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 29 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 030
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 30 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 031
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 31 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 032
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 32 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 033
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 33 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 034
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 34 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 035
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 35 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 036
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 36 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 037
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 37 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 038
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 38 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 039
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 39 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 040
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 40 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 041
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 41 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 042
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 42 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 043
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 43 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 044
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 44 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 045
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 45 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 046
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 46 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 047
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 47 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 048
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 48 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 049
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 49 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 050
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 50 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 051
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 51 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 052
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 52 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 053
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 53 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 054
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 54 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 055
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 55 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 056
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 56 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 057
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 57 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 058
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 58 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 059
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 59 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 060
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 60 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 061
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 61 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 062
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 62 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 063
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 63 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 064
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 64 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 065
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 65 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 066
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 66 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 067
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 67 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 068
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 68 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 069
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 69 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 070
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 70 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 071
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 71 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 072
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 72 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 073
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 73 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 074
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 74 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 075
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 75 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 076
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 76 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 077
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 77 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 078
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 78 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 079
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 79 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 080
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 80 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 081
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 81 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 082
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 82 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 083
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 83 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 084
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 84 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 085
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 85 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 086
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 86 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 087
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 87 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 088
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 88 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 089
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 89 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 090
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 90 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 091
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 91 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 092
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 92 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 093
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 93 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 094
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 94 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 095
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 95 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 096
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 96 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 097
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 97 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 098
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 98 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 099
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 99 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 100
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 100 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 101
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 101 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 102
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 102 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 103
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 103 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 104
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 104 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 105
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 105 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 106
源码定位：[Fiber::swapIn](../sylar/fiber.cc#L118)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 106 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 107
源码定位：[Fiber::YieldToHold](../sylar/fiber.cc#L195)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 107 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 108
源码定位：[Scheduler 类定义](../sylar/scheduler.h#L12)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 108 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 109
源码定位：[Scheduler::run](../sylar/scheduler.cc#L149)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 109 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 110
源码定位：[IOManager 类定义](../sylar/iomanager.h#L12)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 110 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 111
源码定位：[IOManager::addEvent](../sylar/iomanager.cc#L123)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 111 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 112
源码定位：[IOManager::idle](../sylar/iomanager.cc#L335)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 112 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 113
源码定位：[FdCtx](../sylar/fd_manager.h)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 113 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 114
源码定位：[FdManager::get](../sylar/fd_manager.cc#L78)
测试证据：[test_fiber_state](../tests/test_fiber_state.cc)
讲解重点：第 114 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 115
源码定位：[TimerManager::addTimer](../sylar/timer.cc#L116)
测试证据：[test_fiber_extended](../tests/test_fiber_extended.cc)
讲解重点：第 115 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 116
源码定位：[hook do_io](../sylar/hook.cc#L96)
测试证据：[test_iomanager](../tests/test_iomanager.cc)
讲解重点：第 116 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 117
源码定位：[connect_with_timeout](../sylar/hook.cc#L252)
测试证据：[test_hook](../tests/test_hook.cc)
讲解重点：第 117 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
### 协程调度 IOManager hook 追源码讲解卡 118
源码定位：[Fiber 类定义](../sylar/fiber.h#L13)
测试证据：[test_socket_with_iomanager](../tests/test_socket_with_iomanager.cc)
讲解重点：第 118 张卡片从调用入口、关键状态、异常路径、并发边界四个角度复盘 `协程调度 IOManager hook`。
成员关系：先找对象保存的状态，再找写状态的函数，最后看读取状态后触发的下游行为。
正确性判断：关注状态是否单调、资源是否归还、锁是否只保护内部容器、错误是否被转换成上层可理解的响应。
演示话术：面试时可以用这一点连接源码、测试和企业应用中的真实使用场景。
