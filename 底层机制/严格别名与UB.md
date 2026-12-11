# 面试官一句“对象什么时候存在”，把我从 vtable 问到了 UB

大家好，这里是 Q。

这篇来自一位小伙伴的投稿。

> 说明：为了还原现场，下文用第一人称“我”来叙述，文中的“我”都指这位小伙伴，不是 Q 本人。

前阵子面了一场，面试官没问八股，顺着我的回答一路往下钻，钻到第三层我就开始支吾了。

把对话还原一下：

> 面试官：虚函数怎么实现的？
>
> 我：多态对象里有个 vptr，指向虚函数表。
>
> 面试官：表里有什么？
>
> 我：呃……函数指针？
>
> 面试官：行。那这个对象，什么时候开始存在？
>
> 我：构造完就存在了吧。
>
> 面试官：placement new 呢？析构之后再用旧指针呢？
>
> 我：……
>
> 面试官：那看一段代码。这段 `-O0` 返回 1073741824，`-O2` 返回 1，为什么？
>
> 我：编译器 bug？
>
> 面试官：不是。你再想想。

真正让我卡住的，不是 vtable，而是那句“对象什么时候存在”。

这场面试后来复盘成五层：vtable、lifetime、UB、TBAA、优化器。下面按当时的顺序写，不是标准答案，是我在每一层卡住、被追问、再补上的过程。

![面试官从虚函数问到 UB](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/ub-interview-cover-v1.png))

## 一、第一层：vtable 只是入口

面试官先问虚函数，是因为它容易上手。

```cpp
struct Base {
    virtual void f();
    virtual void g();
    virtual ~Base();
    int n = 1;
};

struct Derived : Base {
    void f() override;
    ~Derived() override;
    int m = 2;
};
```

`Base` 的 vtable 长这样：

```text
Vtable for 'Base' (6 entries).
   0 | offset_to_top (0)
   1 | Base RTTI
   2 | void Base::f()
   3 | void Base::g()
   4 | Base::~Base() [complete]
   5 | Base::~Base() [deleting]
```

我答“函数指针”，只答对了第 2、3 项。面试官追问“还有呢”，我才补上：

- `offset_to_top`：多继承时把子对象指针调回完整对象；
- `RTTI`：`typeid`、`dynamic_cast` 用；
- 两个析构槽：`complete` 只析构，`deleting` 析构完再 `operator delete`。

上一篇已经把 vtable 的六项拆过，这里不重复。面试官也没在这个点上纠缠，换了个方向：

> “vtable 是对象的一部分。那这个对象本身，什么时候开始存在？”

我卡了一下。这就到了第二层。

## 二、第二层：对象什么时候开始存在

### 2.1 存储不等于对象

我当时的回答是“构造完就存在”。面试官接着问：

> “`malloc` 回来一块内存，算不算有一个对象？”
>
> “placement new 呢？析构之后，原来那个指针还能用吗？”

这两个问题，问的是**存储（storage）和对象（object）的区别**。

```cpp
alignas(A) unsigned char buf[sizeof(A)];   // 只有存储，没有 A 对象
A* p = new (buf) A{1};                     // 这里才开始 A 的生命周期
p->~A();                                   // 生命周期结束
A* q = new (buf) A{2};                     // 同一块存储上，开始第二个 A 的生命周期
```

- `buf` 是一块字节，不是 `A`。
- `new (buf) A{1}` 在 `buf` 上构造 `A`，从这一刻起，`A` 的生命周期开始。
- `p->~A()` 调用析构，`A` 的生命周期结束。
- `new (buf) A{2}` 在**同一块存储**上构造第二个 `A`，第二个生命周期开始。

`q` 指向第二个 `A`，没问题。问题是：**`p` 现在指向谁？**

### 2.2 旧指针 `p` 还指向新对象吗

标准里有一条很细的规则（[basic.life]/8），大意是：

