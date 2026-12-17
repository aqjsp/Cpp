# C++ 进阶深度系列规划

> 这不是标题库，是系列 bible。每一篇都要有：一句话论点、问题链、L3/L4 深度、Linux 证据、失效边界。
>
> 写作流程和检查项见 `Skill/deep-tech-article/SKILL.md`。不要把它写成“八股答案合集”。
>
> 完整面试题母题库见 [`interview_question_bank.md`](interview_question_bank.md)：427 道题，15 类，按 A/B/C 频率分层。
>
> 文章选题池见 [`article_topic_pool.md`](article_topic_pool.md)：第 10 节 100 条优先写 + 扩展 140 条，共 240 个文章候选。100 不是上限。
>
> 标签：【已写·深度】已有深度文章，不要重复；【已写·基础】有专门的基础文章；【基础篇提及】只在综合篇里用一节/一段带过，没有单独文章；【相关】主题相近，但不等同于已写。

## 0. 先看这里

### 系列定位

- 读者：3 到 5 年 C++，准备大厂面试，或者正在写并发/基础架构代码的人。
- 目标：每篇解决一个“反直觉问题”，从现象走到机制、证明、边界和工程选择。
- 风格：面试现场/故障复盘 + 真实 Linux 证据 + 能复现的代码，不写“我觉得”。
- 长度：6000 到 9000 字；超过 9000 字或超过 5 个一级小节，拆篇。

### 每篇的硬标准

1. **一句话论点**：读者读完能带走的那句话。
2. **问题链**：每一节回答上一节留下的问题；不回答的问题删掉。
3. **L3/L4**：不只讲“是什么”，要讲“为什么成立”和“什么时候失效”。
4. **两个硬证据**：sanitizer、汇编/IR、调试器、strace/perf、标准/源码，至少两个。
5. **一个边界**：ABA、fence、线程退出、allocator 复用、平台差异等，至少写一个。
6. **图服务概念**：时间线/状态机/内存布局优先；不凑数，不乱放。
7. **标题具体**：至少一个对象/动作/数字/后果，不写机制名词目录；同批同句式不超过 3 个。
8. **面试频率**：主库至少 B 类；VTT、TBAA、launder 这类 C 类深水细节放番外，不作为面试主线。
9. **不写作者自检**：未做/推断/证据状态放给用户的交付说明，不写进文章。

### 不写什么

- 不写“XX 详解”“一文读懂”“深入理解 XX”这种文档标题。
- 不用“面试官问我”套 86 个标题；同批 12 个标题同句式不超过 3 个。
- 不把 C 类深水细节（VTT、TBAA、launder、placement new 生命周期）当面试主库。
- 不写 API 罗列、八股标准答案、没有证据的性能结论。
- 不重复已完成文章的基础：vtable 布局、严格别名基础、shared_ptr 控制块基础、无锁栈 CAS 基础。
- 不用 macOS 输出冒充 Linux；没有 Linux 就跑临时 GitHub Actions 分支，跑完删掉。
- 不把“用库”当结论；必须说明库解决哪一层、代价是什么。

## 1. 已完成（不要重复）

| 文章 | 核心论点 | 已经建立的边界 |
| --- | --- | --- |
| 【已写·深度】`类与对象/vtable与对象布局.md` | vptr/vtable 不是“虚函数表”四个字，是对象布局、thunk、RTTI、构造/析构 vtable 的组合 | 多继承 this 调整、虚继承 vbase/vcall、deleting destructor、ABI |
| 【已写·深度】`底层机制/严格别名与UB.md` | UB 不是“编译器玄学”，是 TBAA、生命周期、优化假设共同造成的 | `memcpy`/`bit_cast`/`launder`、signed overflow、UBSAN 的盲区 |
| 【已写·深度】`内存与资源/智能指针.md` | shared_ptr 的线程安全是“控制块安全”，不是“对象安全” | 强/弱计数、relaxed/acq_rel、make_shared、weak_ptr、循环引用 |
| 【已写·深度】`并发/无锁编程.md` | CAS 只保证一步；生命周期、回收、ABA、可见性各自独立 | pop 内部 `old->next` UAF、hazard/retire/scan、phase 1/2 TSan、fence 缺口 |
| 【已写·深度】`底层机制/RTTI与dynamic_cast.md` | dynamic_cast 慢在运行时图搜索，不在一次类型比较 | `vptr[-1]`/`vptr[-2]`、三种 RTTI 节点、`src2dst` 提示、菱形偏移、`-fno-rtti` 边界 |
| 【已写·深度】`底层机制/异常与栈展开.md` | throw 交给运行时；两阶段展开，landing pad 调析构，catch 在外层帧 | `__cxa_throw`、`_Unwind_RaiseException`、LSDA、`noexcept` terminate、rethrow/`exception_ptr` |
| 【已写·深度】`类与对象/构造与析构.md` | 构造四层：虚基类、直接基类、成员、函数体；析构是镜像 | 虚基类先构造后析构、`-Wreorder`、vptr 切换、构造抛异常、`new/delete` 顺序 |
| 【已写·深度】`并发/mutex与futex.md` | mutex 是用户态 0/1/2 状态 + futex 等待队列；无竞争 CAS，有竞争才睡 | CAS 0→1、状态 2、`FUTEX_WAIT_PRIVATE`/`FUTEX_WAKE_PRIVATE`、barging、PI/adaptive 边界 |
| 【已写·基础】`并发/线程与同步原语.md` | mutex/condition_variable/读写锁的 API 用法与合同 | `lock/unlock`、`lock_guard`、`unique_lock`、`wait` 谓词 |

