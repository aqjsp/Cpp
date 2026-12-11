# 面试官问我一个虚函数调用发生了什么，我把内存图拆开了

虚函数是面试里绕不过去的一题。面试官通常不会让你默写定义，而是顺着你的回答往下追问。

“一个虚函数调用，底层发生了什么？”
“多态对象有个 `vptr`，指向虚函数表，调用时查表。”
“表里有什么？”
“函数指针？”
“多继承呢，为什么有两个 `vptr`？”
“……”

这段对话很常见。第一问答得上，第二问开始就断了；再往下问 `vptr` 占几个字节、虚继承的 `thunk` 怎么算、构造期间为什么调不到派生，能答全的人更少。不是不会用虚函数，是脑子里没有一张能落地的布局图。

这篇就把这张图补上，再一格一格拆开。我不先讲结论，直接上 `record layout`、`vtable layout`、`arm64` 汇编和 `lldb` 记录。代码在文末，能直接跑；你机器上的地址和数字会不一样，别把我的输出当协议。

为了说得具体，先把问题缩成四行代码：

```cpp
struct Base    { virtual void f(); };
struct Derived : Base { void f() override; };

Base* p = new Derived;
p->f();
```

问题就是：这一行怎么找到 `Derived::f`？

答案不是一句“查表”就完了。要拆成对象、表、槽、`thunk` 四步。数字来自本机 `clang++ 17` 在 `arm64` 上打出来的 `record layout`、`vtable layout` 和汇编，不是凭记忆写的。不同 `ABI` 的细节会变，模型不变。

![vtable 与对象布局](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-cover-v2.png))

## 一、对象里多出来的那 8 个字节

### 1.1 `sizeof` 和成员偏移

先让编译器把布局打出来：

```bash
clang++ -std=c++17 -Xclang -fdump-record-layouts -c vtable_lab.cpp
```

`Base` 和 `Derived` 的真实输出：

```text
0 | struct Base
0 |   (Base vtable pointer)
8 |   int n
  | [sizeof=16, dsize=12, align=8,
  |  nvsize=12, nvalign=8]

0 | struct Derived
0 |   struct Base (primary base)
0 |     (Base vtable pointer)
8 |     int n
12 |   int m
  | [sizeof=16, dsize=16, align=8,
  |  nvsize=16, nvalign=8]
```

![Base 与 Derived 的对象布局](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-layout-v1.png))

先看能直接读出来的几个数：

- `Base` 的 `vptr` 在偏移 0，占 8 字节；`n` 在偏移 8；总大小 16，因为 12 要按 8 对齐到 16。
- `Derived` 没有另一只 `vptr`。它把 `Base` 当 `primary base`，`vptr`、`n` 原样复用，`m` 接在 12。总大小仍是 16。
- `dsize` 是数据大小，`nvsize` 是不含虚基类的大小。虚继承时这三个数会分开，后面会看到。

`vptr` 不是标准里的名字，标准只说“多态对象要有足够的实现信息”。但 `Itanium` 系 `ABI`（`GCC`/`Clang` 在 `Linux`/`macOS` 上）和 `MSVC` 都把它放在偏移 0 的一个指针里。**不要写依赖这个偏移的代码**，但读布局、看汇编、做 `ABI` 分析时，必须知道它在。

### 1.2 `vptr` 是对象的头一个字

写一段探针，把地址打出来：

```cpp
#include <cstdio>

struct Base {
    virtual void f() {}
    virtual ~Base() {}
    int n = 1;
};

int main() {
    Base b;
    std::printf("obj  = %p\n", (void*)&b);
    std::printf("vptr = %p\n", *(void**)&b);
    std::printf("n    = %p\n", (void*)&b.n);
}
```

典型输出（地址每次不同）：

```text
obj  = 0x16f0a2a28
vptr = 0x102b4c0e0
n    = 0x16f0a2a30
```

`&b` 和 `n` 差 8，中间那 8 字节就是 `vptr`。`this` 指向对象起始地址，所以成员函数里的 `this` 就是 `vptr` 所在的那个地址；编译器把 `this->f()` 变成“从 `this` 取 `vptr`，再按槽位取函数指针”。

这也解释了一个常见现象：空类 `sizeof` 是 1，但加一个虚函数就变成 8。多出来的不是函数，是一只能指向表的指针。

### 1.3 它不便宜，也不是标准

`vptr` 的代价有两层：

- **空间**：每个多态对象多一个指针；小对象里这个比例不小。
- **时间**：每次虚调用多一次 `load`、一次间接跳转；更贵的是挡住内联，后面一串小函数都露在外面。

但它不是没有代价的“语法糖”。`virtual` 一旦写上，对象就不再是标准布局，不能当 `C struct` 直接 `memcpy` 到别处还指望虚调用正确，跨语言/跨模块的布局也开始受 `ABI` 约束。

## 二、表里不止函数指针

### 2.1 一张表有六项

`Base` 的 `vtable` 真实输出：

```text
Vtable for 'Base' (6 entries).
   0 | offset_to_top (0)
   1 | Base RTTI
       -- (Base, 0) vtable address --
   2 | void Base::f()
   3 | void Base::g()
   4 | Base::~Base() [complete]
   5 | Base::~Base() [deleting]
```

这六项要逐项读：

- **0 `offset_to_top`**：从这个子对象的 `vtable` 地址点回到“完整对象”的偏移。单继承、基类在偏移 0 时是 0；多继承时会变成负数，`dynamic_cast<void*>` 和多继承下的 `this` 调整都靠它。
- **1 `RTTI` 指针**：指向 `type_info` 结构，`typeid`、`dynamic_cast` 用它。`-fno-rtti` 会把这一项和相关支持拿掉，虚调用本身不受影响。
- **2、3 函数槽**：按类里虚函数的声明顺序排。`f` 是 0 号槽，`g` 是 1 号槽。
- **4、5 析构的两个槽**：`complete` 只析构，`deleting` 析构完再 `operator delete`。`delete p` 调 `deleting`；显式 `p->~Base()` 或基类子对象析构调 `complete`。

看 `dump` 时先认住一点：`vtable address` 那一行是地址点，前面是 `RTTI` 和 `offset`，后面才是函数槽。多继承时每张子表都有自己的地址点，先找到它，再往两边读，不容易串。

### 2.2 `offset_to_top` 和 `RTTI` 不是装饰

很多人把 `vtable` 记成“函数指针数组”，于是解释不了两件事：

**其一，`dynamic_cast<void*>(p)` 怎么拿到完整对象。** 如果 `p` 是 `B*`，指向 `C` 里的 B 子对象（偏移 16），它怎么回到 `C` 的起始地址？靠 B 子表里的 `offset_to_top(-16)`：把 `p` 加上 -16，就是完整对象。后面多继承的实验会看到这个数。