> 如果新对象恰好覆盖原对象的存储，类型相同（忽略 cv），并且原对象不是基类子对象、它的类型没有 `const` 成员或引用成员，旧指针可以自动指向新对象；否则必须用 `std::launder`。

看一个带 `const` 成员的例子：

```cpp
struct A {
    const int x;
};

alignas(A) unsigned char buf[sizeof(A)];
A* p = new (buf) A{1};
p->~A();
A* q = new (buf) A{2};

std::printf("%d\n", p->x);              // UB：p 仍指向旧对象
std::printf("%d\n", std::launder(p)->x); // OK：指向新对象
```

在 clang 17 上，这两行这次都打印 `2`。但这不代表 `p->x` 是对的：标准说 `p` 仍指向已经析构的旧对象，访问它是 UB。编译器这次没利用它，不代表下次不利用。

这一版在 clang 17 上没做出可见失败：`p->x` 也打印 2。不是 `p->x` 合法，而是 clang 这次没利用 `const` 成员的假设。换成 GCC/MSVC、或换优化组合，可能读到 1。文章不把“这次没翻车”当成“没问题”。

`std::launder(p)` 不分配、不构造，它只是把指针的“对象归属”更新到新对象。**它解决的是“指针指向谁”，不是“对象怎么来的”。**

### 2.3 `construct_at`、`start_lifetime_as`

C++20 起，`std::construct_at` / `std::destroy_at` 把“在已有存储上构造/析构”写得更清楚：

```cpp
A* p = std::construct_at(reinterpret_cast<A*>(buf), 1);
std::destroy_at(p);
```

C++23 的 `std::start_lifetime_as<T>` 更直接：在一段已有字节上开始一个 `T` 的生命周期，并把字节解释成 `T`。它不调用构造函数，适合“字节已经有了，只是还没当成对象”的场景。

`malloc` 的情况要分版本：

- **C++17**：`malloc` 只给存储，不给对象。`T* p = (T*)malloc(...); p->x = 1;` 严格说是 UB，要先 placement new。
- **C++20**：P0593 引入了 implicit-lifetime 类型的隐式对象创建规则，`malloc` / `operator new` 对这类类型可以隐式开始生命周期；但只要类型有非平凡构造/析构，还是要显式构造。
- **C++23**：`std::start_lifetime_as` 是另一条明确的路。

### 2.4 面试官的追问

> “那如果对象不构造，直接写成员呢？”
>
> “`-O0` 能跑，算不算对？”

不算。`-O0` 只是不优化，它把你的 UB 老老实实执行了一遍；`-O2` 一旦开始利用“这个对象应该存在/这个指针应该指向这个对象”的假设，结果就可能变。

这就是第三层：**UB 不是“必然出错”，是“编译器可以合法假设它不发生”。**

![对象生命周期：storage → ctor → dtor → placement new](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/alias-lifetime-v1.png))

## 三、第三层：为什么 `-O2` 敢改结果

面试官写下了这段代码：

```cpp
int f(float* fp, int* ip) {
    *ip = 1;
    *fp = 2.0f;
    return *ip;
}
```

调用：

```cpp
int iv = 0;
std::printf("%d\n", f(reinterpret_cast<float*>(&iv), &iv));
```

三个编译选项，三个结果：

```text
-O0                        1073741824
-O2                        1
-O2 -fno-strict-aliasing   1073741824
```

在 `passes.txt` 里搜 `InstCombinePass`，能看到 `%3 = load ...` 变成 `ret i32 1` 的那一步。

我第一反应是“编译器 bug”。面试官说不是，提示了一句：

> “`float*` 和 `int*`，编译器凭什么认为它们不指向同一块内存？”

### 3.1 `reinterpret_cast` 只改了类型

`reinterpret_cast<float*>(&iv)` 没有搬动任何字节。它只是把 `&iv` 这个地址，贴上了一张 `float*` 的标签。

