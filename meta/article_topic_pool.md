# 文章选题池（扩展）

> 这是 `make_great.md` 第 10 节之外的补充选题，不是面试题清单。
> 这里列的是“选题”，不是最终发布标题；发布时按 `make_great.md` 的标题加工规则二次改写。
> 与已写主题重合的条目，以 `make_great.md` 的【已写】标签为准；本池不重复标注。  
> 前 100 条在 `make_great.md`，这里补 140 条；合计 240 个文章候选。  
> 100 不是上限，只是“优先写”的第一批。选题池继续按 A/B/C 分层：A 高频、B 中频、C 深水。

## C++ 基础与对象模型（A）

1. `const` 成员函数里改成员，`mutable` 到底该不该用
2. `static` 局部变量什么时候初始化，多线程下安全吗
3. `volatile` 能不能替代 `atomic`，为什么不能
4. `inline` 函数为什么还会产生符号，弱符号怎么合并
5. `extern "C"` 之后函数重载为什么没了
6. 函数重载和 `name mangling`，链接器怎么找到正确的函数
7. `explicit` 构造函数防住了哪种隐式转换
8. `friend` 声明在类内和类外有什么区别
9. 空类 `sizeof` 是 1，继承之后为什么还是 1
10. 结构体对齐，为什么 `char` 后面跟 `int` 多了 3 个字节
11. 成员函数、静态成员、虚函数分别占不占对象空间
12. 引用在底层是不是指针，`sizeof(引用)` 为什么是对象大小
13. 对象生命周期从构造函数体开始，还是从初始化列表开始
14. 临时对象的生命周期，为什么 `const&` 能延长
15. `std::string_view` 指向临时字符串，什么时候悬空

## 现代 C++、智能指针与异常（A/B）

16. 移动之后的对象为什么还能析构
17. 移动构造什么时候退化成拷贝
18. `noexcept` 移动构造为什么影响容器扩容
19. `forward` 在构造函数里怎么用，完美转发失败是什么样
20. RVO 和 `move` 同时出现，编译器听谁的
21. `shared_ptr` 的别名构造什么时候用
22. `shared_ptr` 的 `use_count` 为什么不能拿来判断线程安全
23. `weak_ptr::lock` 为什么会返回空，什么时候用
24. `make_shared` 分配了几次内存，控制块和对象在哪
25. `enable_shared_from_this` 在构造函数里为什么拿不到 shared_ptr
26. `variant` 的 visit 为什么要求所有类型都能处理
27. `optional` 和指针表达“可能没有”有什么区别
28. 异常安全，copy-and-swap 为什么能提供强异常安全
29. `noexcept` 和 `terminate` 之间隔了什么
30. `any` 的类型擦除存在哪

## STL、容器与内存（A/B）

31. `vector` 的 `capacity` 为什么不是每次加 1
32. `vector` 扩容时 `move_if_noexcept` 怎么选
33. `vector` 迭代器失效后为什么 `capacity` 还能读
34. `reserve` 之后 `push_back` 还会不会扩容
35. `deque` 的迭代器为什么比 `vector` 复杂
36. `map` 的 `operator[]` 为什么会插入默认值
37. `unordered_map` 的 bucket 数量为什么常取质数
38. `unordered_map` 的 `reserve` 和 `rehash` 区别
39. `std::sort` 为什么在小区间切插入排序
40. `std::sort` 的比较函数为什么必须严格弱序
41. `priority_queue` 的 `push` 和 `pop` 复杂度
42. `string` 的 `c_str()` 和 `data()` 区别
43. `string` 的 `reserve` 会不会改变 `data()` 地址
44. `new[]` 的数组长度存在哪，`delete[]` 怎么知道
45. `malloc_usable_size` 为什么比请求大

## 并发、线程与内存模型（A）

46. `thread` 析构时为什么必须 join 或 detach
47. `mutex` 的公平性，为什么有的线程一直抢不到
48. `condition_variable` 的 `wait` 为什么会原子解锁
49. `notify_one` 唤醒的线程会先拿到锁吗
50. `atomic` 的 `is_lock_free` 为什么不总是 true
51. `memory_order_relaxed` 能用来做什么
52. `release` 写和 `acquire` 读之间到底同步了什么
53. `seq_cst` 的全局顺序是怎么来的
54. `compare_exchange_weak` 为什么可能假失败
55. 读写锁在读多写少时更快吗
56. 线程池的任务队列为什么要有界
57. 线程池里的线程为什么不适合用 `thread_local` 缓存
58. 生产者消费者为什么需要条件变量而不是忙等
59. `false sharing` 为什么在 `vector` 里也会出现
60. 无锁队列的 `pop` 为什么要先读 `next` 再 CAS

## 操作系统与 Linux（A/B）

