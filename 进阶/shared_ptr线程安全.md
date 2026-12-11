# 面试官问我 shared_ptr 线程安全吗，我答错了两层

大家好，我是Q。

后台收到一篇投稿，开头只有一句话：

> “我以为 shared_ptr 是线程安全的，直到面试官问‘同一个变量呢’。”

三次回答，错了两次。下面用第一人称“我”还原现场，文中的“我”指这位小伙伴，不是我。

面试官从 `shared_ptr` 开始问：

> 面试官：`shared_ptr` 线程安全吗？
>
> 我：安全吧，引用计数是原子的。
>
> 面试官：两个线程同时读写同一个 `shared_ptr` 变量呢？
>
> 我：……
>
> 面试官：那 `*p` 呢？
>
> 我：……
>
> 面试官：`use_count() == 1` 能不能当锁？
>
> 我：……

面试官没让我继续猜，换了个问法：“那你从控制块开始，一层一层说。”

我以为控制块、变量、对象三层说完就够了，结果后面还有 `make_shared`、`weak_ptr`、循环引用。

下面按当时的顺序写。

![面试官问我 shared_ptr 线程安全吗](../image/sp-cover-v1.png)

---

## 第一层：控制块是线程安全的

#### 1、先分清“哪一层”

我一开始答“安全”，其实只答对了一层。`shared_ptr` 的线程安全要分三层看：

- **控制块**：引用计数的增减是原子的。两个线程各自持有一份 `shared_ptr` 拷贝，拷贝/析构自己那份，是安全的。
- **同一个 `shared_ptr` 变量**：两个线程无同步地读写同一个变量，不是安全的。
- **`*p` 指向的对象**：`shared_ptr` 不管对象内部，两个线程改同一个 `T`，仍然是 data race。

面试官问“线程安全吗”，如果不先问“哪一层”，这个问题本身就没有单一答案。

#### 2、独立拷贝，TSan 是干净的

先看第一层。两个线程各自收到一份 `shared_ptr` 拷贝，只拷贝/析构自己那份，不碰对象内容：

```cpp
void copy_only(std::shared_ptr<Widget> p) {
    for (int i = 0; i < 100000; ++i) {
        auto q = p;
        (void)q;
    }
}
```

两个线程同时跑 `copy_only`，用 TSan 跑：

```bash
clang++ -std=c++17 -O1 -g -fsanitize=thread copy_only.cpp -o copy_only
./copy_only
```

输出只有：

```text
done
```

没有 race。因为每次拷贝只对控制块里的强计数做一次原子加，析构做一次原子减；两个线程操作的是各自栈上的 `shared_ptr` 对象，控制块上的计数是原子的。

#### 3、`shared_ptr` 是两个指针

`shared_ptr` 对象本身只有两个指针：

```text
shared_ptr
  ├── ptr  →  T 对象
  └── ctrl →  控制块
```

本机量一下：

```text
sizeof shared=16 weak=16 unique=8
```

`shared_ptr` 16 字节，`weak_ptr` 16 字节，`unique_ptr` 8 字节。`shared_ptr` 多出来的 8 字节，就是控制块指针。

控制块里至少有三样东西：

```text
control block
  ├── strong   强引用计数
  ├── weak     弱引用计数
  └── deleter  删除器
```

用 lldb 停在一个函数里，直接看控制块：

```text
(lldb) p p.__cntrl_
(std::__shared_weak_count *) 0x0000000151605590
(lldb) p p.__cntrl_->__shared_owners_
(long) 1
(lldb) p p.__cntrl_->__shared_weak_owners_
(long) 1
```

这份例子里，`p` 和 `q` 两份强引用；libc++ 的 `__shared_owners_` 存的是 `use_count - 1`，所以 raw 是 1，`use_count()` 是 2。`__shared_weak_owners_` 这里 raw 是 1；不同标准库的弱计数表示不同，不要拿它当标准值。

libc++ 17 的 `__memory/shared_ptr.h` 里，计数不是裸的 `++`/`--`：

```cpp
long __shared_owners_;

void __add_shared() noexcept {
    __atomic_add_fetch(&__shared_owners_, 1, __ATOMIC_RELAXED);
}

bool __release_shared() noexcept {
    if (__atomic_add_fetch(&__shared_owners_, -1, __ATOMIC_ACQ_REL) == -1) {
        __on_zero_shared();
        return true;
    }
    return false;
}

long use_count() const noexcept {
    return __libcpp_relaxed_load(&__shared_owners_) + 1;
}
```

