# 栈、堆与 new/delete

C++ 里内存分三块地：栈、堆、静态区。搞错一块，就会出现野指针、double free、UAF 这三类最典型的内存事故。

> 本篇由多篇合并而成，分 4 个部分，可按需跳读。

| 部分 | 内容 |
| --- | --- |
| 三块地与分配方式 | 栈、堆、静态区的寿命与开销；new/delete 与 malloc/free 的真实差别 |
| 野指针、double free、UAF | 三类事故的成因与识别 |
| 对照、易错点与可跑实验 | 用 ASAN 复现三类问题 |
| new 与 malloc 深度对比 | 分配失败行为、构造函数调用、对齐与类型安全 |

---

## 第一部分 · 三块地与分配方式

> 来源：`基础/内存与RAII.md`
`new` 成功了，下一行构造函数里 `throw`：

```cpp
void leak() {
    int* p = new int{1};
    throw std::runtime_error("boom");
    delete p;                       // 走不到
}
```

栈展开会析构已经构造完的自动对象，**不会**自动 `delete p`。`p` 是装着地址的盒子，盒子自己随栈帧没了，堆上那 4 字节没人认领。入门篇把这条事故留给本篇；对象模型把析构顺序钉死；指针篇把 `T*` 说成「可能空、可能悬」。本篇把三块拼上：存储在哪、`new`/`delete` 和 `malloc`/`free` 差什么、所有权怎么绑到对象寿命上、异常安全三档、野指针 / double free / UAF 从哪来。

![无 RAII：throw 后堆泄漏；有 unique_ptr：栈展开释放](../image/raii-stack.svg)

Python 全是堆，引用计数 + GC，`raise` 不会把对象弄丢。Go 也是 GC，`panic` 仍然扫得到堆。C++ 没有 GC：堆上那块活到你 `delete`，或活到拥有它的对象析构。智能指针是 RAII 的一种应用，本篇只点到，不展开引用计数和别名。

---

### 一、栈、堆、静态：三块地

#### 1、自动存储：栈帧上的盒子

函数一进，局部变量和临时量在当前栈帧分配；一出，按构造反序析构，存储收回。入门篇的自动存储期。对象模型的「后构造先析构」就是栈。

```cpp
void f() {
    int n = 1;                      // 栈
    std::string s = "hi";           // s 这个对象在栈上；缓冲通常在堆上
}                                   // ~s 释放缓冲，n 随帧消失
```

栈上对象的地址随帧走。返回局部的指针 / 引用，指向的是已经回收的栈槽，再用是 UAF。栈大小有限（常见几 MB），巨大数组、深度递归会溢出。大缓冲放 `vector`，不要 `char buf[1 << 20];`。

栈分配几乎是挪栈指针，析构是编译器插的调用。没有系统调用，没有锁。热路径上能放栈就放栈。Go 的局部可能逃逸到堆；C++ 局部对象地址一逃出函数就是你的 bug，编译器不会默默上堆（除非 RVO 把对象直接造在调用方）。

临时量也在自动存储期。`f(T{})` 里那个 `T` 活过整个函数调用（实参寿命），`const T& r = T{};` 活过 `r`。表达式中间的纯右值在完整表达式末尾析构。不要把指向临时量的指针存进容器——表达式一结束，地址就是栈上的垃圾。对象模型篇的寿命延长只对「绑到引用上」成立，指针没有延长。

#### 2、静态存储：程序一辈子

全局、`namespace` 变量、`static` 局部、`static` 成员：零初始化 → 常量初始化 → 动态初始化。对象模型篇写过跨翻译单元顺序未指定。寿命到程序结束，析构按构造反序。

```cpp
int g = 1;                          // 数据段，main 之前就在
int counter() {
    static int n = 0;               // 第一次经过这里才完成动态初始化
    return ++n;
}
```

静态对象的地址稳定，可以返回指针。不要在 `exit` / 静态析构阶段再碰已经死掉的另一个静态对象。多线程里函数内静态局部的初始化 C++11 起有锁；别在里面再抢同一把可能反过来等你的锁。

只读字面量、`const` 全局整数，常进只读段。写它们是 UB，表现常常是 SIGSEGV。指针篇的 `char* s = "hi"; s[0] = 'H';` 就是在写只读段。

`thread_local` 是按线程的静态存储期：每个线程一份，线程起来时初始化，线程结束时析构。不要把 `thread_local` 对象的地址交给别的线程还假设它一直活着——那个线程一退，地址就悬。函数内 `static` 是全进程一份，`thread_local` 是每线程一份，别混。

#### 3、动态存储：堆，寿命你定

`new T` / `new T[n]` / 分配器 `allocate` 向堆要一块。这块活到对应的 `delete` / `delete[]` / `deallocate`。指针变量本身可以在栈上，所指在堆上——两份存储，两份寿命。

```cpp
int* p = new int{1};                // p 在栈，*p 在堆
delete p;                           // 堆收回；p 的值还在，已经悬
p = nullptr;
```

堆允许跨函数活、允许运行时才知道大小。代价：分配可能失败（抛 `std::bad_alloc` 或返回空，看是否 `nothrow`），有碎片，有锁，比栈慢一个数量级不止。`std::vector` 把堆缓冲藏在对象里，对象走 RAII，你几乎不必手写 `new`。

进程里还有 mmap、线程局部、寄存器（`register` 在 C++17 是保留字、无语义）。工程上先分清三块：栈跟函数，静态跟进程，堆跟你写的释放点。RAII 的意思是：把释放点焊到某个栈上（或静态）对象的析构上，让「跟函数 / 跟进程」的规则替你管堆。

堆上的字节在 `delete` 之后不再是那个对象。指针变量还在，值还是那个地址，这就是悬空。语言不把指针清零。栈上那只装地址的盒子和堆上那块数据，寿命从一开始就不是绑在一起的——除非你用 RAII 把它们焊上。

mmap / brk 是堆的下层。你几乎不直接碰它们；`malloc` / `operator new` 向系统要页，再切成对象大小。页对齐的大块、文件映射，才轮到 `mmap`。那也是资源，同样要 RAII（自己写个 `Mapped` 析构 `munmap`）。本篇的堆一律指 `new` 这条线。

---

