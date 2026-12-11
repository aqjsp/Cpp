# C++ / 后端 面试题母题库

> 这份是“母题库”，不是文章标题库。文章标题只从里面挑 A/B 类，挑完还要过证据和边界。
>
> 来源：2026 年公开面经、题库和 GitHub 面试仓库的主题分布；题目按主题去重后用我自己的话重写，不是逐条搬运。
>
> 频率：**A** 高频必问，**B** 中频/岗位相关，**C** 深水（面试基本不问，放最后）。组内也有差异：模板元编程、DMA/缓存一致性、MTU/分片这类偏 B；VTT、TBAA、launder 这类放 C。
>
> 这是内部提纲；发布成文章时，标题和正文按 skill 的敏感词规则替换。

## 1. C++ 基础与关键字（A）

- 指针和引用的区别，什么时候用引用、什么时候用指针
- `sizeof` 和 `strlen` 的区别，数组退化成指针后 `sizeof` 变什么
- `const` 的几种用法：修饰变量、指针、引用、成员函数、返回值
- `const` 成员函数里为什么不能改成员，`mutable` 解决什么
- `static` 修饰局部变量、全局变量、成员变量、成员函数分别是什么语义
- `static` 成员函数能不能是虚函数，为什么
- `volatile` 在 C++ 里解决什么，不解决什么
- `inline` 的作用，和内联展开是不是一回事
- 宏、`constexpr`、`inline` 三者的区别
- `extern "C"` 解决什么问题，C++ 函数名为什么需要 mangling
- `struct` 和 `class` 的区别，默认访问权限和默认继承
- 重载、重写、隐藏的区别
- 函数重载怎么实现，返回值类型能不能作为重载依据
- 默认参数、函数指针、回调里的坑
- 四种类型转换：`static_cast`、`dynamic_cast`、`const_cast`、`reinterpret_cast`
- `dynamic_cast` 为什么比 `static_cast` 慢，RTTI 查了什么
- `typeid` 的静态类型和动态类型，空指针 `typeid` 会怎样
- 内存对齐是什么，`#pragma pack` 和 `alignas` 怎么用
- 空类 `sizeof` 为什么是 1，加虚函数后变多少
- `this` 指针是什么，`const` 成员函数里的 `this` 类型
- 野指针、悬空指针、内存泄漏的区别
- `new/delete` 和 `malloc/free` 的区别
- `delete` 和 `delete[]` 混用会怎样
- `placement new` 是什么，什么时候用
- 深拷贝和浅拷贝，默认拷贝构造做了什么
- 赋值运算符为什么要处理自赋值
- 三法则、五法则、零法则
- 移动构造和移动赋值什么时候被调用
- `noexcept` 对移动语义和容器扩容的影响
- `explicit` 防止什么隐式转换
- `friend` 的作用，友元是否破坏封装
- 静态多态和动态多态的区别
- 编译期多态和运行期多态各有哪些实现
- 对象生命周期从什么时候开始，到什么时候结束
- 栈、堆、静态存储区、只读段分别放什么

## 2. 面向对象与对象模型（A）

- C++ 面向对象的三大特性，分别怎么实现
- 多态是怎么实现的，虚函数表在其中的位置
- 虚函数表是每个对象一份还是每个类一份
- 虚表指针 `vptr` 在对象里的位置，什么时候初始化
- 虚函数表存放在哪个内存区域
- 构造函数能不能是虚函数，为什么
- 析构函数为什么要声明为虚函数
- 基类析构函数不是虚函数，`delete base_ptr` 会发生什么
- 构造函数里调用虚函数会触发多态吗
- 析构函数里调用虚函数会触发多态吗
- 纯虚函数和抽象类，接口类为什么需要虚析构
- 多重继承下 `this` 指针怎么调整
- 多重继承的虚函数表怎么布局
- 菱形继承的问题，虚继承怎么解决
- 虚继承的 `vbase offset`、VTT、construction vtable（C）
- 对象切片是什么，哪些场景会切片
- 派生类指针转基类指针、基类指针转派生类指针分别怎么调
- `static_cast` 向下转型什么时候是未定义行为
- `dynamic_cast` 失败时指针和引用分别怎样
- RTTI 节点 `type_info` 里有什么
- 空基类优化是什么，什么时候生效
- 成员初始化顺序由什么决定，和初始化列表顺序有关吗
- 构造函数初始化列表和函数体赋值有什么区别
- 拷贝构造函数什么时候被调用
- 临时对象什么时候产生、什么时候销毁
- RVO/NRVO 是什么，为什么能省拷贝
- 返回局部对象时 `std::move` 为什么可能更慢
- `public`/`protected`/`private` 继承的区别
- 组合和继承怎么选
- 多态对象比普通对象多多少字节