新文章要和这八篇形成“下一层”，不要重新讲基础。

### 已有基础文章（不要重讲基础）

| 文章 | 覆盖主题 | 标签 |
| --- | --- | --- |
| `类与对象/继承、多态与虚函数.md` | vtable、虚函数调用、动态绑定基础 | 【已写·基础】 |
| `标准库/vector与失效规则.md` | vector 扩容、迭代器失效 | 【已写·基础】 |
| `内存与资源/智能指针.md` | unique_ptr、shared_ptr、weak_ptr、RAII | 【已写·基础】 |
| `现代C++/C++11-14-17特性地图.md` | 移动语义、lambda、optional、五法则 | 【已写·基础】 |
| `并发/原子与内存序.md` | atomic、内存序、mutex 基础 | 【已写·基础】 |

### 写前先查

- 虚函数、vtable、多继承、虚继承 → `类与对象/vtable与对象布局.md`【已写·深度】
- 严格别名、UB、`memcpy`、`launder`、signed overflow → `底层机制/严格别名与UB.md`【已写·深度】
- `shared_ptr`、`unique_ptr`、`weak_ptr`、RAII → `内存与资源/智能指针.md`【已写·深度】+ `内存与资源/智能指针.md`【已写·基础】
- 无锁栈、CAS、ABA、hazard pointer、fence → `并发/无锁编程.md`【已写·深度】
- RTTI、`dynamic_cast`、`type_info` → `底层机制/RTTI与dynamic_cast.md`【已写·深度】
- 异常、栈展开、landing pad、`noexcept` → `底层机制/异常与栈展开.md`【已写·深度】
- `vector` 扩容、迭代器失效 → `标准库/vector与失效规则.md`【已写·基础】
- `atomic`、内存序、`mutex` 基础 → `并发/原子与内存序.md`【已写·基础】
- 移动语义、lambda、`optional`、五法则 → `现代C++/C++11-14-17特性地图.md`【已写·基础】
- 虚函数调用基础 → `类与对象/继承、多态与虚函数.md`【已写·基础】
- 构造/析构顺序、虚基类顺序、vptr 切换 → `类与对象/构造与析构.md`【已写·深度】
- mutex、futex、竞争与唤醒 → `并发/mutex与futex.md`【已写·深度】

## 2. 系列地图

### 第一辑：对象、生命周期与 UB

1. 【已写·深度】`dynamic_cast` 与 RTTI：`type_info`、`__class_type_info`、跨虚继承的 cast
2. 【已写·深度】异常与栈展开：`.eh_frame`、landing pad、`noexcept`、析构顺序
3. 【已写·部分】对象生命周期：placement new、`launder`、`start_lifetime_as`、P0593（严格别名篇覆盖了部分）
4. 【已写·部分】虚继承与 ABI：vbase offset、VTT、construction vtable（vtable 篇已覆盖部分）

### 第二辑：所有权与资源

5. 【已写·基础】`unique_ptr` 与 deleter：空基类优化、类型擦除、数组特化（智能指针篇有基础）
6. `new/delete` 与 malloc：tcache、arena、brk/mmap、size class。
7. 【已写·部分】异常安全：RAII、copy-and-swap、strong guarantee、`move_if_noexcept`（异常篇/智能指针篇覆盖部分）
8. 自定义 allocator / 内存池：pmr、monotonic_buffer_resource、碎片。

### 第三辑：并发与内存模型

9. `std::mutex` 与 futex：无竞争 CAS、有竞争 FUTEX_WAIT/WAKE、等待队列。
10. `condition_variable`：wait 的原子 unlock+sleep、lost wakeup、spurious wakeup。
11. 【已写·基础】`std::atomic` 内存序：happens-before、release sequence、fence、litmus（并发与内存序篇有基础）
12. false sharing：缓存行、`alignas(64)`、perf cache-misses。
13. `thread_local`：TLS model、`__tls_get_addr`、线程退出析构。
14. 【已写·相关】无锁队列/环形缓冲：head/tail 分离、ABA、回收（无锁栈篇覆盖相近问题）

### 第四辑：STL、OS 与性能

15. 【已写·基础】`std::vector` 扩容：`_M_realloc_insert`、迭代器失效、`move_if_noexcept`（STL 与 vector 篇有基础）
16. `unordered_map` rehash：bucket 重建、节点稳定、迭代器失效。
17. `std::function`：类型擦除、manager/invoker、SBO、move-only。
18. `std::string` SSO：短字符串布局、COW 的历史。
19. `epoll` ET/LT：非阻塞读循环、EAGAIN、oneshot、惊群。
20. TCP TIME_WAIT/CLOSE_WAIT：`ss`、tcpdump、SO_REUSEADDR。
21. `perf` 与火焰图：CPU/off-CPU、cycles/instructions、cache miss。
22. 协程帧：`co_await` 局部变量、帧布局、对称转移。