### 二、new/delete vs malloc/free

#### 1、new 不只是分配

`new T(args)` 大致三步：调用分配函数要原始字节（通常底层仍是类似 malloc 的东西）；在这块上构造 `T`；返回 `T*`。失败：分配失败抛 `std::bad_alloc`（除非 `nothrow`）；构造抛异常则先把原始字节释放再让异常继续，**不会**泄漏那块裸内存。

```cpp
struct Boom {
    Boom() { throw 1; }
};

int main() {
    try {
        Boom* p = new Boom();       // 分配成功，构造抛，内存已释放
    } catch (int) {}
}
```

开头那个泄漏不是 `new` 的构造失败，是 `new` **已经返回**之后，你把指针放进局部变量，再在别的代码里抛——那时对象已经构造成功，语言只负责析构自动对象，不负责追你手里的裸指针。

`delete p`：对非空指针先析构，再调释放函数。`delete nullptr` 合法，什么都不做。`new T[n]` 配 `delete[] p`：按反序析构 n 个元素再释放。`new` 配 `delete[]`、`new[]` 配 `delete`，UB。数组 new 会在块前头记个数（实现细节），用错释放函数会把个数当数据、或漏析构。

```cpp
int* a = new int[3]{};
delete[] a;
// delete a;                        // UB
```

`new int` 默认初始化（垃圾）；`new int()` / `new int{}` 值初始化（0）。入门篇写过。class 类型 `new T` 调默认构造。

定位 new：`new (ptr) T(args)` 在已有字节上构造，**不分配**。配对的是显式析构 `ptr->~T()`，不是 `delete ptr`——`delete` 会再调释放函数，而这块可能来自栈、来自 malloc、来自池。容器、`optional`、任何「先有存储再有对象」的地方都是定位 new。忘记析构：非平凡类型的资源漏。析构后当活对象用：UAF。

```cpp
alignas(T) unsigned char buf[sizeof(T)];
T* p = new (buf) T{};
p->~T();                            // 不是 delete p
```

#### 2、malloc 只买字节

`malloc(n)` 返回 `void*`，不对任何对象构造。失败返回 `nullptr`，不抛。`free(p)` 不析构。`malloc(0)` 实现定义，可能空可能非空不可写。对齐至少适合 max_align_t；过对齐类型要用 `aligned_alloc` / 重载 `new`。

```cpp
int* p = static_cast<int*>(std::malloc(sizeof(int)));
if (!p) return;
*p = 1;                             // 开始对象寿命（平凡类型）
std::free(p);

auto* s = static_cast<std::string*>(std::malloc(sizeof(std::string)));
if (!s) return;
new (s) std::string("hi");          // 定位 new：在已有字节上构造
s->~basic_string();                 // 必须手动析构
std::free(s);
```

对非平凡类型，`malloc` 之后必须定位 `new` 才有对象，`free` 之前必须显式析构。漏一步：要么没对象却当对象用，要么析构没跑资源漏。这就是为什么 C++ 代码用 `new`/`delete` 或容器，不要把 `malloc` 当通用对象工厂。

`realloc` 可能搬内存。平凡字节缓冲可以；活着的 C++ 对象被搬走，指针全悬，析构跑在错误地址上。不要 `realloc` 含 `std::string` 的数组。

#### 3、混用、nothrow、自定义 new

`new` 来的指针 `free`，`malloc` 来的指针 `delete`，UB。两边的元数据、对齐、调试填充都不保证兼容，即便今天碰巧能跑。

```cpp
int* p = new int{1};
// std::free(p);                    // UB
std::unique_ptr 之类才是正道，见后文点到为止。

int* q = static_cast<int*>(std::malloc(4));
// delete q;                        // UB
std::free(q);
```

`new (std::nothrow) T` 分配失败返回 `nullptr`，仍可能在构造阶段抛。返回值要查空。一般项目选异常，别混。

可以重载 `operator new` / `operator delete`（class 级或全局）。调试分配器、池、对齐都走这里。写了 `new` 必须写匹配的 `delete`，数组版本也要成对。不要在生产全局 `new` 里偷偷打日志到还没构造完的 `iostream`。本篇不展开分配器；记住 `new` 表达式和 `operator new` 不是一回事——前者含构造，后者只要字节。

C 的 `malloc` 对 Python / Go 运行时是内部细节。C++ 把「要字节」和「当对象」拆开，RAII 管的是对象，不是字节。

`operator new(sizeof(T))` 只要字节，返回 `void*`，失败抛。`new T` 表达式在这之后还要构造。调试时在重载的 `operator new` 里打断点，看到的是「要字节」那一层，看不到构造。泄漏报告里的栈常常停在分配函数，真正漏的是「拿到指针之后没进对象」。

---

---

## 第二部分 · 野指针、double free、UAF

> 来源：`基础/内存与RAII.md`
### 五、野指针、double free、UAF

#### 1、野指针：值不是合法地址

未初始化的指针、已经释放仍留着的指针、指向已经结束寿命的对象的指针，解引用都是 UB。习惯上「野指针」偏未初始化，「悬空」偏释放之后，工程上一起消灭。

```cpp
int* p;                             // 局部未初始化，值是垃圾
// *p = 1;                          // UB

int* q = new int{1};
delete q;
// *q = 2;                          // UAF
q = nullptr;                        // 之后 delete q 安全，*q 仍 UB（空）

int* dangle() {
    int n = 1;
    return &n;                      // 栈槽收回
}
```

对策：声明立刻初始化成有效地址或 `nullptr`。释放后置空（仅当这是最后一个副本）。不要返回局部地址。不要存指向 `vector` 元素的指针再 `push_back`——扩容会使指针悬空。`string` 的 `c_str()` 同样，下一次改 `string` 就悬。

```cpp
std::vector<int> v{1, 2, 3};
int* p = &v[0];
v.push_back(4);                     // 可能扩容，p 悬空
const char* cs = std::string{"x"}.c_str();  // 临时 string 已死
```

成员里存 `T*` 指向自己的另一个成员，移动后指针可能仍指着源对象的成员——移动构造必须重绑。能存偏移 / 下标就别存内部指针。