- 增加强计数用 `relaxed`：调用方已经持有一份引用，对象还活着，不需要额外的内存序；
- 减少强计数用 `acq_rel`：最后一个 owner 要把自己的写“发布”出去，也要“获取”其他 owner 在删除前的写；
- `use_count()` 是 `relaxed` 快照，而且加了 1；它不是锁。

汇编里也能看到：

```text
ldadd   x9, x9, [x8]     ; relaxed：增加强计数
ldaddal x9, x8, [x8]     ; acq_rel：减少强计数
```

一次拷贝不是免费的自增，是一次原子 RMW。

![shared_ptr 的两个指针与控制块](../image/sp-layout-v1.png)

#### 4、原子计数保的是什么

它保的是“**最后一个 `shared_ptr` 析构时，`delete T` 只发生一次**”。

- 拷贝：强计数原子加一；
- 析构：强计数原子减一，减到 0 调删除器；
- 弱计数减到 0，才释放控制块自己；
- 移动：两个指针转手，源置空，**不碰计数**。

它不保的是：

- 同一个 `shared_ptr` 变量的读写；
- `T` 对象内部的成员；
- `use_count()` 读到的值能当锁。

---

## 第二层：同一个 `shared_ptr` 变量不是线程安全的

#### 1、事故

第二个问题，面试官问的是“同一个变量”。我写了一个全局 `shared_ptr`：

```cpp
std::shared_ptr<int> g = std::make_shared<int>(0);

void writer() {
    for (int i = 0; i < 100000; ++i) g = std::make_shared<int>(i);
}

void reader() {
    for (int i = 0; i < 100000; ++i) {
        auto p = g;
        if (p) (void)*p;
    }
}
```

两个线程，一个写 `g`，一个读 `g`。TSan 直接报：

```text
WARNING: ThreadSanitizer: data race
  Read of size 8 ... by thread T2:
    #0 reader() race_var.cpp:13
  Previous write of size 8 ... by thread T1:
    #0 writer() race_var.cpp:8
  Location is global 'g' at ...
```

注意两点：

- 报的是 **global `g`**，不是 `T` 对象；
- 读写都是 **8 字节**，不是 16 字节。

为什么是 8 字节？因为 TSan 抓到的是 `g.__ptr_` 或 `g.__cntrl_` 其中一只指针的读写。`shared_ptr` 的赋值/拷贝不是一条原子指令，它要动两个指针；两个线程无同步地读写同一个 `shared_ptr` 变量，是 data race，整个程序的行为未定义。

#### 2、为什么“引用计数原子”救不了它

引用计数原子，保的是“已经各自持有一份拷贝之后”的操作。你现在连“拿到一份稳定的拷贝”都做不到：

- 线程 A 正在写 `g.__ptr_`；
- 线程 B 正在读 `g.__ptr_` / `g.__cntrl_`；
- 两个指针可能来自不同的 `shared_ptr`，读出来的组合不合法；
- 更糟的是，这是 UB，编译器可以假设它不发生。

所以“`shared_ptr` 线程安全”这句话，必须加限定：**不同的 `shared_ptr` 对象，共享同一个控制块，是安全的；同一个 `shared_ptr` 对象，不是。**

#### 3、怎么修

三条路：

- **每个线程拷一份到自己的栈上**，之后只用自己的那份；
- **用 mutex 包住这个变量**；
- **用原子操作**：C++17 的 `std::atomic_load(&g)` / `std::atomic_store(&g, p)`，或 C++20 的 `std::atomic<std::shared_ptr<T>>`。

C++17 的自由函数在本机是能用的：

```cpp
std::atomic_store(&g, p);
auto q = std::atomic_load(&g);
```

输出：

```text
use=3 value=2
```

`use=3` 是 `g`、`p`、`q` 三份强引用。

C++20 的 `std::atomic<std::shared_ptr<T>>` 在本机 libc++ 17 上编译不过：

```text
error: std::atomic<T> requires that 'T' be a trivially copyable type
```