## 3. 现代 C++（A/B）

- 左值、右值、将亡值怎么区分
- 右值引用解决什么问题
- `std::move` 到底做了什么，它真的移动了吗
- 移动之后原对象还能不能用，标准怎么规定
- `std::forward` 和 `std::move` 的区别
- 引用折叠规则，完美转发怎么保留值类别
- 移动语义省掉了哪一次拷贝
- RVO、NRVO、复制省略分别在什么标准里
- `auto` 的类型推导规则，什么时候会丢掉引用和 `const`
- `decltype` 和 `auto` 的推导差异
- lambda 的捕获方式，引用捕获的生命周期风险
- lambda 底层是什么，捕获列表存在哪
- `std::function` 的类型擦除、SBO、堆分配
- `constexpr`、`consteval`、`constinit` 的区别
- 模板特化和偏特化
- 可变参数模板和折叠表达式
- SFINAE 是什么，`enable_if` 怎么用
- C++20 concepts 解决了什么
- `type_traits` 常见用法
- CRTP 是什么，解决静态多态
- 编译期计算和运行期计算的边界
- 结构化绑定
- `std::optional`、`std::variant`、`std::any` 的区别
- `std::string_view` 的生命周期风险
- `std::span` 解决什么问题
- 统一初始化 `{}` 和 `()` 的区别
- `nullptr` 和 `NULL` 的区别
- `enum class` 和普通枚举的区别
- `override`、`final` 的作用
- `=default`、`=delete` 的使用场景

## 4. 智能指针、RAII 与异常（A）

- `unique_ptr`、`shared_ptr`、`weak_ptr` 分别解决什么问题
- `shared_ptr` 的控制块里有什么
- `shared_ptr` 的引用计数为什么线程安全，对象本身安全吗
- `shared_ptr` 循环引用怎么产生，`weak_ptr` 怎么破
- `make_shared` 和 `shared_ptr(new T)` 的区别
- `unique_ptr` 的 deleter 存在哪，为什么 `sizeof` 会变
- `unique_ptr` 支持数组吗，`unique_ptr<T[]>` 怎么释放
- `weak_ptr::lock` 的原子性，什么时候返回空
- `shared_ptr` 的别名构造函数
- `enable_shared_from_this` 解决什么问题
- 自定义 deleter 怎么写，什么时候需要
- RAII 是什么，为什么是 C++ 资源管理的核心
- `lock_guard`、`unique_lock`、`scoped_lock` 的区别
- 异常安全的三个级别：基本保证、强保证、不抛保证
- 异常传播和栈展开的过程
- `noexcept` 的语义，违反后发生什么
- 析构函数里抛异常会怎样
- `catch` 的顺序、按值捕获的切片
- `throw;` 和 `throw e;` 的区别
- `std::exception_ptr` 怎么跨线程保存异常
- 异常和错误码怎么选
- 构造函数失败怎么报错
- 资源泄漏怎么排查
- 智能指针的性能开销
- `auto_ptr` 为什么被废弃

## 5. STL 容器、算法与迭代器（A）

- `vector` 的扩容机制，为什么通常按倍数扩
- `vector` 扩容时旧迭代器、指针、引用为什么失效
- `reserve` 和 `resize` 的区别
- `shrink_to_fit` 是否强制释放内存
- `vector<bool>` 为什么是特化
- `deque` 的底层结构，为什么两端插入 O(1)
- `list` 和 `forward_list` 的区别
- `map` 和 `unordered_map` 的区别
- `map` 为什么用红黑树，不用 AVL 树
- `unordered_map` 的哈希冲突怎么解决
- `unordered_map` rehash 时迭代器为什么失效、指针为什么可能不失效
- 负载因子和 `max_load_factor`
- `map` 一个节点比 `pair` 多存了什么
- `set`、`multiset`、`map`、`multimap` 的区别
- `priority_queue` 的底层结构，怎么自定义比较
- 堆的插入、删除、建堆复杂度
- `std::string` 的 SSO，短字符串存在哪
- `std::string` 的 COW 历史
- `string_view` 和 `string` 的区别
- 迭代器的五种分类
- 哪些操作会让迭代器失效
- `std::sort` 的底层算法，为什么不是纯快排
- `stable_sort` 的稳定性怎么保证
- `nth_element` 的用途
- `lower_bound` 和 `upper_bound` 的区别
- `std::find` 和 `binary_search` 的复杂度
- allocator 的作用，为什么容器要带 allocator
- STL 容器是线程安全的吗
- 容器选型：vector/list/deque/map/unordered_map
- 手写 LRU 需要哪些数据结构