## 3. 优先写的 8 篇（详细卡片）

### 3.1 `std::mutex` 与 futex

**标题钩子**

- 高频面试题 mutex，面试官问我线程阻塞在哪，我说在锁上，他让我 strace 一下
- 面试官问我 mutex 锁不住会怎样，我背了八股，他让我看 futex
- 无竞争不进内核，有竞争才睡：mutex 在 Linux 上到底做了什么

**一句话论点**

`std::mutex` 不是“一个锁变量”，是“用户态原子状态 + 内核 futex 等待队列”：无竞争时只在用户态 CAS，有竞争才进内核睡眠。

**问题链**

1. `lock()` 到底改了什么？为什么无竞争时 `strace` 看不到 syscall？
2. 有竞争时线程睡在哪？`futex(FUTEX_WAIT)` 做了什么？
3. `unlock()` 怎么唤醒？唤醒后怎么重新抢？公平吗？
4. 条件变量为什么必须和 mutex 一起用？
5. 自旋锁、mutex、读写锁怎么选？什么时候自旋更差？

**L3/L4 深度点**

- 无竞争路径：原子 CAS 改 state，不进入内核；`strace -c -f -e trace=futex` 应为 0 次。
- 有竞争路径：`FUTEX_WAIT_PRIVATE` 挂到等待队列，线程状态 S；`unlock` 用 `FUTEX_WAKE_PRIVATE` 唤醒。
- 唤醒后重新竞争；非公平可能导致饥饿；PI futex (`PTHREAD_PRIO_INHERIT`) 解决优先级反转。
- 边界：futex 是 Linux 特有；glibc 有自适应自旋；`PTHREAD_MUTEX_ADAPTIVE_NP`；不能跨平台。

**证据**

- `strace -f -e trace=futex`：无竞争 0 次；有竞争出现 WAIT/WAKE。
- `strace -c -f -e trace=futex`：调用次数。
- glibc 源码：`pthread_mutex_lock`、`lll_lock`、`futex_wait`。
- `/proc/<tid>/status` 的 `voluntary_ctxt_switches`。

**图**

- 无竞争 CAS 路径 vs 有竞争 futex 路径。
- 等待队列 + 唤醒时间线。

**依赖**

- 先读无锁栈篇的内存序；读者要懂 `atomic` 和 CAS。

### 3.2 `condition_variable`

**标题钩子**

- 面试官问我条件变量为什么会丢唤醒，我画了一条时间线
- condition_variable 为什么要传 mutex？我答完，面试官让我写个 lost wakeup
- 条件变量不是信号量：一次 notify 可能什么都没发生

**一句话论点**

`wait` 是“释放 mutex + 睡眠”的原子组合；谓词必须在锁内循环检查，`notify` 不是信号量。

**问题链**

1. `wait` 为什么要传 mutex？
2. 为什么 `wait` 要放在 `while`/谓词循环里？
3. `notify` 在 `wait` 之前发生会怎样？
4. 为什么会有 spurious wakeup？
5. `condition_variable` 和 semaphore 的区别？

**L3/L4 深度点**

- `wait` 原子地 unlock + futex wait；被唤醒后重新 lock。
- 谓词循环防 lost wakeup 和 spurious wakeup。
- lost wakeup 时间线：检查谓词 → notify → wait，通知丢失。
- 边界：`notify_one` 只唤醒一个；多个 waiter 要 `notify_all`；析构时不能有 waiter。

**证据**

- `strace -f -e trace=futex`：`FUTEX_WAIT_PRIVATE` / `FUTEX_WAKE_PRIVATE`。
- lost-wakeup demo：`wait_for` 超时，谓词已经为 true。
- 正确版：谓词循环 + `notify_one`，不会丢。

**图**

- lost wakeup 时间线。
- wait 的 unlock+sleep 原子窗口。

### 3.3 【已写·基础】`std::atomic` 内存序

**标题钩子**

- 我把 memory_order 背熟了，面试官让我画一条 happens-before 的边
- release/acquire 到底建立了什么？我答完，面试官让我跑 litmus
- seq_cst 比 acq_rel 多什么？不是“更安全”四个字

**一句话论点**

memory order 不是优化选项，是定义“谁看得到谁”的契约；release/acquire 建立边，relaxed 不建立。

**问题链**

1. release/acquire 到底建立了什么边？
2. 为什么 push 失败可以 relaxed，pop 失败要 acquire？
3. `seq_cst` 比 `acq_rel` 多什么？
4. fence 和 atomic operation 的区别？
5. x86/arm64 上分别落到什么指令？

**L3/L4 深度点**

- happens-before 图；release sequence；synchronizes-with。
- litmus：store-load、message passing。
- `seq_cst` fence 补 store-load 重排；hazard pointer 的 fence 缺口。
- 边界：x86 TSO 掩盖重排；arm64 暴露；编译器重排。

**证据**

- 汇编：`ldar/stlr/casal`、`lock cmpxchg`。
- litmus test 的允许/禁止结果。
- LLVM IR 的 `atomicrmw`/`load atomic` ordering。