**其二，`typeid(*p)` 怎么知道动态类型。** 它读 `vptr`，取 `RTTI` 指针，再查 `type_info`。`typeid(*p).name()` 在 `libc++` 上返回的是 `mangled` 名，实测：

```text
typeid(*px).name() = 1Z
```

`1Z` 就是 `Z` 的 `Itanium mangling`。`libstdc++` 上会看到 `1Z` 或 `7Derived` 这类形式，`MSVC` 又是另一种。**它不是稳定协议**，日志、序列化、跨进程通信都不要拿它当类型字段。

### 2.3 把表读出来

编译器 `dump` 是静态的，运行时可以自己读。对象地址、`vptr`、`vptr` 前后两格和四个函数槽：

```cpp
#include <cstdint>
#include <cstdio>

struct Base {
    virtual void f() { std::puts("Base::f"); }
    virtual void g() { std::puts("Base::g"); }
    virtual ~Base() { std::puts("~Base"); }
    int n = 1;
};

int main() {
    Base b;
    void** vptr = *(void***)&b;
    std::printf("obj      = %p\n", (void*)&b);
    std::printf("vptr     = %p\n", (void*)vptr);
    std::printf("vptr[-2] = %lld\n", (long long)(intptr_t)vptr[-2]);
    std::printf("vptr[-1] = %p\n", vptr[-1]);
    std::printf("vptr[0]  = %p\n", vptr[0]);
    std::printf("vptr[1]  = %p\n", vptr[1]);
    std::printf("vptr[2]  = %p\n", vptr[2]);
    std::printf("vptr[3]  = %p\n", vptr[3]);
}
```

本机输出（地址每次不同）：

```text
obj      = 0x16d256860
vptr     = 0x102bac048
vptr[-2] = 0
vptr[-1] = 0x102bac068
vptr[0]  = 0x102ba875c
vptr[1]  = 0x102ba8784
vptr[2]  = 0x102ba8704
vptr[3]  = 0x102ba87ac
```

这组数把前面的 `dump` 对上了：`vptr` 指向首个函数槽，所以 `vptr[-1]` 是 `RTTI`，`vptr[-2]` 是 `offset_to_top`；`vptr[0..3]` 依次是 `f`、`g`、`complete` 析构、`deleting` 析构。这里 `vptr[-2]` 是 0，因为 `Base` 在偏移 0；多继承下它会变成负数。

`vptr` 的类型是 `void**`，不是 `void*`。这一步在标准眼里是“读对象表示”，不是可移植代码；但它能把“表里有什么”从文字变成地址。

### 2.4 用 `lldb` 跟一次

静态 `dump` 和打印地址能对上，但真要排错，还是得在调试器里走一遍。把 `Base` 放到全局，起一个 `noinline` 的 `stop`，在 `stop` 里停住：

```text
(lldb) p/x &b
(Base *) 0x0000000100008000
(lldb) p/x *(void**)&b
(void *) 0x0000000100004020
(lldb) memory read -f x -s8 -c 6 *(void**)&b
0x100004020: 0x000000010000062c 0x000000010000063c
0x100004030: 0x00000001000005d0 0x000000010000064c
(lldb) image lookup -a 0x10000062c
      Summary: lldb_test`Base::f()
(lldb) image lookup -a 0x10000063c
      Summary: lldb_test`Base::g()
(lldb) image lookup -a 0x1000005d0
      Summary: lldb_test`Base::~Base()
```

`&b` 是对象，`*(void**)&b` 是 `vptr`，`memory read` 读出来的前四个 8 字节就是 `f`、`g`、两个析构槽；`image lookup` 再把地址翻译回符号。到这一步，“`vptr` 指向表、表里是函数指针”就不再是比喻了。

顺带说一句：`offsetof(Base, vptr)` 这种写法编译不过，因为 `vptr` 不是成员；要么像上面这样读对象表示，要么在调试器里看。业务代码里我不建议读 `vptr`，这段只是为了让你在 `gdb`/`lldb` 里能对上表，不是让你写依赖布局的逻辑。

### 2.5 虚析构的两个槽

因为“析构”和“释放”是两件事：

- `complete destructor`：只跑析构链，不释放内存。基类子对象被析构时用它。
- `deleting destructor`：跑完析构链，再调用对应的 `operator delete`。`delete p` 用它。

如果只有一个槽，`delete p` 就不知道该不该释放；如果 `deleting` 里不调整 `this`，多继承下又会把 B 子对象的地址当成整块内存去 `free`。两个槽是析构协议的一部分，不是实现偷懒。

### 2.6 表在哪，几张，什么时候写

`nm -C` 能看到：

```text
0000000000000e88 S vtable for Derived
0000000000000628 T non-virtual thunk to C::fb()
0000000000000898 T virtual thunk to VB::vf()
00000000000010a8 S VTT for VD
00000000000010e0 S construction vtable for VB-in-VD
```

几个结论：

- `vtable` 不是每个对象一份，而是每个多态类一个 **`vtable group`**：单继承一张表，多继承/虚继承多张子表；对象里只有 `vptr`。模板实例每个 `T` 一份。
- `vtable` 通常在只读数据段（`macOS` 上是 `__DATA_CONST` 一类），多个翻译单元里的同一张表靠 `weak`/`COMDAT` 合并成一份。
- 虚继承会多出 `construction vtable` 和 `VTT`（`virtual table table`），构造期间用；这也是虚继承“更重”的一部分。
- `vptr` 是对象的一部分，构造时写、拷贝/移动时按目标类型重写。`memcpy` 一个多态对象，`vptr` 抄过去，虚调用可能跳到错误的表。

我用的是 `Apple clang` 17；`GCC` 的 `-fdump-lang-class` 输出格式不同，`MSVC` 的 `vtordisp` 又是另一套。别把本文的字段顺序当成跨编译器协议，把它当成读 `dump` 的练习。

### 2.7 `RTTI` 结点和 `__dynamic_cast`

`vtable` 第 1 项指向 `RTTI`。`Itanium ABI` 里 `RTTI` 不是一个 `type_info` 就完事，而是三种结点：

```cpp
struct __class_type_info : std::type_info {
    // 虚函数：__do_upcast / __do_dyncast / __do_find_public_src ...
};

struct __si_class_type_info : __class_type_info {
    const __class_type_info* __base_type;   // 单继承，一条链
};