## 6. 内存管理、分配器与 UB（A/B/C）

- 栈和堆的区别，栈溢出怎么发生
- `new` 的完整过程：分配内存 + 构造
- `operator new` 和 `malloc` 的关系
- glibc malloc 的 tcache、fastbin、smallbin、largebin
- 为什么 `free` 之后 RSS 不一定下降
- 内存池解决什么问题，代价是什么
- 内存碎片怎么产生，怎么减少
- 结构体大小怎么算，对齐规则
- 空类、继承、虚继承下的对象大小
- 严格别名是什么，编译器怎么利用它优化
- `memcpy` 和 `memmove` 的区别
- `reinterpret_cast` 什么时候会踩严格别名
- signed overflow 为什么是 UB
- UB 为什么会让编译器删掉整个循环
- `launder` 解决什么问题（C）
- `start_lifetime_as` 解决什么问题（C）
- placement new 之后原对象的生命周期什么时候结束（C）
- 对象生命周期和存储期的区别
- 内存泄漏、野指针、悬空指针、double free
- use-after-free 和 buffer overflow 怎么用 ASAN 抓
- Valgrind 和 ASAN 的区别
- 自定义 allocator 怎么写
- `pmr` 和 `monotonic_buffer_resource`
- 大对象和小对象分配路径
- 内存屏障和编译器屏障的区别

## 7. 并发、线程与内存模型（A）

- 进程、线程、协程的区别
- `std::thread` 的创建、join、detach
- `mutex` 的底层实现，无竞争时做了什么
- `lock_guard`、`unique_lock`、`scoped_lock` 的区别
- `condition_variable` 为什么要和 mutex 一起用
- 条件变量的虚假唤醒和 lost wakeup
- 为什么 `wait` 要放在谓词循环里
- `notify_one` 和 `notify_all` 的区别
- 死锁的四个条件，怎么避免
- 自旋锁、互斥锁、读写锁怎么选
- 信号量和条件变量的区别
- `atomic` 的底层实现
- 内存序：`relaxed`、`acquire`、`release`、`acq_rel`、`seq_cst`
- happens-before 和 synchronizes-with
- release/acquire 建立了什么边
- `seq_cst` 比 `acq_rel` 多什么
- `atomic_thread_fence` 什么时候需要
- CAS 是什么，ABA 怎么产生
- 无锁队列的 head/tail 为什么要分开
- hazard pointer 解决什么问题，不解决什么
- false sharing 怎么产生，`alignas(64)` 怎么救
- `thread_local` 的 TLS model 和析构
- 线程池怎么设计，任务队列怎么选
- 生产者消费者怎么写
- 线程安全单例怎么写
- 多线程程序怎么调试
- TSan 报的 race 都是真的吗
- 协程的栈和帧存在哪
- `co_await` 挂起后局部变量还在吗

## 8. 操作系统与 Linux（A/B）

- 进程和线程的区别，线程共享哪些资源
- 进程有哪些状态，状态怎么迁移
- 上下文切换到底切换了什么
- 进程调度算法，CFS 的 vruntime
- 进程间通信：管道、消息队列、共享内存、信号、信号量、socket
- 用户态和内核态，系统调用怎么进入内核
- 中断、异常、系统调用的区别
- 中断上下文为什么不能睡眠
- 虚拟内存解决了什么问题
- 页表、多级页表、TLB
- page fault 的完整处理流程
- `mmap` 和 `read/write` 的区别
- `fork` 的写时复制
- `exec` 做了什么
- 堆和栈的生长方向，栈大小怎么限制
- `malloc` 什么时候用 `brk`，什么时候用 `mmap`
- 文件系统和 inode
- IO 模型：阻塞、非阻塞、IO 多路复用、异步 IO
- `select`、`poll`、`epoll` 的区别
- epoll 的 ET 和 LT
- epoll 惊群怎么解决
- 零拷贝：`sendfile`、`splice`、DMA
- page cache 什么时候回收
- OOM killer 怎么选进程
- 栈溢出和内存越界怎么排查
- Linux 常用命令：top、ps、ss、lsof、strace、perf
- 容器和虚拟机的区别
- namespace 和 cgroup 怎么隔离资源
- 线程栈默认多大，怎么改
- 信号处理函数有什么限制
- 定时器怎么实现
- DMA 和缓存一致性
- 内存屏障在驱动里的作用

