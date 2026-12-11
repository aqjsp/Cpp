# RAII 与异常安全

RAII 不是「用析构函数释放资源」这么简单，它决定了你的代码在抛异常时是干净收场还是泄漏。异常安全分三档，能保到哪一档是设计决策。

> 本篇由多篇合并而成，分 2 个部分，可按需跳读。

| 部分 | 内容 |
| --- | --- |
| RAII：所有权焊在析构上 | 构造获取、析构释放；栈展开时自动回收 |
| 异常安全三档 | 基本保证、强保证、不抛保证，以及 copy-and-swap |

---

## 第一部分 · RAII：所有权焊在析构上

> 来源：`基础/内存与RAII.md`
### 三、RAII：所有权焊在析构上

#### 1、资源获取即初始化

RAII：资源在对象构造时拿到，在析构时释放。对象的自动存储期（或静态期）替你决定释放点。栈展开、提前 `return`、`break` 出循环，析构都跑。开头的 `leak()` 错在资源只进了指针，没有进对象。

```cpp
struct Slot {
    int* p;
    explicit Slot(int v) : p(new int{v}) {}
    ~Slot() { delete p; }
    Slot(const Slot&) = delete;
    Slot& operator=(const Slot&) = delete;
};

void ok() {
    Slot s{1};
    throw std::runtime_error("boom");
}                                   // ~Slot 仍跑，delete 发生
```

`Slot` 按对象模型的五法则禁止拷贝——否则两个对象 `delete` 同一块。更好是成员直接用 `std::vector` / `std::string` / 智能指针，零法则，连 `Slot` 都不必写。

文件、锁、socket、mmap 同一模式：

```cpp
struct File {
    std::FILE* fp;
    explicit File(const char* path) : fp(std::fopen(path, "rb")) {
        if (!fp) throw std::runtime_error("open");
    }
    ~File() { if (fp) std::fclose(fp); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
};
```

构造失败（没打开）不要在析构里 `fclose` 空指针——上面 `fp` 非空才关。构造抛异常时，**已经构造成功的成员**会析构，正在构造的这个类的析构不跑。成员各自 RAII，组合才安全。

锁同一套路。`std::lock_guard<std::mutex>` 构造时 `lock`，析构时 `unlock`。手写 `mu.lock(); ...; mu.unlock();` 中间 `return` / `throw` 就会把锁带走。Go 的 `defer mu.Unlock()` 是函数级；C++ 的 guard 是作用域级，块结束就放，不必等函数返回。

```cpp
void bump(std::mutex& mu, int& n) {
    std::lock_guard<std::mutex> g(mu);
    n += 1;
}                                   // 解锁发生在这里，包括抛异常时
```

#### 2、所有权：谁析构，谁释放

一块资源同一时刻只有一个所有者（独占），或有明确的共享计数（共享）。所有者是那个会在析构里释放的对象。指针、引用、观察者不管释放。

```cpp
void use(const std::string& s);     // 不拥有
void sink(std::string s);           // 按值：进来的是一份所有权（拷或移）
std::string make();                 // 返回：所有权交给调用方
```

形参 `T` 拿走一份（拷或移）；`T&` / `const T&` / `T*` 不拿走。指针篇的三种形参，在内存上就是所有权合同。返回 `T` 交所有权；返回 `T&` / `T*` 不交，调用方不得释放，且必须保证对象还活着。

容器拥有元素。`vector` 析构逐个析构元素再释放缓冲。`vector<T*>` 只拥有指针值，不拥有所指——这是最常见的假 RAII。要拥有堆上的 `T`，用 `vector<T>` 或 `vector<std::unique_ptr<T>>`。

所有权在签名里读：

```cpp
std::unique_ptr<T> make();          // 交出去
void eat(std::unique_ptr<T>);       // 吃进来
void view(const T&);                // 看看
void view(T*);                      // 看看，可能空
void borrow(T&);                    // 看看且能改，不拥有
```

`unique_ptr` 按值传就是交所有权（只能移，不能拷）。`unique_ptr<T>&` 能改指针本身（换成别的对象、释放），仍不是把所有权拷走。观察者需要「可能空」才用裸指针；确定有对象用引用。不要 `shared_ptr` 当默认形参——那是在说「我们一起拥有」，大多数 API 并没有这层意思。

#### 3、智能指针只点到是 RAII 应用

`std::unique_ptr<T>` 独占一块 `new` 出来的对象，析构 `delete`。可移动、不可拷贝。`std::shared_ptr<T>` 共享所有权，最后一个析构时 `delete`。`std::weak_ptr` 观察、不延长寿命。它们是把开头那个 `int* p = new int` 换成一个栈上对象，让栈展开能跑到 `delete`。

```cpp
void f() {
    auto p = std::make_unique<int>(1);
    throw std::runtime_error("boom");
}                                   // unique_ptr 析构，delete 发生
```

`make_unique` / `make_shared` 把分配和接管焊成一次，避免 `foo(new T, new U)` 里某一个 `new` 成功另一个抛导致泄漏（C++17 对这个求值顺序仍不保证安全，用 make 最省心）。本篇到此为止：智能指针是 RAII，不是新的存储期。引用计数、循环引用、自定义删除器、别名构造，不在这里展开。