```cpp
int iv = 0;
float* fp = reinterpret_cast<float*>(&iv);   // 地址没变，类型变了
*fp = 2.0f;                                  // 往 int 的存储里写 float
int x = iv;                                  // 再用 int 读
```

`-O0` 下，这三行会落到内存：

- `*fp = 2.0f` 把 `2.0f` 的 IEEE 754 位模式 `0x40000000` 写进 `iv` 的 4 个字节；
- `iv` 再按 `int` 读出来，就是 `1073741824`。

`2.0f` 为什么是 `0x40000000`？符号位 0，指数位 128（偏置 127，实际指数 1），尾数全 0。把它按 `int` 读，就是 `1073741824`。

`-O2` 下，编译器看到的是另一个故事：

- 你有一个 `float*`，一个 `int*`；
- 标准允许它假设这两个指针不指向同一块内存；
- 所以 `*fp = 2.0f` 不会影响 `*ip`；
- 既然 `*ip` 刚被写成 1，那 `return *ip` 就可以直接返回常量 1。

它甚至不需要读内存。`-O2` 的汇编里，`return *ip` 变成了 `mov w0, #1`。

### 3.2 标准的别名清单

标准（[basic.lval]/11）列的是：一个对象的存储值，可以通过下面这些 glvalue 访问：

- 对象的动态类型；
- 动态类型的 cv 限定版本；
- 与动态类型“相似”的类型（similar type：忽略 cv、数组/函数转换等）；
- 动态类型的有符号/无符号对应类型；
- 包含该对象的聚合类型或 union；
- 动态类型的基类；
- `char`、`unsigned char`、`std::byte`。

`int` 的对象，可以通过 `int`、`const int`、`unsigned int`、包含它的 struct/union、`char`/`unsigned char`/`std::byte` 访问。**不能**通过 `float` 访问：`float` 不是 `int` 的相似类型，也不是它的 signed/unsigned 对应。

`float*` 写 `int` 的存储，不在清单里，所以是 UB。

这不是“指针转换”的错。`reinterpret_cast<float*>(&iv)` 本身是合法的指针转换；错在**解引用**：你用 `float` 类型的 glvalue 去访问一个 `int` 对象。

![同一块内存，两个类型](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/alias-two-types-v1.png))

### 3.3 TBAA：编译器怎么用这张清单

优化器里有一个分析叫 TBAA（Type-Based Alias Analysis）：它按类型给指针分组，`float*` 一组，`int*` 一组，然后假设两组不重叠。

看 LLVM IR。`-O2 -emit-llvm` 之后，`f` 变成：

```llvm
define i32 @_Z1fPfPi(ptr %0, ptr %1) {
  store i32 1, ptr %1, align 4, !tbaa !6
  store float 2.000000e+00, ptr %0, align 4, !tbaa !10
  ret i32 1
}
```

注意两个 store 后面的 `!tbaa`：

```llvm
!6  = !{!7, !7, i64 0}
!7  = !{!"int", !8, i64 0}
!8  = !{!"omnipotent char", !9, i64 0}
!9  = !{!"Simple C++ TBAA"}
!10 = !{!11, !11, i64 0}
!11 = !{!"float", !8, i64 0}
```

`int` 和 `float` 是两棵不同的 TBAA 节点，根都是 `omnipotent char`。优化器看到 `store i32 ... !tbaa !6` 和 `store float ... !tbaa !10`，就可以判断它们不别名，于是把 `return *ip` 常量传播成 1。

再往下，是哪个 pass 把 `*ip` 变成 1 的？用 `-mllvm -print-after-all` 看。

`PromotePass` 之后，函数还在老老实实重新读：

```llvm
store i32 1, ptr %1, align 4, !tbaa !6
store float 2.0, ptr %0, align 4, !tbaa !10
%3 = load i32, ptr %1, align 4, !tbaa !6
ret i32 %3
```