## 9. 计算机网络（A/B）

- OSI 七层和 TCP/IP 四层
- TCP 和 UDP 的区别，怎么选
- TCP 三次握手，为什么不是两次
- TCP 四次挥手，为什么多一次
- TIME_WAIT 的作用，服务端大量 TIME_WAIT 怎么处理
- CLOSE_WAIT 大量堆积说明什么
- 滑动窗口和拥塞窗口的区别
- 慢启动、拥塞避免、快重传、快恢复
- Nagle 和延迟 ACK 为什么会打架
- TCP 粘包怎么解决
- TCP 保活机制
- SYN flood 怎么防
- HTTP/1.1、HTTP/2、HTTP/3 的区别
- HTTPS/TLS 握手过程
- TLS 1.3 的改进
- DNS 查询过程，为什么用 UDP
- NAT 和端口映射
- WebSocket 和 HTTP 长连接
- CDN 怎么工作
- L4 和 L7 负载均衡
- RPC 和 HTTP 的区别
- QUIC 解决了什么问题
- 网络排查：ping、traceroute、tcpdump、ss
- 长连接和短连接怎么选
- 队头阻塞是什么
- 多路复用是什么
- 发送窗口和接收窗口
- 拥塞控制算法
- MTU 和分片
- 网络字节序和主机字节序

## 10. MySQL（A）

- InnoDB 和 MyISAM 的区别
- B+ 树为什么适合做索引
- 聚簇索引和二级索引
- 回表是什么，怎么减少回表
- 覆盖索引
- 联合索引的最左前缀原则
- 索引失效的常见场景
- 索引选择性怎么算
- 联合索引怎么设计
- 事务的 ACID
- 四种隔离级别分别解决什么问题
- 脏读、不可重复读、幻读
- MVCC 怎么实现
- ReadView 什么时候创建
- undo log 和 redo log 的作用
- binlog 和 redo log 的区别
- 两阶段提交过程
- 行锁、表锁、间隙锁、next-key lock
- 什么情况下行锁会锁全表
- 死锁怎么排查
- 慢查询怎么排查
- EXPLAIN 各字段含义
- 深分页怎么优化
- 分库分表怎么拆
- 主从复制原理
- 读写分离和延迟
- 大事务有什么问题
- 连接池怎么配置
- 一条 SQL 的执行流程
- 缓冲池和脏页
- 索引下推
- 自适应哈希索引

## 11. Redis 与缓存（A）

- Redis 为什么快
- Redis 是单线程还是多线程
- Redis 的五种基本数据类型和底层结构
- SDS 和 C 字符串的区别
- 跳表为什么用于 ZSet
- ziplist、quicklist、listpack
- RDB 和 AOF 的区别
- 混合持久化
- AOF everysec 会丢多少数据
- 过期键的删除策略
- 内存淘汰策略
- 缓存穿透、击穿、雪崩的区别和解法
- 布隆过滤器的原理和误判
- 缓存和数据库怎么保持一致
- 先删缓存还是先写库
- 延迟双删
- 分布式锁怎么实现
- `SET NX PX` 和 Lua 释放锁
- Redisson 看门狗
- Redlock 的争议
- 主从、哨兵、集群
- Redis Cluster 为什么是 16384 个槽
- 大 key 和热 key 怎么治理
- Redis 事务和 Lua 的区别
- Pipeline 的作用
- 发布订阅
- 内存碎片怎么处理
- 缓存预热、降级、限流

## 12. 分布式与系统设计（B）

- CAP 和 BASE
- 一致性哈希和虚拟节点
- Raft 选举、日志复制、脑裂
- Paxos 和 Raft 的区别
- 分布式 ID：UUID、号段、雪花
- 分布式锁的几种实现
- 分布式事务：2PC、TCC、Saga、本地消息表
- 消息队列的作用、重复消费、顺序消息
- 接口幂等怎么设计
- 限流、熔断、降级
- 负载均衡算法
- 服务注册与发现
- RPC 框架的核心模块
- API 网关的作用
- 短链系统怎么设计
- 秒杀系统怎么设计
- Feed 流怎么设计
- IM 系统怎么设计
- 排行榜怎么设计
- 分布式缓存
- 分库分表后的查询
- 数据一致性怎么保证
- 超时和重试
- 服务雪崩和隔离
- 监控、日志、链路追踪
- 灰度发布和回滚