struct __vmi_class_type_info : __class_type_info {
    unsigned int __flags;                   // public / virtual 等
    unsigned int __base_count;
    struct __base_class_type_info {
        const __class_type_info* __base_type;
        long __offset_flags;                // 偏移 + 访问/虚基类标志
    } __base_info[1];
};
```

单继承用 `__si_class_type_info`，`__dynamic_cast` 顺着 `__base_type` 走；多继承/虚继承用 `__vmi_class_type_info`，它带一个基类数组，每个基类存“类型 + 偏移 + 标志”，虚基类还要在运行时读 `vbase offset`。所以 `dynamic_cast` 不是一次指针加减，是一次类型图搜索；虚继承越多，图越绕。

`-fno-rtti` 会把这三类结点和相关支持拿掉，`dynamic_cast` 直接编译失败：

```text
error: use of dynamic_cast requires -frtti
```

虚调用本身不依赖 `RTTI`。关掉 `RTTI` 后 `vtable` 还在，只是 `typeid` / `dynamic_cast` 不能用了。这也是为什么有些嵌入式项目敢开 `-fno-rtti`：它们不用类型图，只用虚函数。

把这一节压成一条链：`this → *(void**)this → vptr[slot] → thunk? → 函数`。多继承多一次 `this` 调整，虚继承多一次 `vbase`/`vcall offset` 读取。记住这条链，比记住六项的名字有用。

读这张表常犯的一个错，是把 `offset_to_top` 当成析构偏移；用 `dynamic_cast<void*>` 打一次地址就能对上。

## 三、覆盖只是换一个槽

### 3.1 `Derived` 只换了三个位置

```text
Vtable for 'Derived' (6 entries).
   0 | offset_to_top (0)
   1 | Derived RTTI
       -- (Base, 0) vtable address --
       -- (Derived, 0) vtable address --
   2 | void Derived::f()
   3 | void Base::g()
   4 | Derived::~Derived() [complete]
   5 | Derived::~Derived() [deleting]
```

和 `Base` 对比，只有三处变了：`RTTI` 变成 `Derived`，0 号槽从 `Base::f` 换成 `Derived::f`，析构两槽换成 `Derived` 的。1 号槽仍是 `Base::g`，因为 `Derived` 没覆盖 `g`。

**覆盖的本质就是同一个槽位换一个函数指针**。槽位按基类声明顺序固定，派生类只改内容，不改变顺序。这是虚调用能工作的前提，也是 `ABI` 脆弱的原因：在中间插一个虚函数，后面所有槽位都平移。

`Derived` 的 `VTable indices` 只列了三项：

```text
VTable indices for 'Derived' (3 entries).
   0 | void Derived::f()
   2 | Derived::~Derived() [complete]
   3 | Derived::~Derived() [deleting]
```

`g` 没列，因为它是继承来的，派生类没有重新声明。索引是“派生类自己覆盖/新增的槽”，不是整张表的全部。

![Base 和 Derived 只差几个槽](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-single-inheritance-v1.png))

### 3.2 覆盖、隐藏、切片

三个词经常混：

- **覆盖（`override`）**：基类 `virtual`，派生类签名一致，同一个槽位换指针。
- **隐藏（`hide`）**：派生类写了同名函数但签名不一致，或基类没 `virtual`。它在派生类作用域里把基类名字挡住，不进 `vtable`。
- **切片（`slice`）**：`Base b = d;` 只拷基类子对象，`b` 的 `vptr` 被设成 `Base` 的表，动态类型没了。

切片那张表长这样：`b` 是完整的 `Base` 对象，有自己的 `vptr`，指向 `Base` 的 `vtable`，不是“缺了派生部分的 `Derived`”。所以 `b.f()` 就会调 `Base::f`，和源对象 `d` 无关。

协变返回（`Base* clone()` 覆盖成 `Derived* clone()`）在 `Itanium ABI` 里也会生成 `thunk`，用来把返回的 `Derived*` 调整成 `Base*`。返回类型是槽位合同的一部分，不是随便换。

`nm -C` 里能看到 `covariant return thunk to D::clone() const`。单继承、返回地址不需要调整时，编译器可能省掉它；多继承下 `D` 不在偏移 0，就必须有，否则调用方拿到的 `Base*` 指不到完整对象。

### 3.3 虚调用在汇编里的三步

把调用放进一个看不见动态类型的函数：

```cpp
__attribute__((noinline)) void call_f(Base* p) { p->f(); }
__attribute__((noinline)) void call_g(Base* p) { p->g(); }
```

`clang++ -O2 -S` 的真实汇编（`arm64`）：

```text
__Z6call_fP4Base:
	ldr	x8, [x0]          ; x8 = *this，取 vptr
	ldr	x1, [x8]          ; x1 = vptr[0]，f 的槽
	br	x1                ; 尾调用过去