Debug 下未初始化指针常是 `0xCCCCCCCC`，一解引用就炸。Release 可能「能跑」——这是 UB，不是修好。入门篇的未初始化 `int` 同一类。

#### 2、double free：两个释放点认同一块

```cpp
int* p = new int{1};
int* q = p;                         // 浅拷，两个人都觉得自己拥有
delete p;
delete q;                           // double free
```

堆元数据被拆两次，下一次分配可能崩在毫无关系的 `new` 上，现场离犯罪点很远。默认拷贝一个攥着 `int*` 的 class，就是这条。对象模型的三法则针对它：要么深拷一份新缓冲，要么禁止拷贝，要么把指针换成 `unique_ptr` 让拷贝编译失败。

`delete p; delete p;` 在 `p` 没置空时也是 double free。置空后第二次 `delete nullptr` 合法。置空救不了 `q` 那个副本。所有权不能靠「记得置空」维持，要靠类型：独占用 `unique_ptr`，观察用裸指针且不 `delete`。

`new[]` / `delete` 混用有时表现为 double free 或漏析构，归类为「释放函数不匹配」。成对写，或不要写，交给 `vector`。

异常路径上的 double free：拷贝赋值先 `delete[] p` 再 `new`，`new` 抛了之后对象里 `p` 已经是释放过的地址，析构再 `delete[]` 一次。对象模型篇的「先造新再放旧」就是挡这个。RAII 成员（`unique_ptr`、`vector`）把顺序藏进它们自己的赋值，你少写一次就少错一次。

#### 3、UAF：释放后再碰

use-after-free：`delete` 之后经任何还活着的指针 / 引用读写那块。堆可能已经把字节发给别人，你写的是别人的对象——数据损坏，不一定立刻崩。

```cpp
struct Node { int v; Node* next; };
Node* p = new Node{1, nullptr};
Node* alias = p;
delete p;
alias->v = 2;                       // UAF
```

悬空引用同一回事：`int& r = *p; delete p; r = 3;`。引用不能置空，更难事后标记。所以引用的合同是「绑定期间对象活着」，不要绑堆上即将交出的对象。

迭代器、指针、引用失效：`vector` 扩容、`erase`、`string` 增长。标准为每种容器写了失效规则。循环里 `erase` 必须用返回的下一个迭代器，不能再用旧的。

```cpp
std::vector<int> v{1, 2, 3, 4};
for (auto it = v.begin(); it != v.end(); ) {
    if (*it % 2 == 0) it = v.erase(it);     // erase 返回下一个
    else ++it;
}
```

`std::list` 删除只让被删的迭代器失效，`vector` 删除让其后全部失效。选容器时这是合同的一部分，不只是「快不快」。ASAN 对堆 UAF 很灵，对栈 UAF、迭代器失效也常能抓到；编译加 `-fsanitize=address` 应当成为本地默认，不是出事了才开。

工具：ASAN（`-fsanitize=address`）抓堆 UAF、double free、部分泄漏；未初始化用 MSAN 或 `valgrind`；UBSAN 抓空引用、越界下标。本机复现优先 ASAN，不要只靠「我看代码觉得没问题」。

野指针 / double free / UAF 不是三种无关的 C 题，是所有权没焊上的三种症状：没主人（野）、两个主人（double free）、主人已经死了还在用（UAF）。RAII + 清楚的观察者合同，是同一剂药。

还有一类「看起来像泄漏其实是还活着」：静态容器、全局 cache、单例里的 `new` 从不 `delete`——进程结束操作系统收回，ASAN 仍可能报。要干净就给单例一个析构，或故意泄漏并在注释里写「进程级缓存」。不要把「反正进程要退」当成函数里每次 `new` 都不 `delete` 的理由。

---

---

## 第三部分 · 对照、易错点与可跑实验

> 来源：`基础/内存与RAII.md`
### 六、对照、易错点和一份能跑的实验

Python：对象在堆上，名字是引用计数里的一条边，`del` 只是去掉边。Go：逃逸分析 + GC，`defer` 管非内存资源。C++：栈对象跟作用域，堆对象跟 `delete` 或跟某个栈对象的析构。没有第三种「语言替你扫」的默认路径。`new` 返回之后，所有权必须立刻进 RAII 对象。异常安全的底线是析构能跑；强保证再加「失败则旧状态不动」。

对照一张表：

| | 分配 | 释放 | 失败 | 对象寿命 |
| --- | --- | --- | --- | --- |
| 栈 | 进作用域 | 析构 + 收帧 | 不涉及堆失败 | 作用域 |
| `new` / `delete` | 分配 + 构造 | 析构 + 释放 | 抛 / nothrow 空 | 到 `delete` |
| `malloc` / `free` | 只要字节 | 不析构 | 返回空 | 你当它是对象的那段 |
| RAII 对象 | 构造里拿 | 析构里放 | 构造抛则没对象 | 跟对象 |

智能指针只是表里最后一行的一种实现。`unique_ptr` 独占，`shared_ptr` 共享，裸指针观察。本篇不把它们当新语言特性讲——存储期仍是那三块。

易错点：

- `new` 成功、中间 `throw` / `return`，裸 `delete` 走不到。
- `new[]` 配 `delete`，`malloc` 配 `delete`。
- 默认拷贝带指针的类，两个析构抢一块。
- 析构里抛异常。
- 释放后指针副本还在，继续 `*`。
- 返回局部地址。
- `vector<T*>` 当拥有者，只清了指针数组。
- 追求强保证却原地改到一半才 `new` 失败。
- 用 `realloc` 搬活着的 C++ 对象。
- 定位 new 之后 `delete`，或忘记显式析构。
- `lock` / `unlock` 手写配对，中间 `throw`。
- 赋值先 `delete` 再 `new`，`new` 抛了 double free。

把泄漏、RAII、三档保证、三类 bug 串进一个文件。`g++ -std=c++17 -O0 -Wall -Wextra -o raii raii.cpp && ./raii`：