`InstCombinePass` 之后，load 没了：

```llvm
store i32 1, ptr %1, align 4, !tbaa !6
store float 2.0, ptr %0, align 4, !tbaa !10
ret i32 1
```

不是“编译器一上来就乱改”，是 `InstCombine` 拿着 TBAA 的信息，确认 `float` 的 store 不会别名 `int` 的 load，才把 `%3` 换成 1。

这不是“优化太激进”。这是你把“这两个指针不重叠”的假设权，交给了编译器。

### 3.4 `char*` 为什么能“修好”

把 `float*` 换成 `char*`：

```cpp
__attribute__((noinline)) int g(char* cp, int* ip) {
    *ip = 1;
    *cp = 2;
    return *ip;
}
```

`-O2` 下返回 `2`。因为 `char*` 可以别名任何对象，编译器不敢把 `*ip` 缓存成 1，必须重新读。

这证明了“别名权限”是真实存在的：换个类型，优化器的假设就变了。

### 3.5 正确写法：`memcpy` / `bit_cast`

```cpp
int u = 1;
float good;
std::memcpy(&good, &u, sizeof good);        // C++17
auto also_good = std::bit_cast<float>(u);   // C++20
```

`memcpy` 拷的是字节，不建立 `float` 类型的 glvalue 去访问 `int` 对象；`bit_cast` 是 C++20 的同类工具，要求源和目标大小一致、trivially copyable，编译器会在编译期检查。

这不是只有面试题。网络包里把 `char` 缓冲区直接 `reinterpret_cast` 成 `Header*`，或者序列化时把 `float` 的地址 cast 成 `uint32_t*`，都是同一个问题：

```cpp
// 不要
Header* h = reinterpret_cast<Header*>(buf);

// 要
Header h;
std::memcpy(&h, buf, sizeof h);
```

`-O0` 能跑，`-O2` 可能读到旧值；正确的做法是先 `memcpy` 到一个真正的 `Header`/`uint32_t` 对象，再访问。

![正确写法：memcpy / bit_cast 拷字节，不是换指针类型](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/alias-memcpy-v1.png))

### 3.6 `-O0` 和 `-O2` 的汇编

`-O0` 的 `f`：

```text
str  w8, [x9]          ; *ip = 1
fmov s0, #2.00000000
str  s0, [x8]          ; *fp = 2.0f
ldr  w0, [x8]          ; 重新读 *ip
ret
```

`-O2` 的 `f`：

```text
mov  w8, #1            ; *ip = 1
str  w8, [x1]
mov  w8, #1073741824   ; 2.0f 的位模式
str  w8, [x0]          ; *fp = 2.0f
mov  w0, #1            ; return 1，不读内存
ret
```

`-O0` 重新读，`-O2` 直接返回 1。这不是“算错了”，是“假设出来的”。

![-O0 重新读，-O2 直接返回 1](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/alias-o0-o2-v1.png))

## 四、第四层：还有哪些 UB 会让 `-O2` 改结果

面试官没停：

> “这只是别名。还有别的 UB，也会让 `-O2` 变结果。你能说一个吗？”

我说了有符号溢出。面试官让我写：

```cpp
__attribute__((noinline)) bool f(int x) {
    return x + 1 > x;
}
```

调用 `f(INT_MAX)`：

```text
-O0                0
-O2                1
-O2 -fwrapv        0
```

`-O2` 的汇编更直接：

```text
__Z1fi:
    mov w0, #1
    ret
```

整个函数被折叠成“返回 true”。为什么？

- 标准说有符号整数溢出是 UB；
- 既然 `x + 1` 不会溢出，那 `x + 1 > x` 对所有 `x` 都成立；
- 于是编译器直接返回 `1`。

`-O0` 下，`INT_MAX + 1` 会按二进制回绕成 `INT_MIN`，`INT_MIN > INT_MAX` 是 false，所以返回 `0`。`-O2` 不这么想，因为它有“不会溢出”的许可证。