**图**

- happens-before 边。
- store buffer / invalidation 时间线。

### 3.4 【已写·基础】`std::vector` 扩容

**标题钩子**

- vector 扩容时，面试官问我旧迭代器到底指向哪
- push_back 一次，为什么我的指针、引用、迭代器全变了
- vector 扩容为什么有时 move、有时 copy？不是看心情

**一句话论点**

vector 的连续内存 + 扩容搬移，决定了迭代器/指针/引用失效；异常安全取决于 move 是否 `noexcept`。

**问题链**

1. `push_back` 什么时候扩容？扩多少？
2. 旧迭代器为什么失效？指针呢？
3. 扩容时元素是 move 还是 copy？为什么？
4. `reserve` 能解决什么？不能解决什么？
5. 异常安全：strong guarantee 怎么保证？

**L3/L4 深度点**

- `_M_realloc_insert`：分配新块、搬移、析构旧元素、释放旧块。
- `move_if_noexcept`：move 可能抛异常时退回 copy，保证 strong guarantee。
- 迭代器/引用失效规则；`reserve` 只保证容量，不保证不搬移。
- 边界：allocator 传播、`shrink_to_fit` 非强制、`vector<bool>` 特化。

**证据**

- 打印元素地址、capacity、size。
- `_M_realloc_insert` 源码。
- 异常注入：move 抛异常 vs copy 抛异常。

**图**

- 扩容搬移时间线。
- 旧块/新块/迭代器失效。

### 3.5 `unordered_map` rehash

**标题钩子**

- unordered_map 扩容，为什么迭代器失效了，指针却没失效
- rehash 的时候，面试官问我节点到底搬没搬
- unordered_map 的 load factor，不是“越大越快”

**一句话论点**

unordered_map 的 bucket 数组会重建，但节点地址稳定；迭代器失效，指向元素的指针/引用仍有效。

**问题链**

1. rehash 什么时候发生？load factor 怎么算？
2. 为什么迭代器失效，而指针/引用不失效？
3. `erase` 会让哪些迭代器失效？
4. 为什么 `reserve` 能减少 rehash？
5. 哈希冲突/DoS 怎么处理？

**L3/L4 深度点**

- 节点式存储；bucket 数组指向节点；rehash 重建 bucket，节点不搬。
- 迭代器包含 bucket 位置；rehash 后失效；引用/指针仍指向节点。
- `erase` 只失效被删元素的迭代器；其他迭代器仍有效。
- 边界：libstdc++ vs libc++ 实现差异；`max_load_factor`；哈希质量。

**证据**

- 打印节点地址、bucket 地址、迭代器。
- `_M_rehash` 源码。
- ASAN/迭代器调试模式。

**图**

- bucket 数组 + 节点链。
- rehash 前后。

### 3.6 `std::function` 类型擦除

**标题钩子**

- std::function 存一个 lambda，面试官问我它到底存了什么
- 一个 lambda 有多大？std::function 为什么能装下
- std::function 的调用，比虚函数慢在哪

**一句话论点**

`std::function` 是类型擦除：manager（拷贝/销毁）+ invoker（调用）+ 存储（SBO 或堆）。

**问题链**

1. `std::function` 的 `sizeof` 是多少？小对象存在哪？
2. 捕获列表多大时会堆分配？
3. 为什么 `std::function` 要求可拷贝？move-only lambda 怎么办？
4. 调用开销在哪？和虚函数比？
5. 空 `std::function` 调用会怎样？

**L3/L4 深度点**

- 类型擦除三件套；SBO 阈值；堆分配。
- 调用是一次间接跳转；不能内联；和模板/虚函数对比。
- 边界：move-only 用 `std::move_only_function`；空调用抛 `bad_function_call`；捕获引用生命周期。

**证据**

- `sizeof(std::function<void()>)`、捕获大小、堆分配计数。
- libstdc++/libc++ 源码。
- 汇编看间接调用。

**图**

- std::function 对象布局。

### 3.7 `thread_local` / TLS

**标题钩子**

- thread_local 的变量，线程退出时到底谁析构
- 访问 thread_local 为什么要调用 __tls_get_addr
- 线程池里用 thread_local，为什么会留下脏数据

**一句话论点**

`thread_local` 不是全局变量加锁，是每个线程一份的 TLS；访问走 TLS model，析构由线程退出时的 TLS destructor 负责。

**问题链**

1. `thread_local` 存在哪？TLS 模型有哪些？
2. 访问 `thread_local` 为什么会调用 `__tls_get_addr`？
3. 线程退出时，`thread_local` 对象按什么顺序析构？
4. `dlopen` 的 `thread_local` 有什么坑？
5. `thread_local` 和 `pthread_key` 的区别？

**L3/L4 深度点**

- TLS models：initial-exec、local-exec、local-dynamic、general-dynamic。
- `__tls_get_addr`；static TLS vs dynamic TLS。
- destructor 顺序；`__cxa_thread_atexit`。
- 边界：dlopen/unload；TLS 泄漏；线程池复用。

**证据**

- `readelf -s` 的 TLS 符号。
- `objdump` 的 TLS 访问。
- `__tls_get_addr` 调用/`ltrace`。
- 线程退出析构顺序打印。