Apple libc++ 17 还没有这个特化。换成 libstdc++ 通常能编，但标准也不保证它无锁；libstdc++ 里是一组按地址哈希的 `_Sp_locker` 自旋锁，不是 `lock-free`。所以它适合“读多写少、发布/订阅”的场景，不适合热路径上频繁读写。

#### 4、`use_count() == 1` 不能当锁

面试官最后问这个。我当时的想法是：如果 `use_count() == 1`，说明只有我一份，那我可以原地改。

问题是：**读完计数、下手之前，另一个线程可能已经拷走一份。** `use_count()` 是瞬时快照，不是互斥。

`unique()` 在 C++17 还在，C++20 弃用，理由一样：它只是 `use_count() == 1`，给多线程一种错觉。新代码别依赖它做同步。

---

## 第三层：`*p` 指向的对象不是线程安全的

#### 1、事故

第三个问题，面试官问 `*p`。这次两个线程各自有一份 `shared_ptr` 拷贝，但都改对象：

```cpp
struct Widget { int n = 0; };

void bump(std::shared_ptr<Widget> p) {
    for (int i = 0; i < 100000; ++i) ++p->n;
}
```

TSan 报：

```text
WARNING: ThreadSanitizer: data race
  Write of size 4 ... by thread T2:
    #0 bump(...) race_obj.cpp:10
  Previous write of size 4 ... by thread T1:
    #0 bump(...) race_obj.cpp:10
  Location is heap block of size 32 ... allocated by main thread
```

这次报的是 **heap block**，是 `Widget::n` 的那 4 个字节。控制块没有报，因为两边拷贝/析构自己那份是安全的；出问题的是对象本身。

#### 2、`shared_ptr` 只管所有权

`shared_ptr` 的合同是：

- 谁最后析构，谁负责 `delete T`；
- 计数原子，保证 `delete` 只发生一次；
- 它不保证 `T` 的成员线程安全。

要保护 `T`，还是那套：

- `std::mutex` 包住临界区；
- 或把 `n` 改成 `std::atomic<int>`；
- 或让对象不可变，构造完只读。

不要把“我用了 `shared_ptr`”读成“对象线程安全”。

#### 3、三层一起看

| 层 | 是否安全 | 怎么保护 |
| --- | --- | --- |
| 控制块计数 | 安全，原子 | 不用额外锁；每个线程持有一份 |
| 同一个 `shared_ptr` 变量 | 不安全 | mutex / `atomic_load` / `atomic_store` / `atomic<shared_ptr>` |
| `*p` 对象 | 不安全 | mutex / atomic / 不可变 |

![三层：控制块安全，同一个变量不安全，对象也不安全](../image/sp-three-layers-v1.png)

---

## 第四层：控制块里有什么，`make_shared` 省了什么

#### 1、控制块的寿命

控制块不是跟着对象一起结束的：

- 强计数到 0：调删除器，销毁 `T`；
- 弱计数到 0：释放控制块自己。

所以 `weak_ptr` 可以在对象析构后仍然存在：它指着控制块，`lock()` 看强计数是不是 0。

```cpp
weak_ptr<Widget> wp = p;
p.reset();
// 对象已析构；wp 还能 expired()/lock()，因为控制块还在
```

`lock()` 是原子的“试着入股”：强计数非 0 就加一并返回 `shared_ptr`；是 0 就返回空。常见实现是 CAS 循环：读强计数，非 0 就 CAS 加一，失败重试。`expired()` 只是快照，不要先 `expired()` 再 `lock()` 当两步。

#### 2、`make_shared` 一次分配

`make_shared<T>` 把 `T` 和控制块打在同一块内存里：

- `shared_ptr<T>(new T)`：两次分配，一次 `T`，一次控制块；
- `make_shared<T>`：一次分配，局部性更好，少一次分配失败窗口。

代价是：只要还有一个 `weak_ptr`，整块内存（包括 `T` 的存储）都不能还给堆。强计数到 0 时 `T` 析构了，但字节还在，直到最后一个 `weak_ptr` 析构。

所以“一律 `make_shared`”不是教条：大对象 + 长期 `weak_ptr`（缓存、观察者列表）时，两次分配可能更省内存。

C++17 起，函数实参求值不再交错，`foo(shared_ptr<T>(new T), shared_ptr<U>(new U))` 的经典泄漏窗口已经关闭；但 `make_shared` 仍少一次分配，异常路径也更短。