```cpp
// raii.cpp — 栈堆、new vs 泄漏、RAII、拷贝并交换。C++17。
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

struct Slot {
    int* p;
    explicit Slot(int v) : p(new int{v}) {}
    ~Slot() { delete p; }
    Slot(const Slot&) = delete;
    Slot& operator=(const Slot&) = delete;
    Slot(Slot&& o) noexcept : p(o.p) { o.p = nullptr; }
    Slot& operator=(Slot&& o) noexcept {
        if (this == &o) return *this;
        delete p;
        p = o.p;
        o.p = nullptr;
        return *this;
    }
};

struct Buffer {
    int* p_{nullptr};
    std::size_t n_{0};
    Buffer() = default;
    explicit Buffer(std::size_t n) : p_(new int[n]{}), n_(n) {}
    ~Buffer() { delete[] p_; }
    Buffer(const Buffer& o) : Buffer(o.n_) {
        std::copy(o.p_, o.p_ + n_, p_);
    }
    Buffer(Buffer&& o) noexcept : p_(o.p_), n_(o.n_) {
        o.p_ = nullptr;
        o.n_ = 0;
    }
    void swap(Buffer& o) noexcept {
        using std::swap;
        swap(p_, o.p_);
        swap(n_, o.n_);
    }
    Buffer& operator=(Buffer o) {
        swap(o);
        return *this;
    }
    std::size_t size() const { return n_; }
};

int g_static = 7;

void may_throw(bool boom) {
    Slot s{42};
    if (boom) throw std::runtime_error("boom");
    (void)s;
}

int main() {
    int stack_n = 1;
    int* heap_n = new int{2};
    std::cout << "stack=" << stack_n
              << " heap=" << *heap_n
              << " static=" << g_static << "\n";
    delete heap_n;

    int* z = new int{};                 // 值初始化 0
    int* g = new int;                   // 默认初始化，不打印 *g
    std::cout << "value_init=" << *z << "\n";
    delete z;
    delete g;

    try {
        may_throw(true);
    } catch (const std::runtime_error& e) {
        std::cout << "caught=" << e.what() << " (Slot still released)\n";
    }

    Buffer a{3};
    Buffer b = a;                       // 拷贝，独立缓冲
    a = Buffer{5};                      // 按值赋值，强保证拼法
    std::cout << "a=" << a.size() << " b=" << b.size() << "\n";

    auto p = std::unique_ptr<int>(new int{9});  // RAII 应用；生产用 make_unique
    std::cout << "unique=" << *p << "\n";

    std::vector<int> xs{1, 2, 3};
    xs.push_back(4);                    // 缓冲在堆，所有权在 xs
    std::cout << "vec=" << xs.size() << "\n";
}
```

跑完对照：栈、堆、静态三块都能读到确定值；`new int{}` 是 0；`may_throw(true)` 抛了之后程序仍活着——`Slot` 的析构把 `new` 配上了 `delete`；`Buffer` 拷贝后各有各的长度，赋值换成 5 不影响副本；`unique_ptr` 出作用域即释放。开头那种「`delete` 走不到」的写法，只要指针不进对象，就会在 `throw` 时少一次释放。名字仍是盒子：栈上的盒子跟作用域死，堆上的盒子跟所有者的析构死。RAII 把第二只盒子的钥匙放进第一只盒子里。

编译加上 `-fsanitize=address` 再跑一遍，故意写的泄漏路径会被打出来，RAII 路径应当干净。这不是可选作业——本篇列的三类 bug，ASAN 比 code review 更早发现。

虚函数、模板、STL 容器的失效规则，都建立在这套所有权上。资源进对象，观察者不当所有者，异常路径上析构仍能跑——这三句够把本篇用在后端代码里。

手写 `new` 的检查清单：立刻交给 RAII 对象；`new`/`delete`、`new[]`/`delete[]`、`malloc`/`free` 各自成对，不混；构造失败让成员析构去收已经拿到的资源；赋值先造新再放旧；析构不抛。能交给 `vector` / `string` / `unique_ptr` 的，不要出现在这份清单上——零法则比五法则更安全。后端代码里泄漏、UAF、锁没放，多半不是「忘了写 delete」，是「指针没进对象」。把钥匙放进盒子，盒子出作用域时钥匙一起走。

入门篇钉盒子，对象模型钉盒子内部和特殊成员，指针篇钉三种形参和值类别，本篇钉盒子在哪一块地、谁在离开时收摊。四篇是同一件事的四个切面。

---

## 第四部分 · new 与 malloc 深度对比

> 来源：`专题笔记/语言点/new与malloc.md`
### 1、基本区别

#### malloc

`malloc` 是 C 和 C++ 标准库中的一个函数，用于从堆中分配一块未初始化的连续内存区域。

函数原型：

```c
void *malloc (size_t __size)
```

其中 `size` 参数指定了所需分配的字节数。

`malloc` 成功时返回一个 `void*` 类型的指针，指向已分配的空间；如果分配失败，则返回 `NULL`。

由于返回的是 `void*`，在 C++ 中通常需要将其强制转换为目标类型的指针。

`malloc` 不会自动初始化分配的内存，也不会调用任何构造函数或析构函数，这意味着必须手动初始化这块内存才能安全地使用它。

#### new

`new` 是 C++ 中的一个关键字兼操作符，用于动态地从自由存储区（free store）上为对象分配内存空间，并自动调用该对象的构造函数进行初始化。

函数原型：

```cpp
void* operator new(std::size_t)
void* operator new[](std::size_t)
```

它不仅负责分配内存，还确保对象被正确地构造。

`new` 返回的是一个指向所创建对象的具体类型指针，因此不需要显式的类型转换。

此外，当内存分配失败时，`new` 会抛出 `std::bad_alloc` 异常而不是返回 `NULL`。

对于数组，C++ 提供了 `new[]` 操作符，它可以分配一个指定类型的对象数组，并为每个元素调用构造函数。相应的，释放由 `new[]` 分配的内存应当使用 `delete[]`，以确保每个对象的析构函数都被调用。

其实上面这些已经足矣，在面试过程中清晰的回答出来就没有什么问题。

不过以下这些问题点还是要注意的。

### 2、内存分配失败的行为

#### malloc

当 `malloc` 无法分配足够的内存时，它返回 `nullptr`（在 C++ 中为 `NULL`）。

需要显式地检查返回值是否为 `nullptr` 来判断内存是否分配成功。

#### new

默认情况下，`new` 如果内存分配失败，会抛出 `std::bad_alloc` 异常。不需要显式检查返回值。