**图**

- TLS block + destructor 链。

### 3.8 `new/delete` 与 malloc

**标题钩子**

- new 一个对象，面试官问我内存到底从哪来
- malloc 为什么 free 了不还给操作系统
- 小对象和大对象，走的不是同一条 malloc 路径

**一句话论点**

`new` = `operator new` + 构造函数；`operator new` 最终走 malloc/allocator；malloc 用 tcache/arena/brk/mmap，大小决定路径。

**问题链**

1. `new` 和 `malloc` 的区别？
2. 小对象/大对象分别走哪条路径？
3. tcache/arena 是什么？为什么 free 不还给 OS？
4. 内存碎片怎么来的？
5. 自己写内存池，什么时候值得？

**L3/L4 深度点**

- `operator new` 可重载；`new[]`/delete；placement new。
- glibc malloc：tcache、fastbin、smallbin、largebin、mmap threshold、brk。
- `malloc_info`、`malloc_stats`、`strace brk/mmap`。
- 边界：overcommit、THP、arena 竞争、自定义 allocator。

**证据**

- `malloc_info`/`malloc_stats`。
- `strace -e brk,mmap,munmap`。
- `perf`/`ltrace`。
- glibc 源码。

**图**

- malloc 路径图。

## 4. 其余备选（简表）

| 标题钩子 | 核心 | 证据 | 边界 | 状态 |
| --- | --- | --- | --- | --- |
| unique_ptr 的 deleter 存哪 | 空基类优化、类型擦除、数组特化 | `sizeof`、汇编 | 自定义 deleter 大小 | 【已写·基础】智能指针篇 |
| 自定义内存池为什么比 malloc 快 | tcache/arena、size class、碎片 | `malloc_info`、benchmark | 线程安全、碎片 | 【未写】 |
| std::string 的 SSO 边界 | SSO、heap threshold、COW | `sizeof`、地址、源码 | libc++ vs libstdc++ | 【未写】 |
| epoll ET 为什么会漏连接 | 非阻塞读循环、EAGAIN、oneshot | `strace epoll_wait`、tcpdump | 惊群、水平触发 | 【未写】 |
| TCP TIME_WAIT 为什么堆在服务器 | 四次挥手、2MSL、SO_REUSEADDR | `ss`、tcpdump | RST、长连接 | 【未写】 |
| 两个线程各加各的变量为什么更慢 | false sharing、缓存行 | `perf`、`alignas(64)` | NUMA、缓存行大小 | 【未写】 |
| perf 说 CPU 不高但系统很慢 | off-CPU、IO wait、调度 | `perf stat/record`、火焰图 | 采样偏差 | 【未写】 |
| 协程的局部变量存在哪 | 协程帧、`co_await`、对称转移 | 汇编、`-fdump` | 生命周期、allocator | 【未写】 |
| 无锁队列的 head/tail 为什么要分开 | false sharing、CAS、回收 | benchmark、perf | ABA、回收 | 【已写·相关】无锁栈篇 |
| LRU 为什么需要哈希表 + 双向链表 | O(1)、顺序、并发 | 代码、benchmark | 锁、并发 LRU | 【未写】 |

## 5. 发布顺序

第一批（先把并发线打穿）：

1. `std::mutex` 与 futex
2. `condition_variable`
3. `std::atomic` 内存序
4. false sharing

第二批（STL 线）：

5. `std::vector` 扩容
6. `unordered_map` rehash
7. `std::function`
8. `std::string` SSO

第三批（OS/性能线）：

9. `thread_local`
10. `new/delete` 与 malloc
11. `epoll` ET/LT
12. `perf` 与火焰图

第四批（补完对象模型/算法）：

13. `dynamic_cast`/RTTI
14. 异常与栈展开
15. 无锁队列/环形缓冲
16. 协程帧

## 6. 每篇的统一结构

```
标题（钩子，不复述正文）
开头：线上面试/故障/反直觉现象
一、先把代码/方案写出来
二、第一个坑（由追问引出）
三、第二个坑（更深或换维度）
四、修法/机制 + 证据
五、边界/工程选择
结尾：具体场景 + 2 到 3 个判断 + 3 个下次会先问的问题
代码附录
```

要求：

- 5 个一级小节，MECE；每节开头桥接、结尾抛下一问。
- 每个时间线/状态机/内存布局/对比，至少一张图或文本时间线。
- 每篇至少两个硬证据、一个边界。
- 结尾不逐条复述问答，不用“如果重来/出门之后”。

## 7. 证据规范

- 并发/内存实验以 Linux 为目标；不拿 macOS 输出冒充 Linux。
- 实测写实测：命令、环境（Ubuntu/clang/g++/libc）、关键输出、行号。
- 推断写推断：说明依据和未验证部分；不要把推断写成实测。
- 标准/源码引条款/文件/函数/版本；行号和附录代码对齐。
- 没有本地 Linux：用临时 GitHub Actions `ubuntu-latest` 分支跑，结果提交回分支，读完删分支；不要把 CI 文件留在主分支。
- 性能结论必须有 benchmark 方法/数字；没有就写“经验判断”。

## 8. 去重与反模式