#### 3、`allocate_shared` 与 `pmr`

`make_shared<T>` 等价于 `allocate_shared<T>` 配默认分配器。要把控制块和对象放进自己的 arena：

```cpp
#include <memory>
#include <memory_resource>

std::pmr::monotonic_buffer_resource arena;
auto p = std::allocate_shared<T>(
    std::pmr::polymorphic_allocator<T>(&arena), args...);
```

`allocate_shared` 用你的分配器一次分出“控制块 + T”；`shared_ptr<T>(new T)` 只把 `T` 放进你的池，控制块仍走全局堆。

`arena` 的寿命必须盖住所有 `weak_ptr`：控制块和 `T` 在同一块内存里，最后一个 weak 析构才还。arena 先析构、weak 后析构，就是 UAF。

![make_shared 一次分配，weak_ptr 钉住整块](../image/sp-make-shared-v1.png)

#### 4、别名构造：共享寿命，指向内部

```cpp
struct Packet {
    int header = 7;
    std::vector<int> payload;
};

auto pkt = std::make_shared<Packet>();
pkt->payload = {1, 2, 3};
std::shared_ptr<std::vector<int>> view(pkt, &pkt->payload);
```

本机输出：

```text
use=2 diff=8
after reset: use=1 first=1
```

`view` 和 `pkt` 共享同一个控制块，强计数是 2；`view.get()` 指向 `payload`，和 `pkt` 差 8 字节。`pkt.reset()` 之后，`view` 还活着，`Packet` 就不会被删，`payload` 仍然有效。

别名构造的陷阱：`view` 不拥有 `payload`，它只是把 `pkt` 的寿命绑在自己身上；`view.get()` 不是 `delete` 的目标。

`owner_before` 比较的是控制块，不是 `get()`。两个别名指向同一个对象的不同成员时，`get()` 不同，但 `owner_before` 认为它们同属一个 owner。`map<shared_ptr<T>, V>` 的默认 `less` 比的是 `get()`，不是所有权序；要按所有权排序，用 `owner_before` 当比较器。

#### 5、`enable_shared_from_this`：构造期不能用

```cpp
struct S : std::enable_shared_from_this<S> {
    S() {
        try {
            auto p = shared_from_this();
        } catch (const std::bad_weak_ptr&) {
            std::puts("ctor: bad_weak_ptr");
        }
    }
};
```

输出：

```text
ctor: bad_weak_ptr
after: use=2
```

构造期间，`shared_ptr` 还没把 `weak_this` 焊上，`shared_from_this()` 抛 `bad_weak_ptr`。构造完再调，`use=2`（`s` 和 `p`）。

所以工厂模式要“先 `make_shared`，再 `start()`”，不要在构造函数里把 `this` 丢给异步队列。C++17 的 `weak_from_this()` 不抛，返回那份 weak，可能 `expired`。

#### 6、跨模块删除器

`shared_ptr` 的删除器存在控制块里，类型擦除；`new` 和 `delete` 可以落在同一侧。`unique_ptr<T>` 的删除器是类型的一部分，跨 DLL/插件边界时，两边必须用同一个删除器类型。

这就是为什么插件 API 常用 `shared_ptr` 或“裸指针 + 显式 destroy”，不是所有权模型赢了，是类型擦除把释放函数带过了边界。

---

## 第五层：循环引用与破环

#### 1、两个 `shared_ptr` 互指

```cpp
struct Node {
    std::shared_ptr<Node> next;
    std::shared_ptr<Node> prev;
    ~Node() { std::puts("~Node"); }
};

auto a = std::make_shared<Node>();
auto b = std::make_shared<Node>();
a->next = b;
b->prev = a;
```

本机输出：

```text
before: a=2 b=2
after: a_expired=0 b_expired=0
```

`a`、`b` 的强计数都是 2（自己 + 对方）。外部 `a`/`b` reset 之后，各剩 1，谁也不会到 0；`~Node` 一次都没打印，泄漏。

#### 2、一边改成 `weak_ptr`

```cpp
struct Node {
    std::shared_ptr<Node> next;
    std::weak_ptr<Node> prev;
    ~Node() { std::puts("~Node"); }
};
```

输出：