`-fwrapv` 把有符号溢出定义成二进制回绕，`-O2 -fwrapv` 又回到 `0`。

> 面试官：那 `-fwrapv` 是修法吗？
>
> 我：算吧。
>
> 面试官：换编译器、换平台呢？这段代码本来想判断什么？
>
> 我：判断 `x` 是不是 `INT_MAX`。
>
> 面试官：那就直接写 `x == INT_MAX`，别依赖溢出。

### 4.1 无符号溢出是定义好的

```cpp
__attribute__((noinline)) bool f(unsigned x) {
    return x + 1 > x;
}
```

`f(UINT_MAX)` 在 `-O0` 和 `-O2` 都返回 `0`。`-O2` 的汇编是：

```text
cmn  w0, #1
cset w0, ne
```

也就是“`x != UINT_MAX`”。因为无符号溢出按 2^N 回绕是定义好的，编译器不能假设它不发生。

### 4.2 UBSAN 能抓溢出，抓不到别名

这里有一个很容易误判的点：

```text
$ clang++ -O2 -fsanitize=undefined overflow.cpp && ./a.out
overflow.cpp:5:14: runtime error: signed integer overflow:
2147483647 + 1 cannot be represented in type 'int'
```

UBSAN 能抓有符号溢出，因为它在加法后面插了检查。

但同一套 UBSAN 跑前面的别名代码，什么都不报，照样输出 `1073741824`。**严格别名是优化假设，没有运行时检查可插。**

所以：

- UBSAN 抓不到的，不等于没有 UB；
- UBSAN 抓得到的，也不等于所有 UB 都能抓；
- 别把“sanitizer 没报”当成“代码没问题”。

### 4.3 UB 的类别

面试官最后让我把 UB 分类。我列了几类：

| 类别 | 典型例子 | 优化器可能怎么用 |
| --- | --- | --- |
| 生命周期 | 析构后访问、未构造就写 | 假设对象一直有效，缓存成员 |
| 别名 | `float*` 访问 `int` | 假设两个指针不重叠，重排/常量传播 |
| 溢出 | `INT_MAX + 1` | 假设不会溢出，删掉回绕分支 |
| 越界 | 数组越界、迭代器失效 | 假设不会发生，删掉边界检查 |
| 空指针 | 解引用空指针 | 假设指针非空，删掉判空 |
| 数据竞争 | 无同步的并发读写 | 假设没有竞争，重排读写 |

它们的共同点不是“会出错”，而是“编译器可以合法假设它不发生”。你把假设权交出去，编译器就敢改你的代码。

![有符号溢出：O0 回绕成 0，O2 假设不溢出返回 1](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/ub-overflow-v1.png))

## 五、第五层：面试官继续追问

面试官没有直接列问题，而是先给了一个条件：

> “如果对象是基类子对象，`launder` 还要不要用？”
>
> 我：要。
>
> 面试官：那如果对象有引用成员呢？
>
> 我：也要。
>
> 面试官：为什么？
>
> 我：旧指针不会自动指过去。

面试官接着把问题拆成十个小问。下面是我整理后的版本。

### 5.1 `launder` 什么时候必须用？

当你在旧存储上构造了新对象，并且旧指针要指向新对象时。尤其是新对象有 `const` 成员、引用成员，或者是基类子对象——这些情况下，旧指针不会自动指向新对象，必须 `std::launder`。

反例就是前面的 `struct A { const int x; }`：不 `launder`，`p->x` 还是旧对象的 `x`；`std::launder(p)->x` 才是新对象的。

### 5.2 `memcpy` 总是安全吗？

不是。它对 trivially copyable 类型安全；对 `std::string` 这种非 trivially copyable 类型，`memcpy` 会绕过构造/析构，通常是错的。目标对象还必须已经存在；`memcpy` 不创建对象。