- 不重复 vtable 布局、严格别名基础、shared_ptr 控制块基础、无锁栈 CAS 基础。
- 每篇必须有一个“上一句看起来对、下一句被推翻”的点。
- 不写“作者没做/推断/证据状态”的作者自检；这些放给用户的交付说明。
- 不写“XX 详解/一文读懂/深入理解 XX”。
- 不写线下面试的笔、白板、站起来、走出面试间。
- 不写“本文/这篇讲什么”“上篇/下篇”“和某篇的关系”这类作者向说明；正文直接从场景开始。
- 不写仓库结构、文件路径、目录说明；这些只放在 meta 文档里。
- 面试对话统一用引用块：每句一行，`> 面试官：...` / `> 他：...`，中间空行分隔；不要写成“面试官先问：……”“他答：……”的行内形式。
- 不堆连续图；图跟着概念走。
- 不用敏感/绝对化词：最、第一、一定、永远、保证、唯一、死、崩、绝对、必然。

## 9. 维护规则

- 每写完一篇，更新本文的“已完成”表和下一篇的状态。
- 每篇发布前跑 `Skill/deep-tech-article/scripts/check_article.py`；批量标题库跑 `check_titles.py`。
- 系列术语、人物、已写主题保持一致；下一篇开头可以回调上一篇，但不要大段复述。
- 文章默认不 commit/push；用户说“提交”再提交。

## 10. 标题体检与可写标题库

### 先说问题

原来的 100 个标题里：

- 86 个用了“面试官问我”；
- 27 个用了“我答完”；
- 36 个用了“他让我看”；
- 12 个用了“我卡在”；
- 11 个用了“我画了一张图”。

这不是标题库，是一个句式套了 86 遍。读者刷到第 3 条就知道下一句长什么样，信息流里不会停。

更麻烦的是“抽象”。`vbase offset`、VTT、`launder`、TBAA 这些词对编译器工程师很具体，对准备面试的读者只是“又一个名词”。标题只给机制名，读者不知道这件事跟他有什么关系。

标题要写的不是“这个机制是什么”，是“我在什么地方被它咬了一口”：

- 具体对象：哪个指针、哪块内存、哪条 SQL、哪个连接；
- 我以为对的地方：我做了什么判断；
- 实际后果：偏了 16 字节、慢了 3 倍、RSS 没降、连接漏了；
- 证据：ASAN、perf、strace、汇编、源码、EXPLAIN。

一句话公式：

> 具体动作 + 我以为对 + 实际后果 + 证据/边界

反例和改法：

| 抽象标题 | 具体标题 |
| --- | --- |
| 面试官问我虚继承的 vbase offset 在哪 | 同一个 Base 子对象，两个指针差 32 字节，我画完 VTT 才敢改代码 |
| placement new 之后，原对象什么时候算结束 | 同一块内存 placement new 两次，析构函数跑了两遍，ASAN 没报 |
| 面试官问我 launder 到底洗了什么 | placement new 之后没加 launder，编译器还拿着旧指针 |
| 面试官问我 memcpy 为什么能绕过严格别名 | memcpy 完字段还是被优化掉，我才知道 TBAA 不看你 memcpy |
| 面试官问我 vector 扩容为什么有时 move 有时 copy | vector 扩容没调我的移动构造，因为少了 noexcept |
| 面试官问我 TCP 四次挥手为什么多一次 | 服务端 CLOSE_WAIT 堆了 1 万，四次挥手少了一次 |
| 面试官问我 MVCC 的 Read View 什么时候创建 | 同一个事务两次查，结果不一样，Read View 什么时候建 |
| 面试官问我为什么用 B+ 树不用 B 树 | B+ 树三层能放多少行，为什么 2000 万行只查 3 页 |

### 标题库的硬规则

- 同一种句式，在 12 个标题里不超过 3 个；“面试官问我”在全库不超过 10 个。
- 每个标题至少有一个具体名词、动作、数字或后果，不能只有机制名。
- 标题可以抽象，但正文必须能落到一个具体 bug、输出或对比；落不到就换题。
- 标题不写“XX 详解”“一文读懂”“深入理解 XX”。
- 标题不用冒号，不用敏感/绝对化词。
- 标题里的承诺，正文要能兑现；兑现不了就改标题，不要编。

### 标题加工（参考已发文章）

已经发过的标题里，比较能让人停一下的是这几种：

- `面试官问我一个虚函数调用发生了什么，我把内存图拆开了`
- `高频面试题 - 无锁栈，面试官问我 pop 完能不能 delete，我说能，他让我回去跑 ASAN`
- `我把 shared_ptr 背熟了，面试官问我它线程安全吗`
- `throw 一个异常，面试官问我栈上对象怎么析构，我卡在 landing pad`

共同点不是“面试官”三个字，而是：

- 有一个具体的人（面试官/我）；
- 有一个具体问题；
- 有一个错误判断或半懂不懂的回答；
- 有一个后果或动作（跑 ASAN、画图、卡在 landing pad）；
- 读者想知道“后来呢”。

所以标题不要写成知识点目录，也不要 100 条都套同一个句式。按 5 种钩子轮换：