```text
before: a=1 b=2
~Node
~Node
after: a_expired=1 b_expired=1
```

`a` 的强计数只有外部 1，`b` 的强计数是外部 + `a->next` = 2。reset 之后，`a` 先析构，`a->next` 释放 `b`，`b` 再析构，两个 `~Node` 都打印，weak 也都 `expired`。

#### 3、什么时候用 `weak_ptr`

- 树的父指针、双向链表的回边；
- 观察者列表：通知时 `lock()`，失败就删掉这一项；
- 缓存：`map<Key, weak_ptr<T>>`，对象还被别人握着就还能 `lock`，没人用了自动过期。

观察者列表不要存 `shared_ptr`——那会让被观察者不会释放，除非你手动 unsubscribe，而异常路径上很容易忘。

如果对象图很复杂，另一个选择是“ID 图”：节点存在 `unordered_map<Id, Node>` 里，边存 ID 不存指针。寿命由容器管，没有环计数，没有 `shared_from_this`。

![循环引用：两边 shared 泄漏，一边 weak 破环](../image/sp-cycle-v1.png)

---

## 第六层：工程结论

#### 1、默认 `unique_ptr`

能独占就 `unique_ptr`；能当成员/栈对象就直接放；真的“寿命不知道谁最后用完”才上 `shared_ptr`。

`shared_ptr` 不是“更安全的指针”，它是“共享所有权”的表达。满天飞的 `shared_ptr` 是把生命周期问题藏进计数，泄漏变成“内存慢慢涨”，比 crash 更难查。

#### 2、签名要写清所有权

```cpp
std::unique_ptr<T> factory();          // 交出独占
void sink(std::unique_ptr<T>);         // 吃进独占
void view(const T&);                   // 不拥有
void maybe_take(std::optional<T>);     // 可选地收一份
void handle(std::variant<A, B>);       // 闭集之一
```

`shared_ptr` 进签名是“入股”。只是看看，用 `const T&` / `T*`；不要为了“以后也许要共享”就默认 `shared_ptr`。

#### 3、同一个变量不要无同步共享

- 每个线程拷一份到自己的栈上，再干活；
- 全局/成员上的跨线程 `shared_ptr`，用 mutex 包住；
- C++17 用 `atomic_load` / `atomic_store`，C++20 用 `atomic<shared_ptr>`；
- 不要混用普通读写和原子自由函数。

#### 4、`atomic<shared_ptr>` 不是无锁

标准不保证 `atomic<shared_ptr>` 无锁；常见实现是锁表。C++17 项目里，优先 mutex + 拷贝，语义清楚；C++20 再考虑 `atomic<shared_ptr>`，且只放在发布/订阅的位置。

#### 5、`make_shared` 与 `shared_ptr(new T)`

- 默认 `make_shared`：少一次分配，局部性好；
- 需要自定义删除器/分配器：`shared_ptr<T>(new T, deleter)` / `allocate_shared`；
- 大对象 + 长期 `weak_ptr`：考虑两次分配，别让 weak 把整块内存钉住。

#### 6、循环与 ID 图

- 所有权图必须是有向无环；
- 回边用 `weak_ptr`；
- 观察者/缓存用 `weak_ptr`；
- 图很复杂时，用 ID 图，让容器当所有者。

#### 7、面试回答模板

> `shared_ptr` 的线程安全分三层：控制块里的强/弱计数是原子的，所以两个线程各自持有一份 `shared_ptr` 拷贝、拷贝/析构自己那份，是安全的；同一个 `shared_ptr` 变量的读写不是原子的，需要 mutex 或 `atomic_load`/`atomic_store`/`atomic<shared_ptr>`；`*p` 指向的对象也不受保护，要自己加锁或用 atomic。`use_count() == 1` 只是快照，不能当锁。

#### 8、一张判据表

| 场景 | 用什么 |
| --- | --- |
| 独占所有权 | `unique_ptr` / 栈对象 / 成员 |
| 共享所有权 | `shared_ptr` |
| 只观察、不延长寿命 | `T*` / `T&` / `weak_ptr` |
| 回边/观察者/缓存 | `weak_ptr` |
| 跨线程发布 `shared_ptr` | mutex / C++17 `atomic_load`/`atomic_store` / C++20 `atomic<shared_ptr>` |
| 保护 `*p` | mutex / `std::atomic` / 不可变 |
| 复杂对象图 | ID 图（容器持有） |