__Z6call_gP4Base:
	ldr	x8, [x0]          ; 取 vptr
	ldr	x1, [x8, #8]      ; vptr[1]，g 的槽
	br	x1
```

三件事一眼可见：

1. `this` 就是 `x0`，`vptr` 是它的头一个字。
2. 槽位是字节偏移：`f` 在 `+0`，`g` 在 `+8`。
3. 调用是 `br`（尾调用优化掉了 `blr`）。如果后面还有代码，会是 `blr x1`。

查虚表的动作就这些，没有哈希查找。

### 3.4 贵在内联墙，不在那一跳

单次虚调用本身不贵：两次 `load` + 一次间接跳转，几个周期。真正贵的是**它挡住了内联**。

`f` 只有一行时，直接调用会被内联、常量传播、无用代码消除；虚调用让编译器看不见目标，后面一串优化都弱了。热循环里每个元素一次 `p->f()`，成本可能比 `f` 本身还大。

能把税拿回来的手段：

- `final` 类或 `final` 函数：编译器知道没有更派生的覆盖，可以去虚化。
- `LTO` / 全程序优化：跨翻译单元看见只有一份覆盖。
- `PGO` / `speculative devirtualization`：推测动态类型，加类型检查。
- 把闭集改成 `variant` + `visit`，或 `CRTP`，把派发挪到编译期。

`final` 的效果可以直接看汇编。`Mid` 没加 `final`，`call_mid` 仍是虚调用；`Final` 加了 `final`，整个函数被内联成一次 `puts`：

```cpp
struct Mid : Base { void f() override { std::puts("Mid::f"); } };
struct Final final : Base { void f() override { std::puts("Final::f"); } };

__attribute__((noinline)) void call_mid(Mid* p) { p->f(); }
__attribute__((noinline)) void call_final(Final* p) { p->f(); }
```

```text
call_mid:
	ldr	x8, [x0]
	ldr	x1, [x8]
	br	x1

call_final:
	adrp	x0, l_.str@PAGE
	add	x0, x0, l_.str@PAGEOFF
	b	_puts
```

`Final` 是 `final`，编译器确定不会再有派生类覆盖 `f`，于是把 `f` 内联到 `call_final` 里，连 `vtable` 都不看。`Mid` 不行，因为 `Mid*` 可能指向更派生的类。`LTO`/`PGO` 能在更大范围内做同样的事，但 `final` 是成本很低的一刀。

间接跳转还要吃分支预测和 `Spectre` 缓解（`retpoline` / `IBT`）的成本；安全加固越重，虚调用越贵。这也是为什么高频交易、音视频这类热路径，宁愿用模板或 `variant` 把派发挪到编译期。

别把它们当优化技巧。先问要不要运行时多态，再谈怎么省这一跳；虚函数不是默认，是需要时才打开的开关。

## 四、多继承要调两次 `this`

![多继承的两个 vptr 与 thunk](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-multiple-inheritance-v1.png))

### 4.1 两个子对象，两只 `vptr`

```cpp
struct A { virtual void fa(); virtual ~A(); int a; };
struct B { virtual void fb(); virtual ~B(); int b; };
struct C : A, B { void fa() override; void fb() override; ~C() override; int c; };
```

真实布局：

```text
0 | struct C
0 |   struct A (primary base)
0 |     (A vtable pointer)
8 |     int a
16 |   struct B (base)
16 |     (B vtable pointer)
24 |     int b
28 |   int c
  | [sizeof=32, dsize=32, align=8,
  |  nvsize=32, nvalign=8]
```

`C` 里有两个 `vptr`：A 子对象在 0，B 子对象在 16。`a` 在 8，`b` 在 24，`c` 在 28，总共 32。

指针调整是真实的：

```text
&z=0x16d21e820  px=0x16d21e820  py=0x16d21e830  diff=16
```

`C*` 转 `B*` 不是免费换类型，是地址加 16。`static_cast<B*>(pc)` 会做这个加法；`reinterpret_cast<B*>(pc)` 不会。后者拿到的是“指向 C 起始地址的 B*”，它后面的 `vptr` 其实是 A 的表，`pb->fb()` 会按 B 的槽位去 A 的表里取，轻则调错函数，重则进程异常退出。**多继承下不要对基类指针用 `reinterpret_cast`**，这不是风格，是正确性。

### 4.2 两张子表，多一个直接入口

```text
Vtable for 'C' (11 entries).
   0 | offset_to_top (0)
   1 | C RTTI
       -- (A, 0) vtable address --
       -- (C, 0) vtable address --
   2 | void C::fa()
   3 | C::~C() [complete]
   4 | C::~C() [deleting]
   5 | void C::fb()
   6 | offset_to_top (-16)
   7 | C RTTI
       -- (B, 16) vtable address --
   8 | void C::fb()
       [this adjustment: -16 non-virtual] method: void B::fb()
   9 | C::~C() [complete]
       [this adjustment: -16 non-virtual] method: B::~B()
  10 | C::~C() [deleting]
       [this adjustment: -16 non-virtual] method: B::~B()
```

这张表要分三段读：

- **0–5 是 `primary` 子表**（A 在偏移 0）：`offset`、`RTTI`、`fa`、析构两槽，末尾多一个 `C::fb` 的直接入口。
- **6–10 是 B 子表**（B 在偏移 16）：`offset_to_top(-16)`、`RTTI`、`fb` 的 `thunk`、析构两槽的 `thunk`。
- 为什么同一个 `C::fb` 出现两次？`primary` 表里那份是给“已经是 `C*`/`A*`”的调用用的，`this` 已经指向完整对象，直接进；B 子表里那份是给 `B*` 调用用的，`this` 指向 B 子对象，必须先减 16 才回到 `C`，所以是 `thunk`。

`offset_to_top(-16)` 也是同一个道理：B 子表的地址点在 `C+16`，完整对象在 `C+0`，差 -16。

### 4.3 `thunk` 只做一件事

```text
00000000000006b4 <non-virtual thunk to C::fb()>:
     6b4: sub  sp, sp, #0x10
     6b8: str  x0, [sp, #0x8]
     6bc: ldr  x8, [sp, #0x8]
     6c0: subs x0, x8, #0x10      ; this -= 16
     6c4: add  sp, sp, #0x10
     6c8: b    C::fb()
```

`subs x0, x8, #0x10` 就是 `this -= sizeof(A 子对象)`。调整完再跳到真正的 `C::fb`。B 子表里的 `fb` 槽指向这段 `thunk`，不直接指向 `C::fb`。

这也解释了 `delete pb` 为什么能对：B 子表里的 `deleting destructor` 槽也是一个 `thunk`，先把 `this` 调回完整对象，再走 `C::~C` 和 `operator delete`。前提是 `B` 的析构是虚的；如果 `~B` 非虚，`delete pb` 根本不会看 `vtable`，只按 `B*` 静态析构，然后对 `B` 子对象地址做 `operator delete`，堆元数据被改写。

![thunk 把 B* 拉回 C 的起点](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-thunk-handoff-v1.png))

非虚析构的后果，跑一遍就清楚：

```cpp
#include <cstdio>
#include <string>

struct NB {
    ~NB() { std::puts("~NB"); }
};

struct ND : NB {
    ~ND() { std::puts("~ND"); }
    std::string s = "a long string that will not be destroyed";
};

int main() {
    NB* p = new ND;
    delete p;
}
```

输出只有一行：

```text
~NB
```

`~ND` 没跑，`std::string` 的缓冲也没有释放。单继承下 `operator delete` 的地址还是对象起点，所以未必立刻出错；多继承下 `B` 子对象不在偏移 0，`operator delete` 拿到的就是错地址，问题更直接。基类析构必须是虚的，不是“以防万一”。

### 4.4 `primary base` 与 `secondary base`

`C : A, B` 里，A 是 **`primary base`**：它是起始的那个“有 `vptr` 的非虚基类”，直接和 C 共享偏移 0 的那只 `vptr`。B 是 **`secondary base`**：它需要一个自己的 `vptr` 和一张自己的子表。

所以“多继承有几个 `vptr`”不是“有几个基类”，而是“有几个需要独立地址点的多态基类子对象”。`C` 是 2 个，不是 3 个——C 自己没有额外的 `vptr`，它复用了 A 的那只。

空基类优化（`EBO`）能把没有 `vptr` 的空基类压到 0 字节，但**有虚函数的空基类压不掉**，因为它需要一个 `vptr`。`[[no_unique_address]]` 对成员有效，对基类的 `vptr` 也救不了。

### 4.5 `dynamic_cast` 怎么找回头

```cpp
Z z;
X* px = &z;   // 0
Y* py = &z;   // +16
dynamic_cast<void*>(py);   // 回到 &z
```

真实输出：

```text
dynamic_cast<void*>(py)=0x16d21e820  &z=0x16d21e820
```

它读 `py` 指向的 B 子表，取 `offset_to_top(-16)`，加到 `py` 上，得到完整对象。`offset_to_top` 的第二个用途在这里。`dynamic_cast<Y*>(px)` 反向也要走 `RTTI` 图，不只是加减偏移，所以它比 `static_cast` 慢得多。

## 五、虚继承把基类挪到对象尾部

![虚继承的共享基类与 vbase offset](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-virtual-inheritance-v1.png))

### 5.1 一份 `VA`，三个 `vptr`

```cpp
struct VA { virtual void vf(); virtual ~VA(); int va; };
struct VB : virtual VA { void vf() override; int vb; };
struct VC : virtual VA { void vf() override; int vc; };
struct VD : VB, VC { void vf() override; int vd; };
```

真实布局：

```text
0 | struct VD
0 |   struct VB (primary base)
0 |     (VB vtable pointer)
8 |     int vb
16 |   struct VC (base)
16 |     (VC vtable pointer)
24 |     int vc
28 |   int vd
32 |   struct VA (virtual base)
32 |     (VA vtable pointer)
40 |     int va
  | [sizeof=48, dsize=44, align=8,
  |  nvsize=32, nvalign=8]
```

`VA` 只出现一次，放在对象尾部（偏移 32）。`VB`、`VC` 各有一个 `vptr`，`VA` 自己还有一个 `vptr`，所以 `VD` 一共三个 `vptr`，大小 48。

`nvsize=32` 是“不含虚基类”的大小；`dsize=44` 是数据总大小；48 是对齐后的对象大小。这三个数分开，正是虚继承把“固定部分”和“共享部分”拆开的结果。

### 5.2 十九项怎么读

```text
Vtable for 'VD' (19 entries).
   0 | vbase_offset (32)
   1 | offset_to_top (0)
   2 | VD RTTI
       -- (VB, 0) vtable address --
       -- (VD, 0) vtable address --
   3 | void VD::vf()
   4 | VD::~VD() [complete]
   5 | VD::~VD() [deleting]
   6 | vbase_offset (16)
   7 | offset_to_top (-16)
   8 | VD RTTI
       -- (VC, 16) vtable address --
   9 | void VD::vf()
       [this adjustment: -16 non-virtual] method: void VC::vf()
  10 | VD::~VD() [complete]
       [this adjustment: -16 non-virtual] method: VC::~VC()
  11 | VD::~VD() [deleting]
       [this adjustment: -16 non-virtual] method: VC::~VC()
  12 | vcall_offset (-32)
  13 | vcall_offset (-32)
  14 | offset_to_top (-32)
  15 | VD RTTI
       -- (VA, 32) vtable address --
  16 | void VD::vf()
       [this adjustment: 0 non-virtual, -24 vcall offset offset] method: void VA::vf()
  17 | VD::~VD() [complete]
       [this adjustment: 0 non-virtual, -32 vcall offset offset] method: VA::~VA()
  18 | VD::~VD() [deleting]
       [this adjustment: 0 non-virtual, -32 vcall offset offset] method: VA::~VA()
```

三段：

- **0–5 是 `VB` 子表**：`vbase_offset(32)` 告诉运行时“从 `VB` 到 `VA` 差 32”；然后是 `offset`、`RTTI`、`vf`、析构两槽。
- **6–11 是 `VC` 子表**：`vbase_offset(16)`，从 `VC`（偏移 16）到 `VA`（偏移 32）差 16；`vf` 和析构是 `-16` 的普通 `thunk`。
- **12–18 是 `VA` 子表**：两个 `vcall_offset(-32)`、`offset_to_top(-32)`、`RTTI`，然后 `vf` 和析构是 **`virtual thunk`**，调整量写成“0 `non-virtual`, -24 `vcall offset offset`”。

### 5.3 `vbptr` 和 `vbase offset`

虚继承下，`VB` 里访问 `va` 时，编译器不能写死偏移，因为 `VA` 的位置取决于最终派生类：`VB` 单独用的时候，`VA` 可能就在 `VB` 后面；在 `VD` 里，`VA` 被挪到尾部。

所以每个中间子对象里有一个 `vbptr`（指向自己子表里存 `vbase_offset` 的位置）。访问 `va` 的步骤是：

1. 从 `this` 取 `vbptr`；
2. 从 `vbptr` 指向的表项读 `vbase_offset`；
3. `this + vbase_offset` 才是 `VA` 子对象；
4. 再取 `va`。

多一次 `load`、多一次加法。`vbase_offset(32)` 和 `(16)` 就是第 2 步读出来的数。

### 5.4 `vcall offset` 再绕一层

`VA` 子表里的 `vf` 不是普通 `thunk`，是 **`virtual thunk`**。原因是：从 `VA*` 调用 `vf` 时，`this` 指向 `VA` 子对象（偏移 32），但真正要执行的是 `VD::vf`，它期望 `this` 指向完整对象（偏移 0）。差 -32。

那为什么不直接写 -32？因为 `VD` 的布局在编译 `VA` 子表时未必知道；虚基类的位置由最终派生类决定。所以 `thunk` 里写的是“去 `vtable` 的 -24 字节处读一个 `vcall_offset`，把读到的值加到 `this` 上”。实际读出来是 -32，效果一样，但**偏移是运行时从表里取的**，不是编译期钉死的。

`nm` 里那堆 `virtual thunk to VD::vf()` 就是这么来的。它们比普通 `thunk` 多一次表读取，所以虚继承的虚调用更重。

### 5.5 构造顺序，A B C D

虚继承还有一个容易答错的地方：虚基类由**最终派生类**初始化。实测：

```text
-- virtual diamond --
A
B
C
D

-- normal diamond --
NA
NB
NA
NC
ND
```

虚继承的菱形只构造一次 `A`，顺序是 `A → B → C → D`。普通菱形会构造两份 `A`，顺序是 `NA → NB → NA → NC → ND`。

`B`、`C` 的构造函数初始化列表里对 `A` 的调用，在它们作为“中间类”时会被忽略；只有 `D` 负责 `A`。这也是为什么虚基类的构造函数参数要由最终派生类传，中间类管不着。

普通菱形下 `D d; A* p = &d;` 是二义的，因为有两份 `A`；虚继承下一份 `A`，不二义。代价是布局更绕、访问更慢、构造更复杂。**没有共享状态或共享接口的强需求，不要预防性虚继承**。

虚继承还会生成 `construction vtable` 和 `VTT`（`virtual table table`）。构造 `VD` 的过程中，`VB`、`VC` 子对象在 `VA` 还没完全构造时用的是 `construction vtable`；`VTT` 是一个指针数组，按构造阶段把各个子对象的 `vptr` 指到正确的表。构造完成后，`vptr` 才换成最终表。这也是 `nm` 里能看到 `construction vtable for VB-in-VD` 和 `VTT for VD` 的原因。

构造 `VD` 时，`VB` 子对象用的不是最终表，而是 `construction vtable`。`dump` 里能看到：

```text
Construction vtable for ('VB', 0) in 'VD' (13 entries).
   0 | vbase_offset (32)
   1 | offset_to_top (0)
   2 | VB RTTI
       -- (VB, 0) vtable address --
   3 | void VB::vf()
   4 | VB::~VB() [complete]
   5 | VB::~VB() [deleting]
   ...
  10 | void VB::vf()
       [this adjustment: 0 non-virtual, -24 vcall offset offset] method: void VA::vf()
```

主表槽是 `VB::vf`，不是 `VD::vf`。因为 `VD` 还没构造完，`VB` 构造期间的虚调用只能落到 `VB`；构造完，`vptr` 换成最终表，才指向 `VD::vf`。`VTT` 就是这些 `construction vtable` 的指针数组，构造器按阶段取用。

## 六、构造的时候 `vptr` 指向谁

![构造析构期间 vptr 的切换](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-ctor-dtor-v1.png))