## 13. 性能、调试与工具链（B）

- CPU 100% 怎么排查
- perf stat 的 cycles、instructions、IPC
- perf record 和火焰图
- cache miss 怎么定位
- false sharing 怎么用 perf 看
- strace 为什么会拖慢程序
- ltrace 和 strace 的区别
- gdb 常用命令，怎么调试多线程
- core dump 怎么分析
- ASAN、TSan、UBSAN 分别抓什么
- Valgrind 和 sanitizer 的区别
- 编译链接过程：预处理、编译、汇编、链接
- 静态库和动态库
- PLT 和 GOT
- 符号表和调试信息
- 模板实例化和编译时间
- `-O2`、`-O3`、`-Os` 的取舍
- LTO 是什么
- 内联的代价
- 内存对齐对性能的影响
- 系统调用的开销
- 上下文切换的开销
- 网络延迟怎么排查
- 内存泄漏怎么排查
- 死循环和卡顿怎么定位

## 14. 算法、数据结构与手撕（A）

- 链表反转、链表环、合并有序链表
- 二叉树遍历、深度、最近公共祖先
- LRU 缓存
- LFU 缓存
- 生产者消费者
- 线程池
- 线程安全单例
- 快速排序、归并排序、堆排序
- 二分查找及边界
- 堆和优先队列
- 字符串匹配
- 动态规划
- 图的遍历和最短路径
- 手写 `shared_ptr`
- 手写 `string` 类
- 手写简化 `vector`
- 手写内存池
- 手写无锁队列
- 手写定时器
- 手写布隆过滤器
- 手写一致性哈希
- 手写限流器
- 手写短链
- 并发打印奇偶数
- 多线程按序打印

## 15. C++ 深水区（C，不作为面试主线）

- VTT 和 construction vtable
- `vbase offset` 和 `vcall offset`
- Itanium ABI 的异常表：`.eh_frame`、LSDA、landing pad
- TBAA 和严格别名
- `launder` 和对象生命周期
- `start_lifetime_as`
- signed overflow 的优化边界
- placement new 和原对象生命周期
- 异常对象的 `__cxa_exception` 布局
- `std::function` 的 SBO 阈值
- 协程帧的 ABI
- 无锁队列的 hazard pointer/epoch/RCU

## 参考来源

> 检索时间：2026-12-10。

- 面灵AI：C++ 205 道高频题（2026）  
  https://www.mianlingai.com/topics/cpp-interview-questions-2026
- 面灵AI：操作系统 291 道高频题（2026）  
  https://www.mianlingai.com/topics/operating-system-interview-questions-2026
- 面灵AI：MySQL 230+ 道高频题（2026）  
  https://www.mianlingai.com/topics/mysql-interview-questions-2026
- 面灵AI：Redis 236 道高频题（2026）  
  https://www.mianlingai.com/topics/redis-interview-questions-2026
- 面灵AI：后端开发高频题 Top 25（2026）  
  https://www.mianlingai.com/topics/backend-hot-interview-questions-2026-07
- 卡码笔记：2026 C++ 学习路线 + 高频面试题  
  https://notes.kamacoder.com/cpp
- huihut/interview：C/C++ 技术面试基础知识总结（38.3k stars）  
  https://github.com/huihut/interview
- 0voice/interview_internal_reference：阿里/腾讯/百度/美团/头条面试题（37.3k stars）  
  https://github.com/0voice/interview_internal_reference
- JavaGuide：2026 分布式系统面试题总结  
  https://javaguide.cn/distributed-system/distributed-system-interview-questions.html
- InterviewBit：70+ Networking Interview Questions（2026）  
  https://www.interviewbit.com/networking-interview-questions
- 2025-2026 计算机网络面试高频知识点洞察  
  https://blog.csdn.net/ocean2103/article/details/164403678
- 2026 届 C++ 面试重点差异 + 47 道高频题分布  
  https://www.cnblogs.com/autodriver/p/19769163

> 说明：以上来源用于确定“哪些主题反复出现”，具体题目按主题重写；不同公司、不同岗位的频率会变，A/B/C 只是写作排序，不是公司出题承诺。