- 对话翻车：`面试官问我两次握手行不行，我画完状态机他才点头`
- 数字反差：`一条 SQL 回表 100 次，覆盖索引把它降到 0`
- 故障复盘：`服务端 CLOSE_WAIT 堆了 1 万，四次挥手少了一次`
- 反常识：`慢启动不是慢，是 cwnd 从 10 开始`
- 自嘲/对号入座：`我把深拷贝写成 memcpy，指针成员在析构时被释放了两次`

### 面试频率门槛

写标题前先过一遍频率，不要拿编译器/ABI 的深水细节当面试题：

- **A 高频**：面试官会直接问，或者项目里一定会踩；主库优先。
- **B 中频**：岗位相关，或者资深面试会追问；可以写，但不要占满。
- **C 深水**：编译器/ABI/内核实现细节，面试基本问不到；放深水区，不作为面试题。

上一版的问题就是把 C 类当成了主库：VTT、TBAA、launder、placement new 生命周期，这些写深了有价值，但不是面试主线。主库先保证 A/B。

> 标题后的标签只表示状态：`已写·基础` = 有专门基础文章；`基础篇提及` = 只在综合篇里带过，没有单独文章；`相关` = 主题相近，不等同于已写。标签不影响标题本身。

> 这 100 条是待写标题，不在标题上打状态；写没写过看第 1 节的“已完成”“已有基础文章”“写前先查”。标题本身只负责吸引读者。

### C++ 语言与对象模型（A 高频）

1. 面试官让我从基类开始画构造顺序，我把虚基类画反了
2. 我把深拷贝写成 `memcpy`，指针成员在析构时被释放了两次
3. `a = a` 之后我的数组没了，才知道赋值运算符要判自赋值
4. 把派生类传给 `Base` 形参，我在函数里改丢了三个字段
5. `std::move` 之后我又读了原对象，面试官让我看标准
6. `std::forward` 少写一层，我的右值变成了左值
7. 返回局部对象时加了 `std::move`，RVO 被我亲手关掉
8. `unique_ptr` 多了一个 deleter，`sizeof` 从 8 变 16
9. `std::function` 装一个小 lambda，为什么还是去了堆
10. `std::string` 的 SSO 边界，我靠打印地址才画清楚
11. lambda 按引用捕获临时变量，回调执行时对象已经没了
12. `constexpr` 和 `consteval` 差一个关键字，编译期行为完全不同

### C++ STL、内存与并发（A/B）

13. `push_back` 一次，我的指针、引用、迭代器全失效了
14. `unordered_map` rehash 后迭代器失效，指向元素的指针却还能用
15. `map` 一个节点比 `pair` 大多少，红黑树的颜色位藏在哪
16. `deque` 两端插入 O(1)，中间那块 map 到底存了什么
17. `free` 之后 RSS 没降，面试官让我看 arena
18. `new` 一个 16 字节对象，glibc 实际给了 32 字节
19. 我加了一层内存池，QPS 没涨，syscall 少了
20. `tcache` 只有 7 个槽，第 8 次 `free` 去了哪
21. 两个线程各加各的变量反而更慢，面试官让我看缓存行
22. `alignas(64)` 治好了 false sharing，内存也涨了
23. 无竞争时 strace 看不到 futex，mutex 到底在哪睡
24. 有竞争才进内核，futex 把线程挂到了哪
25. `notify` 先到、`wait` 后到，我的线程睡到了超时
26. `notify_one` 只醒一个，另一个 waiter 为什么一直睡
27. `release/acquire` 写对了，litmus 还是允许看到 0
28. `store` 在前、`load` 在后，另一个线程为什么还看到旧值
29. `seq_cst` 多了一条 fence，store-load 重排被挡住
30. 用 `atomic_flag` 当锁，两个线程同时进了临界区
31. `head/tail` 放同一个缓存行，无锁队列比 mutex 还慢
32. ABA 不是 UAF，但我的 `pop` 两个都踩了
33. hazard pointer 修好 UAF，TSan 又报了 ABA
34. 线程退出时 `thread_local` 没析构，第二次复用了脏数据
35. `co_await` 之后栈没了，协程帧把局部变量搬去了哪
36. `co_await` 挂起后栈帧还在，协程帧和栈谁持有谁

### 操作系统与 Linux（A/B）

37. `malloc` 1GB 立刻返回，面试官问我物理页在哪
38. 首次写这块内存，page fault 到底缺了哪一页
39. `read` 拷贝了两次，`mmap` 只省了一次，为什么还更快
40. 进程切换一次，页表和 TLB 各动了什么
41. 两个线程各跑 50ms，CFS 的 vruntime 为什么不一样
42. 线程栈 8MB，开 1000 个线程为什么先 OOM
43. `fork` 之后没写内存，RSS 为什么翻倍
44. 1 万个连接，`select` 每次都要把 fd 集合拷进内核
45. `epoll ET` 漏了一个连接，因为 `read` 没读到 `EAGAIN`
46. epoll 惊群，一次事件唤醒 8 个 worker，只有一个抢到
47. `sendfile` 零拷贝，DMA 和 CPU 各拷贝了几次
48. page cache 涨到 80%，我的进程被 OOM 了
49. OOM killer 先杀了我的进程，因为 `oom_score` 算错了
50. 线程池里的线程不退，pthread 卡在 futex