### 6.1 先看一段输出

```cpp
struct CB {
    CB() { who(); }
    virtual void who() { std::puts("CB::who"); }
    virtual ~CB() { who(); }
};

struct CD : CB {
    void who() override { std::puts("CD::who"); }
};

int main() { CD cd; }
```

实测输出：

```text
CB::who
CB::who
```

构造时一次，析构时一次，都是 `CB::who`，不是 `CD::who`。

### 6.2 `vptr` 的切换时机

- 进入 `CB` 构造函数体之前，`vptr` 被写成 `CB` 的 `vtable`；所以 `CB()` 里调 `who()` 落到 `CB::who`。
- `CB` 构完、进入 `CD` 构造函数体之前，`vptr` 改成 `CD` 的 `vtable`；`CD` 的函数体里再调 `who()` 才会落到 `CD::who`。
- 析构反过来：先进入 `~CD` 函数体，`vptr` 是 `CD` 的表；`~CD` 体跑完、进入 `~CB` 之前，`vptr` 改回 `CB` 的表；所以 `~CB` 里调 `who()` 落到 `CB::who`。

这不是编译器“保守”，是必须：`CD` 的成员在 `CB` 构造期间还没构造，`CD::who` 如果碰了 `CD` 的成员就是访问未初始化内存。`vptr` 指向当前构造层，是类型系统在保护你。