如果希望 `new` 在分配失败时返回 `nullptr`，可以使用 `new(std::nothrow)` 版本。

```cpp
int* p = new(std::nothrow) int;
if (!p) {
    // 内存分配失败的处理
}
```

### 3、内存释放

`malloc` 使用 `free` 来释放内存。

`new` 使用 `delete` 来释放内存。

**注意：** 一定要匹配使用 `malloc` 和 `free`，以及 `new` 和 `delete`。不能混用 `malloc/free` 和 `new/delete`，否则会引发内存错误。

```bash
int* p = (int*)malloc(sizeof(int)); // malloc 分配
free(p);                             // 使用 free 释放

int* p2 = new int;                  // new 分配
delete p2;                          // 使用 delete 释放
```

错误示范：

```c
int* p = (int*)malloc(sizeof(int)); 
delete p;  // 错误！应该使用 free(p)
```

### 4、构造函数的调用

**`malloc`** 只分配内存，但不会调用对象的构造函数。

**`new`** 在分配内存的同时会调用对象的构造函数。这是 C++ 的一大特点，因为 C++ 是面向对象的语言，对象的构造函数和析构函数非常重要。

```cpp
class MyClass {
public:
    MyClass() { std::cout << "Constructed\n"; }
};

MyClass* p = new MyClass; // 调用构造函数
```

### 5、使用场景

`malloc` 是 C 风格的内存分配方式，通常在 C++ 中不推荐使用，因为它不调用构造函数，不能直接初始化对象。它更多的用于 C 风格的代码，或者一些 C 和 C++ 混合开发的场景中。

`new` 是 C++ 专用的动态内存分配方式，广泛用于 C++ 中，特别是在需要创建对象的动态实例时（即堆上的对象）。C++ 中的对象管理通常依赖 `new` 和 `delete` 来确保构造函数和析构函数的正确调用。

### 6、内存对齐与类型安全

**`malloc`** 返回的是 `void*` 类型，需要显式地转换为目标类型指针，这可能会导致类型不安全的操作。

**`new`** 返回的是目标类型的指针（例如 `int*`），它会自动进行类型安全的转换，避免了类型不匹配的问题。

---

## 补充 · C++ 内存模型与动态内存管理

> 来源：`专题笔记/深度/内存管理.md` 第 17-322 行

### 一、C++内存模型

理解C++程序在运行时如何组织和使用内存，是掌握内存管理的第一步。

操作系统为每个运行的程序分配了一块独立的虚拟地址空间。在这块虚拟地址空间中，C++程序通常会将内存划分为几个逻辑区域，每个区域都有其独特的用途、生命周期和管理方式。

这些区域共同构成了C++程序的内存模型。

![进程虚拟地址：高地址栈，低地址代码](../../image/process-layout.svg)

#### 1.1、内存区域的划分：五大"段"的职责

典型的C++程序内存布局可以细分为以下几个主要区域（或称"段"）：

1.  代码段（Text Segment / Code Segment）
2.  数据段（Data Segment / Initialized Data Segment）
3.  BSS段（Block Started by Symbol Segment / Uninitialized Data Segment）
4.  堆（Heap）
5.  栈（Stack）

##### 1.1.1、代码段（Text Segment）

代码段，顾名思义，是存储程序执行代码的区域。它包含了CPU执行的所有机器指令。

这部分内存在程序加载时被操作系统分配，并且通常是只读的，以防止程序在运行时意外修改自身的指令，从而提高程序的稳定性和安全性。

此外，只读特性也使得多个相同程序的实例可以共享同一份代码段，从而节省内存。

*   存储内容：编译后的机器指令、只读常量（某些编译器可能将字符串字面量也放入此区域）。
*   生命周期：贯穿整个程序的运行期间。
*   读写权限：只读。
*   特点：可共享、防止修改。

##### 1.1.2、数据段（Data Segment）

数据段，也称为已初始化数据段，用于存储程序中已初始化（即在定义时赋了初值）的全局变量和静态变量（包括全局静态变量和局部静态变量）。

这部分内存在程序启动时分配，并在程序结束时由系统自动释放。

* 存储内容：已初始化的全局变量、已初始化的静态变量。

* 生命周期：贯穿整个程序的运行期间。

* 读写权限：可读写。

* 示例：

  ```cpp
  int global_initialized_var = 10; // 存储在数据段
  static int static_initialized_var = 20; // 存储在数据段
  ```

##### 1.1.3、BSS段（Block Started by Symbol Segment）

BSS段，也称为未初始化数据段，用于存储程序中未初始化（即在定义时未赋初值）的全局变量和静态变量。

与数据段类似，这部分内存在程序启动时分配，并在程序结束时由系统自动释放。

操作系统在加载程序时，会将BSS段中的所有变量自动初始化为零（或空指针、浮点零等）。

这样做的好处是，可执行文件中不需要存储这些零值，从而减小了可执行文件的大小。

* 存储内容：未初始化的全局变量、未初始化的静态变量。

* 生命周期：贯穿整个程序的运行期间。

* 读写权限：可读写。

* 特点：程序启动时自动清零。

* 示例：

  ```cpp
  int global_uninitialized_var; // 存储在BSS段，程序启动时自动初始化为0
  static int static_uninitialized_var; // 存储在BSS段，程序启动时自动初始化为0
  ```

##### 1.1.4、堆（Heap）

堆是C++程序中唯一一块由程序员手动管理的内存区域。它用于存储动态分配的数据，即那些在编译时无法确定大小或生命周期，需要在程序运行时根据需求动态分配和释放的数据。

C++中通过 `new` 和 `delete` 运算符（或C语言的 `malloc` 和 `free` 函数）来在堆上分配和释放内存。

堆内存的生命周期完全由程序员控制，从分配到显式释放为止。

这种灵活性是C++强大之处，但也带来了内存泄漏、野指针、重复释放等诸多内存问题的风险。

*   存储内容：通过 `new`、`malloc` 等动态分配的内存。
*   生命周期：从分配到显式释放。
*   读写权限：可读写。
*   特点：手动管理、灵活性高、易产生内存问题、分配速度相对较慢。
*   增长方向：通常从低地址向高地址增长。

##### 1.1.5、栈（Stack）