### 计算机网络（A/B）

51. 面试官问我两次握手行不行，我画完状态机他才点头
52. 服务端 CLOSE_WAIT 堆了 1 万，四次挥手少了一次
53. 服务器 6 万个 TIME_WAIT，调大 `somaxconn` 没用
54. CLOSE_WAIT 不降，不是内核参数，是代码没 close
55. 40ms 延迟不是网络，是 Nagle 撞上了延迟 ACK
56. 两个包粘在一起，不是 TCP 的错，是我没定边界
57. 发送窗口 64KB，吞吐只有 1MB/s，瓶颈在哪
58. 慢启动不是慢，是 cwnd 从 10 开始
59. HTTP/2 多路复用了，为什么我的首屏没变快
60. QUIC 解决了队头阻塞，迁到 HTTP/3 还是慢
61. TLS 1.3 一次 RTT，为什么我的首包还是慢
62. DNS 用 UDP，超过 512 字节怎么办
63. NAT 后面的服务端，为什么收不到外网连接
64. 用 UDP 做文件传输，我补了 200 行重传逻辑

### 数据库与存储（A）

65. 面试官问我 B+ 树三层能放多少行，我算完他让我看页分裂
66. 一条 SQL 回表 100 次，覆盖索引把它降到 0
67. 联合索引 `(a,b,c)`，`where b=1` 为什么用不上
68. 索引明明建了，EXPLAIN 还是全表扫
69. RR 下幻读还在，MVCC 只解决了一部分
70. 同一个事务两次查结果不一样，ReadView 什么时候建
71. redo 管持久化，undo 管回滚，2PC 在等什么
72. binlog 写完、redo 没提交，异常退出后怎么恢复
73. 只更新一行，为什么锁住了整个间隙
74. insert 被 gap lock 挡住，RR 到底锁了哪段
75. 两个 update 互相等待，innodb_status 里看哪一行
76. Redis 单线程 10 万 QPS，慢查询卡在哪
77. AOF everysec，会丢 1 秒还是 2 秒
78. 缓存穿透打穿 DB，布隆过滤器误判了 1%
79. 锁过期了业务没跑完，watchdog 续的是哪把锁
80. Redis Cluster 16384 个槽，为什么不是 65536
81. 先删缓存还是先写库，延迟双删删了几次
82. 分库分表后 join 没了，我把查询拆成了 3 次
83. 一条 SQL 从连接器到引擎，经过几次网络和磁盘

### 性能、调试与分布式（B）

84. CPU 100%，面试官问我 perf top 头一行是谁
85. IPC 只有 0.3，cycles 和 instructions 差在哪
86. cache miss 30%，perf record 指到了同一行
87. strace 把程序拖慢 10 倍，ptrace 每次 syscall 停两次
88. core 里没有我的栈，backtrace 断在 malloc
89. TSan 报的 race，可能是锁外读，不是数据竞争
90. ASAN 的 redzone 抓越界读，use-after-free 要看 quarantine
91. UBSAN 没报，不代表没有 UB，严格别名它抓不到
92. 线程互相等待时 gdb 怎么找持有锁的线程
93. printf 首次调用为什么慢，PLT 跳了几次
94. LRU 用哈希表+链表，为什么并发下还要加锁
95. 一致性哈希加 1000 个虚拟节点，数据还是倾斜
96. 布隆过滤器说存在，DB 里没有，误判率怎么算
97. 令牌桶允许突发，漏桶不允许，限流选哪个
98. UUID 做 MySQL 主键，写入慢了 3 倍
99. Raft 选举超时固定 150ms，为什么一直选不出 leader
100. 2PC 卡在 prepare，TCC 多了一步补偿

### C++ 深水区（C，不作为面试题）

这些不是不能写，而是不适合当面试主线。面试官大概率不会问；写了也容易变成“编译器实现细节展示”。放在番外或专题里。

C1. VTT 和 construction vtable：构造函数里的 vptr 指向哪
C2. placement new 之后，原对象的生命周期什么时候结束
C3. memcpy 为什么能绕过严格别名，TBAA 在看什么
C4. signed overflow 为什么能让编译器删掉循环
C5. launder 到底洗了什么
C6. landing pad 和 LSDA：catch 的地址怎么进表

## 11. 完整面试题母题库

`interview_question_bank.md` 是母题库，不是文章标题库。文章候选见 `make_great.md` 第 10 节（100 条优先写）和 `article_topic_pool.md`（140 条扩展），合计 240 条。

- 427 道题，15 类：C++ 基础、对象模型、现代 C++、智能指针/异常、STL、内存/UB、并发、操作系统、网络、MySQL、Redis、分布式、性能调试、算法手撕、C++ 深水区。
- 来源是 2026 年公开面经/题库/GitHub 面试仓库的主题分布，题目按主题重写，不是逐条搬运。
- 用法：先从母题库挑 A/B 类，再按第 10 节的标题规则写成文章；C 类只做番外，不作为面试主线。
- 频率只是写作排序，不是公司出题承诺；同一道题在不同岗位的权重会变。