### 6.3 纯虚调用直接 `terminate`

构造/析构期间如果调到纯虚函数，槽里通常是 `__cxa_pure_virtual`，进去就 `std::terminate`。因为当前层没有实现，派生层还没准备好。不要在构造/析构里调纯虚，也不要把 `this` 丢给异步队列让它“等会儿再调虚函数”。

### 6.4 和 Java/Python 的分叉

Java 在构造里调 `self.method()` 会落到派生覆盖（派生字段还是默认值）；Python 的 `__init__` 里调 `self.method()` 也会落到派生，因为对象已经是那个 `class`。C++ 不允许，因为对象还没完全变成派生类型。

从这两门语言过来，容易把“构造里调到基类”误判成“对象造错了”。对象是对的，绑定是按当前构造层走的。

## 七、槽位顺序就是 `ABI`

![槽位顺序一变，旧插件就对不上](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-abi-v1.png))

### 7.1 槽位按声明顺序排

`vtable` 的槽位按声明顺序排。假设库里有：

```cpp
struct Base {
    virtual void f();
    virtual void g();
    virtual ~Base();
};
```

你在 `f` 和 `g` 中间插一个 `virtual void h();`，`g` 的槽位从 1 变成 2，析构从 2/3 变成 3/4。已经编译好的调用方还在按旧槽位取函数指针，`p->g()` 会调到 `h`，`delete p` 会调到错误的析构槽。**只在末尾追加虚函数**，不要插在中间，不要删，不要改顺序。

`final` 不改变布局，可以加；加/删 `virtual`、改继承关系、改虚基类会改布局，属于 `ABI break`。`-fabi-version` 管一些细节，但不是万能药。

### 7.2 跨 `DSO` 的 `RTTI` 和 `vtable`

`nm` 里 `vtable for Derived` 是 `weak` 符号，多个 `.so` 各自实例化同一张表时，动态链接器会合并。但 `RTTI` 的合并有前提：类型定义一致、可见性一致。跨 `DSO` 的 `dynamic_cast` 失败，常见原因是两边各有一份 `type_info`，指针不相等；`-fvisibility=hidden` 用错、`inline` 函数里的局部类型、插件和主程序编译选项不一致，都会撞上。

跨模块的库边界，稳妥做法是：

- 只暴露纯虚接口 + 工厂函数，析构通过虚函数或 `destroy()` 走回分配侧。
- 不在头文件里给已发布的多态类加虚函数。
- 需要更强隔离就退到 `C ABI`，C++ 类型不出边界。
- 用 `abi-compliance-checker` / `abi-dumper` 做发布前检查，别靠人眼。

### 7.3 `typeid` 的名字不是协议

前面看到 `1Z`。`type_info::name()` 是实现定义的，`libstdc++`/`libc++`/`MSVC` 三种输出，跨编译器、跨版本都可能变。日志里想要可读类型名，自己维护 `virtual const char* name() const`，或编译期反射（C++26）再生成。不要把 `typeid().name()` 写进协议、数据库、缓存 `key`。

## 八、面试官会追着问的地方

![面试官会追着问的地方](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/vtable-qa-v1.png))

**Q1  `vptr` 占几个字节，`vtable` 存在哪？**

64 位下通常 8 字节，放在对象偏移 0；`vtable` 是每个多态类一份，通常在只读数据段，多个 `TU` 靠 `weak`/`COMDAT` 合并。标准不规定偏移，别写依赖代码。

**Q2  一个类几张 `vtable`，一个对象几个 `vptr`？**

严格说是一个多态类一个 **`vtable group`**：单继承一张表；多继承每个需要独立地址点的多态基类一张子表；虚继承再加上虚基类子表和 `construction vtable`/`VTT`。对象里的 `vptr` 数等于“需要独立地址点的多态子对象数”，`C : A, B` 是 2 个，`VD : VB, VC`（虚继承 `VA`）是 3 个。

**Q3  虚析构为什么两个槽？`delete p` 走哪个？**

`complete` 只析构，`deleting` 析构完再 `operator delete`。`delete p` 走 `deleting`；显式 `p->~Base()` 或基类子对象析构走 `complete`。两个槽是“析构”和“释放”分离的协议。

**Q4  多继承为什么两个 `vptr`，`thunk` 干什么？**