栈是程序运行时由编译器自动管理的一块内存区域。它主要用于存储局部变量、函数参数、函数返回地址、以及函数调用上下文等。栈内存的分配和回收遵循"先进后出"（LIFO）的原则。

当函数被调用时，系统会在栈上为该函数创建一个"栈帧"，将局部变量和参数等压入栈中；当函数执行完毕返回时，这些数据会随着栈帧的销毁而自动弹出并销毁。

这种自动管理机制使得栈内存的使用非常高效，且不易产生内存泄漏。

*   存储内容：函数局部变量、函数参数、返回地址、寄存器上下文等。
*   生命周期：与函数调用周期绑定，函数结束即销毁。
*   读写权限：可读写。
*   特点：自动管理、高效、有限大小（可能栈溢出）、局部性强。
*   增长方向：通常从高地址向低地址增长。

#### 1.2、内存布局总览与增长方向

为了更直观地理解上述内存区域在虚拟地址空间中的相对位置和增长方向，用下图来表示一个典型的C++程序内存布局：

![C++内存分布](https://cdn.jsdelivr.net/gh/aqjsp/photos/image-20250730190559119.png)

关键点总结：

*   栈和堆的相对位置：栈和堆通常位于虚拟地址空间的两端，并向中间"生长"。这种设计使得它们可以充分利用中间的空闲空间，当程序需要更多栈空间或堆空间时，它们可以向中间扩展，直到相遇为止。
*   内存增长方向：
    *   栈：从高地址向低地址增长（向下增长）。
    *   堆：从低地址向高地址增长（向上增长）。
*   只读与可读写：代码段通常是只读的，而数据段、BSS段、堆和栈都是可读写的。

### 二、动态内存管理：`new`、`delete` 与 `malloc`、`free`

在C++中，当我们需要在程序运行时根据实际需求分配内存时，就需要用到动态内存管理。这主要通过C++的 `new` 和 `delete` 运算符以及C语言的 `malloc` 和 `free` 函数来实现。

虽然它们都能进行动态内存操作，但在C++语境下，它们有着本质的区别和各自的最佳使用场景。

#### 2.1、`new` 和 `delete`

`new` 和 `delete` 是C++语言层面的运算符，它们不仅负责内存的分配和释放，更重要的是，它们还与对象的构造函数和析构函数紧密结合，提供了类型安全和对象生命周期管理的便利。

##### 2.1.1、`new` 运算符的工作原理

当执行 `new Type` 或 `new Type[size]` 时，会发生以下关键步骤：

1. 调用 `operator new` (或 `operator new[]`)：

   *   首先，`new` 运算符会调用全局的 `operator new` 函数（对于单个对象）或 `operator new[]` 函数（对于数组）。
   *   这些底层函数负责向操作系统（或更准确地说，是向C++运行时库的内存管理器）请求一块足够大小的原始内存空间。如果内存分配失败，`operator new` 默认会抛出 `std::bad_alloc` 异常（除非使用 `nothrow` 版本）。

2. 内存初始化与对象构造：

   *   如果内存分配成功，`new` 运算符会在分配到的原始内存上，为 `Type` 类型的对象调用其**构造函数**。
   *   对于非POD（Plain Old Data）类型，这意味着对象的成员变量会被正确初始化，虚函数表指针（如果存在）也会被设置。
   *   对于数组，`new[]` 会对数组中的每个元素依次调用其构造函数。

3. 返回指向对象的指针：

   最后，`new` 运算符返回一个指向新创建（并已构造）对象的指针。

示例：

```cpp
#include <iostream>
#include <string>

class MyClass {
public:
    int id;
    std::string name;

    MyClass(int i, const std::string& n) : id(i), name(n) {
        std::cout << "MyClass 构造函数被调用: ID = " << id << ", Name = " << name << std::endl;
    }

    ~MyClass() {
        std::cout << "MyClass 析构函数被调用: ID = " << id << ", Name = " << name << std::endl;
    }
};

int main() {
    // 分配单个对象
    MyClass* objPtr = new MyClass(1, "ObjectA"); // 1. 调用 operator new 分配内存
                                               // 2. 调用 MyClass(1, "ObjectA") 构造函数

    // 分配对象数组
    MyClass* objArray = new MyClass[2]{{2, "ObjectB"}, {3, "ObjectC"}}; // 1. 调用 operator new[] 分配内存
                                                                     // 2. 依次调用 MyClass 构造函数

    // ... 使用 objPtr 和 objArray ...

    // 释放内存
    delete objPtr;   // 1. 调用 objPtr 指向对象的析构函数
                     // 2. 调用 operator delete 释放内存

    delete[] objArray; // 1. 依次调用 objArray 中每个对象的析构函数
                       // 2. 调用 operator delete[] 释放内存

    return 0;
}
```

##### 2.1.2、`delete` 运算符的工作原理

当执行 `delete ptr` 或 `delete[] ptr` 时，会发生以下关键步骤：

1.  对象析构：
    *   首先，`delete` 运算符会调用 `ptr` 所指向对象的析构函数。这确保了对象在内存被回收之前，能够执行必要的清理工作，例如释放其内部持有的资源（如文件句柄、网络连接、或其他动态分配的内存）。
    *   对于数组，`delete[]` 会对数组中的每个元素依次调用其析构函数。

2.  调用 `operator delete` (或 `operator delete[]`)：
    *   析构函数调用完毕后，`delete` 运算符会调用全局的 `operator delete` 函数（或 `operator delete[]` 函数），将之前由 `operator new` 分配的原始内存空间归还给操作系统或内存管理器。

**重要提示**：

*   匹配使用：使用 `new` 分配的内存，必须使用 `delete` 来释放；使用 `new[]` 分配的内存，必须使用 `delete[]` 来释放。不匹配使用会导致未定义行为，通常表现为内存泄漏或程序崩溃。
*   空指针安全：`delete nullptr;` 是安全的，不会引发任何操作。
*   重复释放：对同一块内存重复 `delete` 是未定义行为，极易导致程序崩溃。

##### 2.1.3、定位 new (Placement New)：在指定内存上构造对象

定位 `new` 是一种特殊的 `new` 表达式形式，它允许你在已经分配好的内存块上构造对象，而不是由 `new` 表达式本身去分配内存。它的语法是 `new (address) Type(arguments)`。

*   用途：主要用于内存池、共享内存、或者需要将对象精确放置在特定地址的场景。
*   原理：定位 `new` 不会调用 `operator new` 来分配内存，而是直接在 `address` 指向的内存上调用 `Type` 的构造函数。
*   释放：由于定位 `new` 不分配内存，因此不能使用 `delete` 来释放。你需要手动调用对象的析构函数，然后自行管理这块原始内存的释放。

示例：

```cpp
#include <iostream>
#include <new> // 包含 placement new 所需的头文件

class MyData {
public:
    int value;
    MyData(int v) : value(v) {
        std::cout << "MyData 构造函数: " << value << std::endl;
    }
    ~MyData() {
        std::cout << "MyData 析构函数: " << value << std::endl;
    }
};

int main() {
    // 1. 预先分配一块原始内存
    char buffer[sizeof(MyData)]; // 在栈上分配一个足够大的缓冲区
    // 或者从堆上分配：void* buffer = ::operator new(sizeof(MyData));

    // 2. 在 buffer 上构造 MyData 对象
    MyData* obj = new (buffer) MyData(123); 

    std::cout << "对象值: " << obj->value << std::endl;

    // 3. 手动调用析构函数
    obj->~MyData(); 

    // 4. 如果 buffer 是从堆上分配的，需要手动释放原始内存
    // ::operator delete(buffer); 

    return 0;
}
```

#### 2.2、`malloc` 和 `free`

`malloc` 和 `free` 是C标准库函数，它们只负责内存的分配和释放，不涉及对象的构造和析构。它们返回的是 `void*` 类型指针，需要进行强制类型转换。

在C++中，通常推荐使用 `new` 和 `delete`，但了解 `malloc` 和 `free` 仍然很重要，尤其是在与C代码交互或进行底层内存操作时。

*   `malloc(size_t size)`：分配 `size` 字节的内存。如果成功，返回指向分配内存起始地址的 `void*` 指针；如果失败，返回 `nullptr`。
*   `free(void* ptr)`：释放 `ptr` 指向的内存。`ptr` 必须是由 `malloc`、`calloc` 或 `realloc` 返回的指针。释放 `nullptr` 是安全的。

示例：

```cpp
#include <iostream>
#include <cstdlib> // 包含 malloc 和 free

int main() {
    int* arr = (int*)malloc(5 * sizeof(int)); // 分配 5 个 int 的内存
    if (arr == nullptr) {
        std::cerr << "内存分配失败！" << std::endl;
        return 1;
    }

    for (int i = 0; i < 5; ++i) {
        arr[i] = i * 10;
        std::cout << arr[i] << " ";
    }
    std::cout << std::endl;

    free(arr); // 释放内存
    arr = nullptr; // 避免野指针

    return 0;
}
```

#### 2.3、`new/delete` 与 `malloc/free` 的对比

理解 `new/delete` 和 `malloc/free` 之间的区别至关重要，这决定了你在C++中如何选择合适的内存管理工具。

| 特性          | `new` / `delete`                                             | `malloc` / `free`                                  |
| :------------ | :----------------------------------------------------------- | :------------------------------------------------- |
| 语言层面      | C++ 运算符                                                   | C 标准库函数                                       |
| 类型安全      | 类型安全，返回指定类型的指针，无需强制转换                   | 非类型安全，返回 `void*`，需要强制类型转换         |
| 对象构造/析构 | 自动调用构造函数和析构函数                                   | 不调用构造函数和析构函数，只分配/释放原始内存      |
| 异常处理      | 默认抛出 `std::bad_alloc` 异常（可使用 `nothrow` 版本）      | 返回 `nullptr` 表示失败，不抛出异常                |
| 内存大小      | 自动计算所需类型的大小                                       | 需要手动指定分配的字节数                           |
| 数组处理      | `new[]` 和 `delete[]` 专门用于数组，确保每个元素都被构造/析构 | `malloc` 分配数组内存，但不会调用元素构造/析构函数 |

*总结*

在C++中，除非有特殊原因（如与C库交互、实现自定义内存池等），否则*强烈推荐使用 `new` 和 `delete`* 来进行动态内存管理，因为它们提供了更高级别的抽象、类型安全以及自动的对象构造和析构，这对于管理复杂对象的生命周期至关重要。

---

## 补充 · 常见内存问题的诊断与防范

> 来源：`专题笔记/深度/内存管理.md` 第 654-773 行

### 四、常见内存问题诊断与防范

尽管智能指针和RAII原则极大地简化了C++内存管理，但内存问题依然是C++开发中不可忽视的挑战。

理解这些问题的本质、症状以及如何诊断和防范它们，是编写高质量C++代码的关键。

#### 4.1、内存泄漏（Memory Leak）

内存泄漏是指程序在申请内存后，未能及时释放不再使用的内存，导致系统内存的浪费。长时间运行的程序如果存在内存泄漏，最终可能耗尽系统资源，导致程序性能下降甚至崩溃。

*   产生原因：
    *   忘记 `delete`：最常见的原因，使用 `new` 分配了内存，但忘记使用 `delete` 释放。
    *   指针重新赋值：在释放旧内存之前，将指向动态分配内存的指针重新赋值，导致旧内存的地址丢失，无法释放。
    *   异常安全问题：在 `new` 和 `delete` 之间发生异常，导致 `delete` 语句未被执行。
    *   容器未清理：将动态分配的对象放入容器，但容器销毁时未正确释放这些对象（例如，存储原始指针的容器）。
    *   循环引用：`shared_ptr` 之间形成循环引用，导致引用计数永远无法归零。

*   预防措施：
    1.  优先使用栈内存和局部变量：对于生命周期与函数作用域绑定的数据，优先使用栈分配。
    2.  拥抱智能指针：这是预防内存泄漏最有效的方法，尤其是 `unique_ptr` 和 `shared_ptr`。
    3.  遵循RAII原则：将所有资源的获取和释放封装在类的构造函数和析构函数中。
    4.  使用 `std::make_unique` 和 `std::make_shared`：它们能更好地保证异常安全。
    5.  定期代码审查：检查 `new` 和 `delete` 的匹配使用。
    6.  使用内存泄漏检测工具：如 Valgrind、AddressSanitizer 等。

#### 4.2、野指针与悬空指针

*   悬空指针：指向一块曾经有效，但现在已经被释放的内存区域的指针。当这块内存被系统回收并可能被重新分配给其他用途时，通过悬空指针访问将导致未定义行为。
*   野指针：指向一个不确定或随机内存地址的指针。野指针通常是由于未初始化或非法操作（如越界访问）造成的。通过野指针访问内存是极其危险的，几乎必然导致程序崩溃或数据损坏。

*   产生原因：
    *   内存释放后未置空：`delete ptr;` 后，`ptr` 仍然指向已释放的内存。
    *   局部变量地址返回：函数返回局部变量的地址，而局部变量在函数结束后被销毁。
    *   越界访问：数组或缓冲区越界访问可能导致指针指向非法区域。
    *   未初始化指针：声明指针后未初始化就使用。

*   预防措施：
    1.  指针初始化：声明指针时，立即将其初始化为 `nullptr` 或一个有效的地址。
    2.  释放后置空：在 `delete` 内存后，立即将指针设置为 `nullptr`。这是一个非常重要的习惯。
    3.  使用智能指针：智能指针从根本上避免了悬空指针和野指针的产生，因为它们自动管理内存的生命周期。
    4.  避免返回局部变量的地址或引用。
    5.  使用容器和算法：标准库容器（如 `std::vector`）和算法提供了安全的内存管理和边界检查。

#### 4.3、重复释放

重复释放是指对同一块动态分配的内存区域进行多次释放操作。

这是一种严重的内存错误，通常会导致程序崩溃（例如，`double free or corruption` 错误），因为操作系统或内存管理器会检测到对已释放内存的再次操作，从而触发保护机制。

*   产生原因：
    *   指针未置空：`delete ptr;` 后，`ptr` 未置空，再次 `delete ptr;`。
    *   多个原始指针指向同一块内存：多个原始指针共享同一块内存，其中一个释放后，其他指针再次释放。
    *   拷贝构造函数/赋值运算符未正确实现：对于包含原始指针的类，如果未实现深拷贝或移动语义，默认的浅拷贝可能导致多个对象共享同一块内存，并在析构时重复释放。

*   预防措施：
    1.  释放后置空：在 `delete` 内存后，立即将指针设置为 `nullptr`。
    2.  使用智能指针：`unique_ptr` 保证独占所有权，`shared_ptr` 通过引用计数避免重复释放。
    3.  遵循"三/五/零法则"：对于包含动态分配内存的类，如果需要自定义析构函数，通常也需要自定义拷贝构造函数、拷贝赋值运算符（"三法则"），在C++11后，还需要考虑移动构造函数和移动赋值运算符（"五法则"）。如果不需要自定义，则使用默认的（"零法则"）。
    4.  匹配 `new/delete` 和 `malloc/free`：不要混用，例如 `new` 分配的用 `delete` 释放，`malloc` 分配的用 `free` 释放。

#### 4.4、内存碎片

内存碎片是指内存被分配和释放后，产生了大量不连续的小块空闲内存。

虽然总的空闲内存可能很多，但由于没有足够大的连续空闲块，导致无法满足后续大块内存的分配请求，从而降低内存利用率和分配效率。

*   类型：
    *   内部碎片：分配的内存大于实际需求，多余的部分无法被其他程序使用（例如，内存分配器通常按固定大小的块分配内存）。
    *   外部碎片：内存被频繁分配和释放后，产生大量不连续的小空闲块，导致无法分配大块连续内存。

*   预防措施：
    1.  减少频繁的小对象动态分配：尽可能使用栈内存，或一次性分配大块内存。
    2.  使用内存池（Memory Pool）：对于频繁创建和销毁的同类型小对象，预先分配一大块内存，然后从这块内存中进行小块分配和回收，可以有效减少碎片。
    3.  对象复用：避免频繁创建和销毁对象，通过对象池或重置对象状态来复用。
    4.  选择合适的内存分配策略：了解不同内存分配器的特点，选择适合应用场景的分配策略。

#### 4.5、内存对齐

内存对齐是计算机体系结构中的一个重要概念。处理器在访问内存时，通常会以字（Word）为单位进行存取。

如果数据没有按照其类型大小的整数倍地址进行存储，处理器可能需要进行多次内存访问才能读取完整的数据，或者根本无法访问，从而降低访问效率。

编译器会自动进行内存对齐，但理解其原理有助于我们编写更高效的代码。

*   原理：为了提高内存访问效率，编译器会确保结构体成员、局部变量等数据存储在特定地址的倍数上。
*   影响：
    *   性能：未对齐的访问可能导致性能下降，甚至在某些体系结构上引发硬件异常。
    *   内存占用：为了对齐，编译器可能会在结构体成员之间插入填充字节（padding），导致结构体实际占用内存大于成员大小之和。

*   最佳实践：
    1.  理解默认对齐规则：了解编译器和平台默认的内存对齐规则（例如，`sizeof` 和 `alignof` 运算符）。
    2.  合理安排结构体成员顺序：将占用空间较小的成员放在一起，或者将相同类型的成员放在一起，可以减少填充字节，从而节省内存。
    3.  避免不必要的对齐修改：除非有明确的性能或兼容性需求，否则不要手动修改默认对齐方式（如使用 `pragma pack`），这可能导致可移植性问题。

示例：结构体内存对齐

```cpp
#include <iostream>

struct S1 {
    char c;  // 1 byte
    int i;   // 4 bytes
    short s; // 2 bytes
}; // 实际大小可能是 12 字节 (1 + 3(padding) + 4 + 2 + 2(padding))

struct S2 {
    int i;   // 4 bytes
    short s; // 2 bytes
    char c;  // 1 byte
}; // 实际大小可能是 8 字节 (4 + 2 + 1 + 1(padding))

int main() {
    std::cout << "sizeof(S1): " << sizeof(S1) << std::endl;
    std::cout << "sizeof(S2): " << sizeof(S2) << std::endl;
    return 0;
}
```

通过合理安排成员顺序，`S2` 比 `S1` 节省了 4 字节内存，并且访问效率可能更高。