61. `fork` 之后父子的文件描述符共享偏移吗
62. `mmap` 的文件映射什么时候真正读盘
63. `read` 到 `page cache` 之后，第二次读为什么快
64. `epoll` 的红黑树和就绪链表分别存什么
65. `epoll` 的 `EPOLLET` 为什么必须配非阻塞
66. `epoll_wait` 返回后，事件没处理完会怎样
67. `select` 的 1024 限制从哪来
68. `O_NONBLOCK` 和 `EAGAIN` 在 read/write 里怎么配合
69. `sendfile` 为什么还要一次 CPU 拷贝
70. `page fault` 的 major 和 minor 区别
71. `TLB` 命中失败为什么比 cache miss 贵
72. `fork` 的 COW 在什么时候真正复制页
73. 进程退出时，文件描述符和内存怎么回收
74. `cgroup` 的内存限制和 `OOM` 怎么配合
75. `strace` 看到的 `futex` 调用怎么读

## 计算机网络（A/B）

76. `TIME_WAIT` 为什么在主动关闭方
77. `TCP` 什么时候发 `RST`，为什么不是 `FIN`
78. `TCP_NODELAY` 关了 Nagle，为什么还有延迟
79. 滑动窗口为 0 时，发送方怎么恢复
80. 拥塞窗口和发送窗口同时限制时，听谁的
81. 快重传为什么收到三个重复 ACK 就重传
82. `SYN` 队列和 `accept` 队列满了会怎样
83. `HTTP/1.1` 的 `keep-alive` 和 `pipeline` 为什么没普及
84. `HTTP/2` 的流控和 TCP 流控有什么区别
85. `HTTP/3` 为什么把拥塞控制搬到用户态
86. `TLS` 握手证书链怎么验证
87. `TLS` 会话复用和 0-RTT 的风险
88. `DNS` 的递归查询和迭代查询
89. `CDN` 回源和缓存命中怎么算
90. `tcpdump` 抓包为什么看不到完整包

## MySQL（A）

91. `B+` 树的页分裂什么时候发生
92. 二级索引的叶子节点存什么
93. `EXPLAIN` 的 `type` 从好到坏怎么排
94. `EXPLAIN` 的 `rows` 为什么不准
95. `MVCC` 的版本链太长会怎样
96. `undo log` 什么时候清理
97. `redo log` 的 `checkpoint` 做了什么
98. `binlog` 的 `ROW` 和 `STATEMENT` 怎么选
99. 等值命中主键时，`next-key lock` 怎么退化
100. `MySQL` 的 `buffer pool` 命中率怎么算

## Redis（A）

101. `SDS` 为什么比 C 字符串多存长度
102. `ZSet` 的跳表为什么不用红黑树
103. `AOF` 重写为什么不会阻塞主线程
104. `Redis` 的 `RDB` fork 之后 COW 怎么影响内存
105. 过期键为什么有时删不掉
106. `LRU` 为什么是近似 LRU
107. `Cluster` 槽位迁移时客户端怎么重定向
108. 主从延迟怎么监控
109. 大 key 怎么发现和拆分
110. 分布式锁为什么释放要用 Lua

## 分布式与系统设计（B）

111. `CAP` 里的 `P` 为什么不能放弃
112. `Raft` 的日志复制怎么保持顺序
113. `一致性哈希` 节点扩容时数据迁移量怎么算
114. `分布式 ID` 的雪花算法时钟回拨怎么办
115. `TCC` 的 `cancel` 失败怎么办
116. `本地消息表` 怎么让消息发出去
117. `消息队列` 的重复消费怎么幂等
118. `滑动窗口限流` 和令牌桶有什么区别
119. `熔断` 的 half-open 状态什么时候进入
120. 下游被打穿时的隔离和降级怎么做

## 性能、调试与工具链（B）

121. `perf top` 头一行不是我的函数，怎么继续找
122. `perf record` 的 `--call-graph` 怎么选
123. `cache miss` 高是数据问题还是代码问题
124. `strace -c` 的 syscall 时间为什么不准
125. `gdb` 的 `bt` 断在 `malloc` 怎么找自己的栈
126. `ASAN` 的 `quarantine` 为什么能抓 use-after-free
127. `TSan` 的 happens-before 报告怎么读
128. `UBSAN` 抓不到严格别名，怎么补
129. `PLT` 首次跳转为什么慢
130. `LTO` 为什么能跨编译单元内联

## 算法、数据结构与手撕（A）

131. 并发版 LRU 的锁应该加在哪
132. `LFU` 的频率桶怎么设计
133. 手写线程池，任务队列、唤醒、退出
134. 手写无锁队列，head/tail 和回收
135. 手写定时器，小顶堆和时间轮
136. 手写 `shared_ptr`，控制块和引用计数
137. 手写 `string`，SSO 和拷贝
138. 手写 `vector`，扩容和异常安全
139. 手写布隆过滤器，位图和多个哈希
140. 手写跳表，层级、查找和插入