每个需要独立地址点的基类子对象要自己的 `vptr` 和子表。通过 `B*` 调 `C::fb` 时，`this` 指向 B 子对象（偏移 16），`thunk` 先 `this -= 16` 回到 C，再跳 `C::fb`。析构的 `deleting` 槽同理。

**Q5  虚继承的 `vbptr` 和 `vbase offset` 是什么？**

虚基类位置由最终派生类决定，不能写死。中间子对象里的 `vbptr` 指向自己子表中存 `vbase_offset` 的位置；访问虚基类成员时，先读偏移再加到 `this` 上。多一次 `load` 和加法，所以虚继承更重。

**Q6  构造/析构里调虚函数能多态吗？**

不能。基类构造期间 `vptr` 指向基类表，派生构造体开始前才切换；析构反过来。调到纯虚会进 `__cxa_pure_virtual` 然后 `terminate`。原因是派生部分还没构造/已经析构，不能让它被调用。

**Q7  `dynamic_cast` 怎么实现，为什么慢？**

读 `vptr` 取 `RTTI`，在 `__class_type_info` / `__si_class_type_info` / `__vmi_class_type_info` 组成的类型图上查找；多继承/虚继承还要用 `offset_to_top` 和 `vbase` 信息调整指针。一次几十到几百纳秒，不要放热路径。能用虚函数、`variant`、`visitor` 解决就别用它。

**Q8  `reinterpret_cast` 基类指针为什么错？**

它不改地址。多继承下 `C*` 转 `B*` 需要 +16；`reinterpret_cast` 给你一个指向 C 起始地址的 `B*`，它后面的 `vptr` 是 A 的表，按 B 的槽取函数就错了。用 `static_cast`（有继承关系、编译期可算）或 `dynamic_cast`（运行时检查）。

**Q9  加一个虚函数为什么会改动 `ABI`？**

槽位按声明顺序排，中间插入会让后面所有槽平移。旧调用方按旧偏移取函数指针，调到错的函数；旧派生类的表也对不上。只在末尾追加，或走 `PIMPL`/纯虚接口隔离。

**Q10  `typeid(*p).name()` 能当协议吗？**

不能。实现定义，`libc++` 给 `1Z`，`libstdc++` 给 `7Derived`，`MSVC` 又是另一种；跨编译器、跨版本都不稳。要稳定名字就自己写虚函数返回，或编译期生成。

## 九、把这套东西跑一遍

完整代码（`vtable_lab.cpp`）：

```cpp
#include <cstdio>

struct Base {
    virtual void f() { std::puts("Base::f"); }
    virtual void g() { std::puts("Base::g"); }
    virtual ~Base() { std::puts("~Base"); }
    int n = 1;
};

struct Derived : Base {
    void f() override { std::puts("Derived::f"); }
    ~Derived() override { std::puts("~Derived"); }
    int m = 2;
};

struct A {
    virtual void fa() {}
    virtual ~A() = default;
    int a = 1;
};

struct B {
    virtual void fb() {}
    virtual ~B() = default;
    int b = 2;
};

struct C : A, B {
    void fa() override {}
    void fb() override {}
    ~C() override {}
    int c = 3;
};

struct VA {
    virtual void vf() {}
    virtual ~VA() = default;
    int va = 1;
};

struct VB : virtual VA {
    void vf() override {}
    int vb = 2;
};

struct VC : virtual VA {
    void vf() override {}
    int vc = 3;
};

struct VD : VB, VC {
    void vf() override {}
    int vd = 4;
};

struct CB {
    CB() { who(); }
    virtual void who() { std::puts("CB::who"); }
    virtual ~CB() { who(); }
};

struct CD : CB {
    void who() override { std::puts("CD::who"); }
};

__attribute__((noinline)) void call_f(Base* p) { p->f(); }
__attribute__((noinline)) void call_g(Base* p) { p->g(); }
__attribute__((noinline)) void call_fb(B* p) { p->fb(); }

int main() {
    Derived d;
    Base* pb = &d;
    pb->f();

    C c;
    A* pa = &c;
    B* pbb = &c;
    pa->fa();
    pbb->fb();
    std::printf("&c=%p pa=%p pbb=%p diff=%td\n",
                (void*)&c, (void*)pa, (void*)pbb,
                (char*)pbb - (char*)&c);

    VD vd;
    VA* pva = &vd;
    pva->vf();

    CD cd;

    call_f(pb);
    call_g(pb);
    call_fb(pbb);
    return 0;
}
```

命令：

```bash
## 1. 对象布局
clang++ -std=c++17 -Xclang -fdump-record-layouts -c vtable_lab.cpp

## 2. vtable 布局
clang++ -std=c++17 -Xclang -fdump-vtable-layouts -c vtable_lab.cpp

## 3. 汇编
clang++ -std=c++17 -O2 -S vtable_lab.cpp -o vtable_lab.s

## 4. thunk 符号与反汇编
clang++ -std=c++17 -c vtable_lab.cpp -o vtable_lab.o
nm -C vtable_lab.o | grep -E 'vtable|thunk|VTT'
objdump -d --demangle vtable_lab.o | grep -A8 'non-virtual thunk to C::fb'
```

预期能看到：

- `sizeof(Base)==16`、`sizeof(Derived)==16`、`sizeof(C)==32`、`sizeof(VD)==48`。
- `&c` 和 `B*` 差 16。
- `call_f` 里 `ldr x8,[x0]`、`ldr x1,[x8]`、`br x1`；`call_g` 里偏移是 `#8`。
- `non-virtual thunk to C::fb()` 里有 `subs x0, x8, #0x10`。
- `CD cd;` 构造和析构各打印一次 `CB::who`。

把 `B::~B` 改成非虚，再 `delete pbb;`，加 `ASAN`，能看到堆错误或泄漏；把 `B*` 的转换改成 `reinterpret_cast`，`call_fb` 会调到错误的位置。这两个实验比背十遍“虚析构要虚”有用。

## 十、最后一跳

把 `vtable` 当成“一张函数指针表”，会漏掉四件事：

- **对象布局**：`vptr` 放哪、成员怎么排、多继承几个子对象；
- **`this` 调整**：普通 `thunk` 减固定偏移，`virtual thunk` 从表里读 `vcall offset`；
- **`RTTI`**：`typeid` 和 `dynamic_cast` 怎么从 `vptr` 走到类型图；
- **析构协议**：`complete` 与 `deleting` 两个槽，决定 `delete p` 到底释放谁。

面试问“虚函数怎么实现”，答“查表”只能算及格。能说清表里六项、多继承两张子表、`thunk` 的 `sub #16`、虚继承的 `vbase_offset`、构造期 `vptr` 切换，才算把这一跳看穿。

会写虚函数是入门。能从一张 `vtable` 读出 `this` 怎么调、析构怎么走、`ABI` 怎么断，才是进阶。