另外，`memcpy` 拷的是对象表示，padding 字节不保证稳定；拿它直接拷结构体去序列化，跨平台/跨编译器容易出问题。

### 5.3 `bit_cast` 和 `memcpy` 有什么区别？

`bit_cast` 是 C++20 的编译期工具，要求源和目标大小一致、trivially copyable，返回一个新值；`memcpy` 是运行时拷贝，目标对象要先存在。两者都不触发严格别名。

`bit_cast` 还是 `constexpr` 的，要求 `sizeof(To) == sizeof(From)`；它不碰原对象，也不建立指针别名。

### 5.4 `union` 读非活跃成员为什么是 UB？

C++ 里 union 同一时刻只有一个活跃成员；读非活跃成员是 UB（公共初始序列除外）。很多编译器支持这种写法，但它是扩展，不是可移植标准。要类型双关，用 `memcpy`/`bit_cast`。

### 5.5 `malloc` 在 C++17 和 C++20 有什么区别？

C++17 里 `malloc` 只给存储，不给对象，直接写成员是 UB，要先 placement new。C++20 起，implicit-lifetime 类型可以依赖隐式对象创建（P0593）；有非平凡构造/析构的类型仍要显式构造。C++23 的 `start_lifetime_as` 是另一条路。

### 5.6 `start_lifetime_as` 和 `launder` 有什么区别？

`start_lifetime_as` 是“开始一个对象的生命周期”，把已有字节解释成 `T`；`launder` 是“取得指向已经存在的新对象的指针”。一个解决“对象还没开始”，一个解决“指针归属”。

### 5.7 指针 provenance 是什么？

指针不只是整数地址，它还带着“指向哪个对象/哪块存储”的信息。标准没有正式用 provenance 这个词，但别名规则、生命周期规则，实际上都是按这个“归属”写的。`reinterpret_cast` 改的是类型标签，不是归属。

### 5.8 `-fno-strict-aliasing` 和 `-fwrapv` 有什么区别？

`-fno-strict-aliasing` 关掉 TBAA，对应别名 UB；`-fwrapv` 把有符号溢出定义成回绕，对应溢出 UB。两个 flag 修的是两类不同的问题，都不能替代代码修复。

### 5.9 为什么 UBSAN 抓不到别名，却能抓溢出？

溢出检查可以插在加法/乘法后面；别名是优化器的假设，没有一条运行时指令可以检查“这两个指针是不是按标准别名”。所以 TBAA 的问题只能靠规则、差分测试和代码审查。

### 5.10 为什么 `-O0` 不能当证据？

`-O0` 不优化，UB 只是“碰巧按你想的执行”。`-O2` 才会利用标准给的假设。验证 UB，至少跑 `-O2`，再用 `-O2 -fno-strict-aliasing` / `-O2 -fwrapv` 做差分。

## 六、第六层：工程结论

### 6.1 类型双关，不要用 `reinterpret_cast`

```cpp
int u = 1;
float* fp = reinterpret_cast<float*>(&u);   // 不要
float bad = *fp;                            // UB
```

用：

```cpp
int u = 1;
float good;
std::memcpy(&good, &u, sizeof good);        // C++17
auto also_good = std::bit_cast<float>(u);   // C++20
```

### 6.2 `placement new` 之后，旧指针不要再用

```cpp
A* p = new (buf) A{1};
p->~A();
new (buf) A{2};
use(p);                   // 不要
use(std::launder(p));     // 要
```

更现代的做法是 `std::construct_at` / `std::destroy_at`。

### 6.3 `malloc` 的存储，先构造再用

C++17 里，`malloc` 只给存储：

```cpp
void* mem = std::malloc(sizeof(T));
T* p = new (mem) T{};
// ...
p->~T();
std::free(mem);
```

C++20 起，implicit-lifetime 类型可以依赖隐式对象创建；有非平凡构造/析构的类型，别省这一步。