没有所有权的观察用裸指针或引用，合同写清楚：不释放、不存过所有者寿命。不要「以防万一」做成 `shared_ptr` 满天飞——那是把生命周期问题藏进计数。

工厂函数返回 `unique_ptr`，调用方按需转 `shared_ptr`（`std::shared_ptr<T> p = make();` 合法）。反过来不能从 `shared_ptr` 无损耗地退回独占——已经共享了。能独占就独占。循环引用（两个 `shared_ptr` 互相指）计数永远到不了 0，这是展开智能指针时才讲的坑；这里只记：共享所有权有成本，默认不要共享。

---

---

## 第二部分 · 异常安全三档

> 来源：`基础/内存与RAII.md`
### 四、异常安全三档

#### 1、无泄漏、不损坏、要么成功要么没发生

异常安全描述「抛了之后对象和资源处于什么状态」，不是「会不会抛」。三档：

**基本保证**（basic）：抛之后没有资源泄漏，对象仍满足不变量，可以析构、可以赋值，但内容可能已经改了一半。例如往 `vector` 插元素，抛了之后 `size` 可能已经变，但不会 double free。

**强保证**（strong）：抛之后状态和调用前一模一样——操作要么完成要么像没发生。拷贝并交换是典型手法。

**不抛保证**（nothrow / no-fail）：保证不抛。析构、移动、`swap` 应当尽量做到。`noexcept` 标出来，违反则 `terminate`。

没有「异常不安全」这档的合法位置：抛了之后泄漏或对象烂掉，是 bug。开头的 `leak()` 连基本保证都没有。

```cpp
void basic_push(std::vector<int>& v, int x) {
    v.push_back(x);                 // vector 自己提供对元素拷贝的强保证；
}                                   // 这里作为「至少不泄漏」的底线

void strong_replace(std::vector<int>& v, std::vector<int> src) {
    v.swap(src);                    // swap 不抛；src 带旧值出作用域释放
}                                   // 失败发生在构造 src 时，v 未动
```

按值收 `src` 时，失败点在调用方构造实参——目标还没进函数。进了函数再 `swap`，`swap` 对 `vector` 不抛。这是强保证的常见拼法。对象模型里移动赋值先 `new` 再 `delete`，也是为了基本 / 强保证：分配失败则旧缓冲还在。

#### 2、拷贝并交换、操作顺序

要强保证：先在边上把新状态造出来（失败则旧对象没碰），再用不抛的 `swap` / 移动把新状态换进来。旧状态到临时对象里，析构释放。

```cpp
class Buffer {
    int* p_{nullptr};
    std::size_t n_{0};
public:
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
    Buffer& operator=(Buffer o) {   // 按值：拷或移进 o，失败则 *this 不动
        swap(o);
        return *this;
    }
};
```

按值 `operator=` 把拷贝失败关在进函数之前（或进函数后只碰参数）。自赋值天然安全：自己拷一份再换。代价是每次赋值都先造完整副本，强保证用钱买。

操作顺序决定保证级别。先改 `*this` 再分配：分配失败时对象已经烂了，连基本保证都没有。先分配再改：分配失败则旧对象还在，至少基本保证。先造完整新状态再 swap：强保证。先释放再拿新资源：拿失败时手里空了，不变量可能破（文件关掉了却没打开新的）。资源替换的顺序几乎总是「先拿新、再放旧」，或「造好副本再换」。

基本保证更便宜：原地改，失败时允许「已经改了前 k 个」。文档写清楚。容器的 `insert` 对元素类型的要求写在标准里——元素移动 `noexcept` 时 `vector` 扩容走移动，否则走拷贝，就是为了扩容失败时旧缓冲仍完整。对象模型点过 `noexcept` 移动；异常安全是它的理由。

#### 3、析构不抛、异常中再抛

栈展开时若析构再抛，两个异常同时在途，`std::terminate`。所以析构默认 `noexcept`，析构里只释放、记日志，不抛。文件 `fclose` 失败也吞掉（或记录），不要让 `~File` 抛。

`catch` 里再操作可能抛的代码，注意当前异常还在。`throw;` 原样继续传。`throw e;` 再造一个，可能切片。构造函数里抛是允许的——对象没活成，析构不跑，已构造成员反序析构。这是「构造失败用异常」和 RAII 配套的原因：不要用「半成品对象 + 错误码」让调用方忘了收摊。

没有异常的路径同样要 RAII。`return` 提前、`goto` 清理（C 风格）在 C++ 里用对象代替。Go 的 `defer` 是函数级 RAII；Python 的 `with` 是块级。C++ 的析构是作用域级，更密，也更依赖你把资源放进对象而不是放进裸指针。

项目选异常还是错误码是入门篇的话题。无论哪条路，资源释放必须走析构。错误码风格下构造失败用工厂返回 `optional` / `expected`，不要留下「打开了一半」的对象。

`noexcept` 是合同。标了却抛，`terminate`，没有 `catch` 的机会。移动、`swap`、析构能 `noexcept` 就标——`vector` 靠这个决定扩容走移动还是拷贝。不要把可能 `new` 的函数标 `noexcept` 来「图快」：`bad_alloc` 会直接杀进程。函数指针 / `std::function` 的类型含不含 `noexcept` 在 C++17 已经进入类型系统，对不上就匹配失败。

---