> 数据说明：布局、汇编、地址和运行输出来自作者本机 `Apple clang` 17（`macOS` 15.5，`arm64`，2026 年 11 月）；初稿由 AI 辅助整理，插图由 AI 生成，技术数据经作者复现核对。`GCC`/`MSVC` 会不同，以你本机的 `dump` 为准。

## 十一、代码附录

下面这些文件都能单独编译。主实验 `vtable_lab.cpp` 在第九节也贴过一次，这里放一份完整版，方便直接复制。

### 11.1 `vtable_lab.cpp`

```cpp
#include <cstdio>

struct Base {
    virtual void f() { std::puts("Base::f"); }
    virtual void g() { std::puts("Base::g"); }
    virtual ~Base() { std::puts("~Base"); }
    int n = 1;
};

struct Derived : Base {
    void f() override { std::puts("Derived::f"); }
    ~Derived() override { std::puts("~Derived"); }
    int m = 2;
};

struct A {
    virtual void fa() {}
    virtual ~A() = default;
    int a = 1;
};

struct B {
    virtual void fb() {}
    virtual ~B() = default;
    int b = 2;
};

struct C : A, B {
    void fa() override {}
    void fb() override {}
    ~C() override {}
    int c = 3;
};

struct VA {
    virtual void vf() {}
    virtual ~VA() = default;
    int va = 1;
};

struct VB : virtual VA {
    void vf() override {}
    int vb = 2;
};

struct VC : virtual VA {
    void vf() override {}
    int vc = 3;
};

struct VD : VB, VC {
    void vf() override {}
    int vd = 4;
};

struct CB {
    CB() { who(); }
    virtual void who() { std::puts("CB::who"); }
    virtual ~CB() { who(); }
};

struct CD : CB {
    void who() override { std::puts("CD::who"); }
};

__attribute__((noinline)) void call_f(Base* p) { p->f(); }
__attribute__((noinline)) void call_g(Base* p) { p->g(); }
__attribute__((noinline)) void call_fb(B* p) { p->fb(); }

int main() {
    Derived d;
    Base* pb = &d;
    pb->f();

    C c;
    A* pa = &c;
    B* pbb = &c;
    pa->fa();
    pbb->fb();
    std::printf("&c=%p pa=%p pbb=%p diff=%td\n",
                (void*)&c, (void*)pa, (void*)pbb,
                (char*)pbb - (char*)&c);

    VD vd;
    VA* pva = &vd;
    pva->vf();

    CD cd;

    call_f(pb);
    call_g(pb);
    call_fb(pbb);
    return 0;
}
```

```bash
clang++ -std=c++17 -Wall -Wextra -o vtable_lab vtable_lab.cpp && ./vtable_lab
clang++ -std=c++17 -Xclang -fdump-record-layouts -c vtable_lab.cpp
clang++ -std=c++17 -Xclang -fdump-vtable-layouts -c vtable_lab.cpp
clang++ -std=c++17 -O2 -S vtable_lab.cpp -o vtable_lab.s
```

### 11.2 `vtable_runtime.cpp`

```cpp
#include <cstdio>
#include <cstddef>
#include <cstdint>

struct Base {
    virtual void f() { std::puts("Base::f"); }
    virtual void g() { std::puts("Base::g"); }
    virtual ~Base() { std::puts("~Base"); }
    int n = 1;
};

int main() {
    Base b;
    void** vptr = *(void***)&b;
    std::printf("obj        = %p\n", (void*)&b);
    std::printf("vptr       = %p\n", (void*)vptr);
    std::printf("vptr[-2]   = %lld   (offset_to_top)\n", (long long)(intptr_t)vptr[-2]);
    std::printf("vptr[-1]   = %p   (RTTI)\n", vptr[-1]);
    std::printf("vptr[0]    = %p   (f)\n", vptr[0]);
    std::printf("vptr[1]    = %p   (g)\n", vptr[1]);
    std::printf("vptr[2]    = %p   (~Base complete)\n", vptr[2]);
    std::printf("vptr[3]    = %p   (~Base deleting)\n", vptr[3]);
}
```

```bash
clang++ -std=c++17 -O0 -o vtable_runtime vtable_runtime.cpp && ./vtable_runtime
```

### 11.3 `lldb_test.cpp`

```cpp
struct Base {
    virtual void f() {}
    virtual void g() {}
    virtual ~Base() {}
    int n = 1;
};
Base g;
__attribute__((noinline)) void stop(Base& b) { (void)b; }
int main() { stop(g); }
```

```bash
clang++ -std=c++17 -g -O0 -o lldb_test lldb_test.cpp
lldb --batch -o "b _Z4stopR4Base" -o run \
  -o "p/x *(void**)&b" \
  -o "memory read -f x -s8 -c 6 *(void**)&b" \
  -o quit ./lldb_test
```

### 11.4 `final_devirt.cpp`

```cpp
#include <cstdio>

struct Base {
    virtual void f() { std::puts("Base::f"); }
};

struct Mid : Base {
    void f() override { std::puts("Mid::f"); }
};

struct Final final : Base {
    void f() override { std::puts("Final::f"); }
};

__attribute__((noinline)) void call_mid(Mid* p) { p->f(); }
__attribute__((noinline)) void call_final(Final* p) { p->f(); }
```

```bash
clang++ -std=c++17 -O2 -S final_devirt.cpp -o final_devirt.s
```

### 11.5 `nonvirt_dtor.cpp`

```cpp
#include <cstdio>
#include <string>

struct NB {
    ~NB() { std::puts("~NB"); }
};

struct ND : NB {
    ~ND() { std::puts("~ND"); }
    std::string s = "a long string that will not be destroyed";
};

int main() {
    NB* p = new ND;
    delete p;
}
```

```bash
clang++ -std=c++17 -O0 -o nonvirt_dtor nonvirt_dtor.cpp && ./nonvirt_dtor
```

### 11.6 `covariant.cpp`

```cpp
struct X { virtual ~X() = default; };
struct B {
    virtual B* clone() const;
    virtual ~B() = default;
};
struct D : X, B {
    D* clone() const override;
};
B* B::clone() const { return nullptr; }
D* D::clone() const { return nullptr; }
```

```bash
clang++ -std=c++17 -c covariant.cpp -o covariant.o
nm -C covariant.o | grep -i covariant
```

### 11.7 `nortti.cpp`

```cpp
#include <typeinfo>
struct B { virtual ~B() = default; };
struct D : B {};
int main() { D d; B* p = &d; return dynamic_cast<D*>(p) != nullptr; }
```

```bash
clang++ -std=c++17 -fno-rtti -c nortti.cpp -o /dev/null
## 预期：error: use of dynamic_cast requires -frtti
```

往期精选：