---

## 代码附录

下面这些文件都能单独编译。默认用 `clang++ 17`，`arm64`；不同编译器的 TSan 输出会不同，但竞争的位置和结论一致。

#### 1、`copy_only.cpp`

```cpp
#include <memory>
#include <thread>
#include <cstdio>

struct Widget { int n = 0; };

void copy_only(std::shared_ptr<Widget> p) {
    for (int i = 0; i < 100000; ++i) {
        auto q = p;
        (void)q;
    }
}

int main() {
    auto w = std::make_shared<Widget>();
    std::thread a(copy_only, w), b(copy_only, w);
    a.join(); b.join();
    std::puts("done");
}
```

```bash
clang++ -std=c++17 -O1 -g -fsanitize=thread copy_only.cpp -o copy_only
./copy_only
```

预期：只打印 `done`，没有 TSan 报告。

#### 2、`race_var.cpp`

```cpp
#include <memory>
#include <thread>
#include <cstdio>

std::shared_ptr<int> g = std::make_shared<int>(0);

void writer() {
    for (int i = 0; i < 100000; ++i) g = std::make_shared<int>(i);
}

void reader() {
    for (int i = 0; i < 100000; ++i) {
        auto p = g;
        if (p) (void)*p;
    }
}

int main() {
    std::thread a(writer), b(reader);
    a.join(); b.join();
    std::puts("done");
}
```

```bash
clang++ -std=c++17 -O1 -g -fsanitize=thread race_var.cpp -o race_var
./race_var
```

预期：TSan 报 global `g` 的 8 字节读写竞争。

#### 3、`race_obj.cpp`

```cpp
#include <memory>
#include <thread>
#include <cstdio>

struct Widget { int n = 0; };

void bump(std::shared_ptr<Widget> p) {
    for (int i = 0; i < 100000; ++i) ++p->n;
}

int main() {
    auto w = std::make_shared<Widget>();
    std::thread a(bump, w), b(bump, w);
    a.join(); b.join();
    std::printf("%d\n", w->n);
}
```

```bash
clang++ -std=c++17 -O1 -g -fsanitize=thread race_obj.cpp -o race_obj
./race_obj
```

预期：TSan 报 heap block 里 `Widget::n` 的 4 字节写竞争。

#### 4、`layout.cpp`

```cpp
#include <memory>
#include <cstdio>

__attribute__((noinline)) void stop(const std::shared_ptr<int>& p, const std::weak_ptr<int>& w) {
    (void)p; (void)w;
}

int main() {
    auto p = std::make_shared<int>(42);
    auto q = p;
    std::weak_ptr<int> w = p;
    std::printf("sizeof shared=%zu weak=%zu unique=%zu use=%ld\n",
                sizeof(p), sizeof(w), sizeof(std::unique_ptr<int>), p.use_count());
    stop(p, w);
}
```

```bash
clang++ -std=c++17 -g -O0 layout.cpp -o layout
lldb --batch \
  -o "b stop" -o run \
  -o "p p.__cntrl_->__shared_owners_" \
  -o "p p.__cntrl_->__shared_weak_owners_" \
  -o quit ./layout
```

预期：`sizeof shared=16 weak=16 unique=8 use=2`；控制块 `__shared_owners_ = 1`，`__shared_weak_owners_ = 1`（libc++ 的 `use_count()` 在内部计数上加了 1）。

#### 5、`cycle_shared.cpp`

```cpp
#include <memory>
#include <cstdio>

struct Node {
    std::shared_ptr<Node> next;
    std::shared_ptr<Node> prev;
    ~Node() { std::puts("~Node"); }
};

int main() {
    auto a = std::make_shared<Node>();
    auto b = std::make_shared<Node>();
    a->next = b;
    b->prev = a;
    std::printf("before: a=%ld b=%ld\n", a.use_count(), b.use_count());
    std::weak_ptr<Node> wa = a, wb = b;
    a.reset(); b.reset();
    std::printf("after: a_expired=%d b_expired=%d\n", wa.expired(), wb.expired());
}
```

```bash
clang++ -std=c++17 -O2 cycle_shared.cpp -o cycle_shared && ./cycle_shared
```