### 6.4 `-O0` 通过不算证据

- 至少用 `-O2` 跑一遍；
- 再用 `-O2 -fno-strict-aliasing` / `-O2 -fwrapv` 做差分；
- 并发用 TSan，内存错误用 ASAN，溢出用 UBSAN；
- 但要知道它们各自抓不到什么。

### 6.5 一张判据表

| 你要做什么 | 用什么 | 不要用什么 |
| --- | --- | --- |
| 把 `float` 的位模式当 `int` 读 | `memcpy` / `std::bit_cast` | `reinterpret_cast` / `union` |
| 在一段已有字节上创建 `T` | `std::start_lifetime_as`（C++23）/ placement new | 直接 `reinterpret_cast<T*>` |
| 在旧存储上构造新对象后继续用指针 | `std::launder` / `std::construct_at` | 继续用旧指针 |
| 在 `malloc` 的存储上构造 `T` | placement new（C++17）/ 隐式生命周期（C++20） | 直接写成员 |
| 诊断别名问题 | `-fno-strict-aliasing` 差分测试 / `-Wstrict-aliasing` | 把 `-fno-strict-aliasing` 当修复 |
| 诊断溢出问题 | UBSAN / `-fwrapv` 差分 | 把 `-fwrapv` 当修复 |

面试官最后问了一句：

> “如果只记一句话，你记什么？”
>
> 我：UB 不是“必然出错”，是“编译器可以合法假设它不发生”。

### 6.6 面试回答模板

如果面试官问这段代码为什么 `-O2` 返回 1：

> 这不是指针转换的问题，是严格别名。`reinterpret_cast` 只改了指针类型，没有创建 `float` 对象；用 `float*` 访问 `int` 对象违反别名规则，是 UB。`-O2` 的 TBAA 假设两个指针不重叠，所以把 `*ip` 常量传播成 1。正确做法是用 `memcpy` 或 `bit_cast` 拷字节；如果是 placement new 后继续用旧指针，要用 `launder` 或 `construct_at`。

如果面试官继续问“还有哪些 UB”，可以接：

> 有符号溢出、越界、空指针、生命周期、数据竞争，本质都是一样的：编译器可以假设它不发生。修法不是背清单，是把“已经发生”写回代码：用 `memcpy`/`bit_cast` 代替类型双关，用 `launder`/`construct_at` 管理生命周期，用 `-fwrapv` 只做诊断，不当代码修复。

## 七、代码附录

下面这些文件都能单独编译。默认用 `clang++ 17`，`arm64`；不同编译器的输出会不同，但现象和规则一致。

### 7.1 `alias.cpp`

```cpp
#include <cstdio>

__attribute__((noinline)) int f(float* fp, int* ip) {
    *ip = 1;
    *fp = 2.0f;
    return *ip;
}

int main() {
    int iv = 0;
    std::printf("%d\n", f(reinterpret_cast<float*>(&iv), &iv));
}
```

```bash
clang++ -std=c++17 -O0 alias.cpp -o alias_O0 && ./alias_O0
clang++ -std=c++17 -O2 alias.cpp -o alias_O2 && ./alias_O2
clang++ -std=c++17 -O2 -fno-strict-aliasing alias.cpp -o alias_no_strict && ./alias_no_strict
clang++ -std=c++17 -O2 -S alias.cpp -o alias.s
clang++ -std=c++17 -O2 -S -emit-llvm alias.cpp -o alias.ll
clang++ -std=c++17 -O2 -mllvm -print-after-all -c alias.cpp -o /dev/null > passes.txt 2>&1
```

预期：

```text
-O0                        1073741824
-O2                        1
-O2 -fno-strict-aliasing   1073741824
```

### 7.2 `overflow.cpp`