预期：`before: a=2 b=2`，`after: a_expired=0 b_expired=0`，没有 `~Node`。

#### 6、`cycle_weak.cpp`

```cpp
#include <memory>
#include <cstdio>

struct Node {
    std::shared_ptr<Node> next;
    std::weak_ptr<Node> prev;
    ~Node() { std::puts("~Node"); }
};

int main() {
    auto a = std::make_shared<Node>();
    auto b = std::make_shared<Node>();
    a->next = b;
    b->prev = a;
    std::printf("before: a=%ld b=%ld\n", a.use_count(), b.use_count());
    std::weak_ptr<Node> wa = a, wb = b;
    a.reset(); b.reset();
    std::printf("after: a_expired=%d b_expired=%d\n", wa.expired(), wb.expired());
}
```

```bash
clang++ -std=c++17 -O2 cycle_weak.cpp -o cycle_weak && ./cycle_weak
```

预期：`before: a=1 b=2`，两次 `~Node`，`after: a_expired=1 b_expired=1`。

#### 7、`from_this.cpp`

```cpp
#include <memory>
#include <cstdio>
#include <stdexcept>

struct S : std::enable_shared_from_this<S> {
    S() {
        try {
            auto p = shared_from_this();
            std::puts("ctor: ok");
        } catch (const std::bad_weak_ptr&) {
            std::puts("ctor: bad_weak_ptr");
        }
    }
};

int main() {
    auto s = std::make_shared<S>();
    auto p = s->shared_from_this();
    std::printf("after: use=%ld\n", p.use_count());
}
```

```bash
clang++ -std=c++17 -O2 from_this.cpp -o from_this && ./from_this
```

预期：`ctor: bad_weak_ptr`，`after: use=2`。

#### 8、`atomic_free.cpp`

```cpp
#include <memory>
#include <cstdio>

int main() {
    std::shared_ptr<int> g = std::make_shared<int>(1);
    auto p = std::make_shared<int>(2);
    std::atomic_store(&g, p);
    auto q = std::atomic_load(&g);
    std::printf("use=%ld value=%d\n", q.use_count(), *q);
}
```

```bash
clang++ -std=c++17 -O2 atomic_free.cpp -o atomic_free && ./atomic_free
```

预期：`use=3 value=2`。

#### 9、`alias2.cpp`

```cpp
#include <memory>
#include <vector>
#include <cstdio>

struct Packet {
    int header = 7;
    std::vector<int> payload;
};

int main() {
    auto pkt = std::make_shared<Packet>();
    pkt->payload = {1, 2, 3};
    std::shared_ptr<std::vector<int>> view(pkt, &pkt->payload);
    std::printf("use=%ld diff=%td\n",
                pkt.use_count(), (char*)view.get() - (char*)pkt.get());
    pkt.reset();
    std::printf("after reset: use=%ld first=%d\n",
                view.use_count(), (*view)[0]);
}
```

```bash
clang++ -std=c++17 -O2 alias2.cpp -o alias2 && ./alias2
```

预期：`use=2 diff=8`，`after reset: use=1 first=1`。

#### 10、`atomic_sp.cpp`

```cpp
#include <atomic>
#include <memory>
#include <cstdio>

int main() {
    std::atomic<std::shared_ptr<int>> a;
    auto p = std::make_shared<int>(1);
    a.store(p);
    auto q = a.load();
    std::printf("sizeof=%zu lock_free=%d use=%ld\n",
                sizeof(a), a.is_lock_free(), q.use_count());
}
```

```bash
clang++ -std=c++20 -O2 atomic_sp.cpp -o atomic_sp
```

本机 libc++ 17 预期：编译失败，`std::atomic<T> requires that 'T' be a trivially copyable type`。换成支持该特化的标准库再试；即使能编，也不保证无锁。

#### 11、`copy_one.cpp`

```cpp
#include <memory>

void copy_one(std::shared_ptr<int> p) {
    auto q = p;
    (void)q;
}
```

```bash
clang++ -std=c++17 -O2 -c copy_one.cpp -o copy_one.o
objdump -d --demangle copy_one.o | grep -E 'ldadd|ldaddal'
```

预期：能看到 `ldadd`（relaxed 增加）和 `ldaddal`（acq_rel 减少）。

---

往期精选：