```cpp
#include <climits>
#include <cstdio>

__attribute__((noinline)) bool f(int x) {
    return x + 1 > x;
}

int main() {
    std::printf("%d\n", f(INT_MAX));
}
```

```bash
clang++ -std=c++17 -O0 overflow.cpp -o overflow_O0 && ./overflow_O0
clang++ -std=c++17 -O2 overflow.cpp -o overflow_O2 && ./overflow_O2
clang++ -std=c++17 -O2 -fwrapv overflow.cpp -o overflow_wrapv && ./overflow_wrapv
clang++ -std=c++17 -O2 -fsanitize=undefined overflow.cpp -o overflow_ubsan && ./overflow_ubsan
```

预期：

```text
-O0                0
-O2                1
-O2 -fwrapv        0
UBSAN              runtime error: signed integer overflow
```

### 7.3 `alias_char.cpp`

```cpp
#include <cstdio>

__attribute__((noinline)) int g(char* cp, int* ip) {
    *ip = 1;
    *cp = 2;
    return *ip;
}

int main() {
    int iv = 0;
    std::printf("%d\n", g(reinterpret_cast<char*>(&iv), &iv));
}
```

```bash
clang++ -std=c++17 -O2 alias_char.cpp -o alias_char && ./alias_char
```

预期：`2`。`char*` 可以别名任何对象，编译器必须重新读 `*ip`。

### 7.4 `memcpy.cpp`

```cpp
#include <cstdio>
#include <cstring>

int main() {
    float f = 2.0f;
    unsigned u = 0;
    std::memcpy(&u, &f, sizeof u);
    std::printf("%u\n", u);
}
```

```bash
clang++ -std=c++17 -O2 memcpy.cpp -o memcpy_demo && ./memcpy_demo
```

预期：`1073741824`。

### 7.5 `bit_cast.cpp`

```cpp
#include <bit>
#include <cstdio>

int main() {
    float f = 2.0f;
    unsigned u = std::bit_cast<unsigned>(f);
    std::printf("%u\n", u);
}
```

```bash
clang++ -std=c++20 -O2 bit_cast.cpp -o bit_cast_demo && ./bit_cast_demo
```

预期：`1073741824`。

### 7.6 `launder.cpp`

```cpp
#include <cstdio>
#include <new>

struct A {
    const int x;
};

int main() {
    alignas(A) unsigned char buf[sizeof(A)];
    A* p = new (buf) A{1};
    std::printf("p->x after first construction: %d\n", p->x);

    p->~A();
    A* q = new (buf) A{2};
    std::printf("q->x after second construction: %d\n", q->x);
    std::printf("p->x through old pointer:      %d\n", p->x);
    std::printf("launder(p)->x:                 %d\n", std::launder(p)->x);
}
```

```bash
clang++ -std=c++17 -O2 launder.cpp -o launder_demo && ./launder_demo
```

预期：在 clang 17 上，`p->x` 和 `launder(p)->x` 这次都打印 2。但这不代表 `p->x` 合法；标准说它是 UB，`launder(p)->x` 才是定义良好的写法。

### 7.7 `union_pun.cpp`

```cpp
#include <cstdio>

union U {
    float f;
    unsigned u;
};

int main() {
    U x;
    x.f = 2.0f;
    std::printf("%u\n", x.u);
}
```

```bash
clang++ -std=c++17 -O2 union_pun.cpp -o union_pun && ./union_pun
```

预期：`1073741824`。它能跑，但读非活跃成员在 C++ 里仍是 UB，不要拿它当可移植写法。

### 7.8 `alias.ll` 里要看的两行

```llvm
store i32 1, ptr %1, align 4, !tbaa !6
store float 2.000000e+00, ptr %0, align 4, !tbaa !10
ret i32 1
```

`!6` 是 `int` 的 TBAA 节点，`!10` 是 `float` 的 TBAA 节点。优化器看到两个不同的节点，就敢假设它们不重叠。

---

往期精选：
