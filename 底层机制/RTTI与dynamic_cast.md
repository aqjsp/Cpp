# 高频面试题 dynamic_cast，面试官问我它为什么比 static_cast 慢，我画了一张 RTTI 树

上周一位读者跟我说，他前阵子面到 dynamic_cast 这道题，被面试官一路问住了。

下面把这类面试里常见的几轮追问放在一起；标题沿用候选人的口吻，正文用“他”来叙述。代码、汇编和基准是我后来在 Linux 上补的。

这几轮追问不长，问题也不偏。他卡住的地方，不是不会用 `dynamic_cast`，而是不知道它到底在查什么。

把场景放到一次线上面试里。屏幕共享刚打开，面试官连自我介绍都省了，先给他贴了一段代码：

```cpp
struct Base { virtual ~Base() {} };
struct Derived : Base { int d = 2; };

Base* p = new Derived;
auto* a = static_cast<Derived*>(p);
auto* b = dynamic_cast<Derived*>(p);
```

面试官先开口：“这两行都能过，为什么第二行慢？”

他答得很快：“因为 `dynamic_cast` 要做运行时检查。”

面试官接着问：“检查什么？查表？查哪张表？”

他停了两秒，脑子里只有一句“它会看 RTTI”，再往下就断了。面试官没继续追，换了个话题。聊完之后，我把这段代码拆到汇编，才发现他背的那句“运行时检查”把四层成本压成了一个词。

下面的代码和输出都在 Linux 上重新跑过，环境和附录放在文末。

先给结论：`static_cast` 只做编译期偏移，`dynamic_cast` 要从对象头取到 RTTI 根节点，再沿基类图搜索目标类型。慢不在“多一次 if”，在调用、虚分派、图搜索，以及虚基类的偏移读取。

## 一、static_cast 算偏移，dynamic_cast 问对象

### 1.1 能编译，不代表对象真的是那个类型

把开头的代码跑起来，`static_cast<Derived*>(p)` 和 `dynamic_cast<Derived*>(p)` 都返回同一个地址。区别在 `p` 指向的对象不是 `Derived` 的时候：

```cpp
struct B { virtual ~B() {} };
struct D1 : B {};
struct D2 : B {};

B* b = new D1;
D2* p = dynamic_cast<D2*>(b);   // 返回 nullptr
D2& r = dynamic_cast<D2&>(*b);  // 抛 std::bad_cast
```

真实输出：

```text
pointer cast: d2=(nil)
reference cast: std::bad_cast
typeid(b)=P1B typeid(*b)=2D1
null typeid: std::bad_typeid
```

这里有三组容易混的东西：

- `typeid(b)` 看的是静态类型 `B*`，输出 `P1B`，也就是“指向 B 的指针”。
- `typeid(*b)` 看的是动态类型，输出 `2D1`，也就是 `D1`。
- 指针版失败返回 `nullptr`，引用版失败抛 `std::bad_cast`；对空指针解引用做 `typeid`，抛 `std::bad_typeid`。

`static_cast` 不会做这一步。它相信你写的类型关系，把 `B*` 按编译期算好的偏移调成 `D2*`。如果对象实际是 `D1`，这个指针指向的就是一块被重新解释的内存，后面的读写是未定义行为。`dynamic_cast` 不信任静态类型，它要去问对象本身。

这一步的代价，不是一次 `if`，而是一次运行时查询。查询的入口在对象头。

### 1.2 类型图只挂在多态对象上

`dynamic_cast` 的向下转型、交叉转型、`void*` 转型，以及动态 `typeid`，都有一个前提：源类型是多态的，也就是至少有一个虚函数。没有虚函数就没有 `vptr`，对象头里没有地方挂类型信息。向上转型到明确的非虚基类可以静态完成，不在此列。

向上转型到公开非虚基类时，编译器可以在编译期算完；虚基类会读一次 `vbase offset`，但不需要走类型图。向下转型、交叉转型、`void*` 转型才需要看动态类型。`typeid` 也一样：对多态类型的泛左值取 `typeid` 是运行时查询，对非多态类型或指针取 `typeid` 是静态结果。

这也解释了一个常见现象：同一个类，加了虚析构之后 `sizeof` 变大，`typeid(*p)` 才开始有动态含义。多出来的那个指针，不只是为了虚调用。

## 二、对象头往前两个机器字，是类型图的入口

### 2.1 `vptr[-1]` 是 `type_info`，`vptr[-2]` 是 `offset_to_top`

先用编译器把 `Derived` 的 `vtable` 打出来：

```text
Vtable for 'Derived' (4 entries).
   0 | offset_to_top (0)
   1 | Derived RTTI
       -- (Base, 0) vtable address --
       -- (Derived, 0) vtable address --
   2 | Derived::~Derived() [complete]
   3 | Derived::~Derived() [deleting]
```

`vptr` 指向的不是表的开头，而是首个虚函数槽；在这个 dump 里是 entry 2。往后退两个机器字：

- `vptr[-1]` 是 entry 1，指向 `Derived` 的 `type_info`。
- `vptr[-2]` 是 entry 0，是 `offset_to_top`，从当前子对象回到完整对象的偏移。

写一段探针验证：

```cpp
Derived der;
void* vptr = *(void**)&der;
void* ti = ((void**)vptr)[-1];
printf("vptr[-1]=%p &typeid=%p name=%s\n", ti, (void*)&typeid(der),
       typeid(der).name());
```

真实输出：

```text
vptr=0x5cbeb7ea7b70 vptr[-1]=0x5cbeb7ea7ab0 &typeid=0x5cbeb7ea7ab0 name=7Derived
```

`vptr[-1]` 和 `&typeid(der)` 是同一个地址。`7Derived` 是 Itanium ABI 的名字编码，`7` 是长度，不是类型的一部分。

很多人会把这两个位置记反。记法可以简单一点：`vptr` 指向函数槽，函数槽前面紧挨着 RTTI，再往前才是 `offset_to_top`。所以 `vptr[-1]` 是 RTTI，`vptr[-2]` 是偏移。

![对象头往前两个机器字：vptr 前一项是 type_info，前两项是 offset_to_top](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-vptr-header-cartoon-v1.png))

图里把对象头和表头拆开；具体地址和 dump 看上面的输出。

### 2.2 类类型的 RTTI 节点有三种，不是一张字符串表

在 Itanium ABI 的 x86-64 上，`type_info` 本身只有两个机器字：一个 `vptr`，一个名字指针。指针、函数、枚举还有别的子类；这里只讨论类类型。类类型里，单继承、多继承、虚继承会派生出三种常用节点：

- `__class_type_info`：16 字节，没有基类信息；`Base` 这种根节点用它。
- `__si_class_type_info`：24 字节，多一个 `__base_type` 指针；单继承链用它。
- `__vmi_class_type_info`：40 或 56 字节，带 `__flags`、`__base_count` 和一个 `__base_class_type_info[]` 数组；多继承、虚继承用它。40 = 16 + 8 + 一个 16 字节基类项，56 就是两个基类项。

`readelf` 和 `nm` 把大小与符号一起打出来：

```text
0000000000003ab0 18 V typeinfo for Derived     # 0x18 = 24
0000000000003ac8 10 V typeinfo for Base        # 0x10 = 16
0000000000003ad8 38 V typeinfo for Diamond     # 0x38 = 56
0000000000003b10 28 V typeinfo for Left        # 0x28 = 40
0000000000003b38 28 V typeinfo for Right       # 0x28 = 40

                 U vtable for __cxxabiv1::__class_type_info
                 U vtable for __cxxabiv1::__si_class_type_info
                 U vtable for __cxxabiv1::__vmi_class_type_info
```

![RTTI 节点大小：16、24、40、56 字节，基类项越多节点越大](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-node-sizes-cartoon-v1.png))

16 是根节点，24 多一个 `__base_type`，40 和 56 分别是一个、两个基类项。具体字段看上面的 `nm` 和对象布局。

末尾三行值得停一下：RTTI 节点自己也是多态对象，分别挂在这三种 `type_info` 子类的 `vtable` 上。`__dynamic_cast` 在搜索时调用的 `__do_dyncast`，就是这些节点上的虚函数。类型图不是一张静态表，而是一组会自己递归的对象。

单继承的图是一条链：`Derived` 的节点里存一个 `__base_type` 指向 `Base`。菱形继承的图严格说是一个 DAG，不是树：`Base` 会被两条路径共享。标题里说“树”，是顺着面试官的口语；看到共享节点，就要按图来想。`Diamond` 的节点里存两个基类项，分别指向 `Left` 和 `Right`；两个节点再各自指向同一份 `Base`，但带的是虚基类标志和运行时偏移。

![RTTI 类型图：Diamond 通过两条路径共享同一份 Base](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-tree-cartoon-v2.png))

先把关系记住：`Diamond` 分出 `Left`、`Right`，两条路径再汇到同一份 `Base`。具体大小和偏移看上面的 `nm` 和对象布局。

对象里的布局也对应这张图：

```text
sizeof(Base)=16 sizeof(Derived)=16 sizeof(Left)=32 sizeof(Right)=32 sizeof(Diamond)=48
diamond=0x7ffef5a54a88 left=0x7ffef5a54a88(+0) right=0x7ffef5a54a98(+16) base=0x7ffef5a54aa8(+32)
```

`Base` 的 16 字节是 `vptr` 8 加 `int` 4 再加对齐 4；`Derived` 仍是 16，因为 `Base` 占 0，`d` 接在 12。`Diamond` 48 字节，`Left` 子对象在 0，`Right` 子对象在 16，共享的 `Base` 子对象在 32。`Left` 和 `Right` 各自有自己的 `vptr`，虚基类偏移放在各自的 `vtable` 里；`Base` 只有一份，所以从任一子对象往上看，都要先回到完整对象。

## 三、一次转换的四步

### 3.1 编译器只负责把问题交给运行时

把 `dynamic_cast` 那一行编译出来，关键三行是：

```text
lea    typeinfo for Base, %rsi
lea    typeinfo for Derived, %rdx
xor    %ecx, %ecx                 # src2dst = 0
call   __dynamic_cast@plt
```

四个参数依次是：源地址、源类型的 `type_info`、目标类型的 `type_info`、一个编译期提示 `src2dst`。提示的取值有约定：

- `0` 或正数：源类型是目标类型的单个公开非虚基类，偏移就是这个数。
- `-1`：没有提示。
- `-2`：源类型不是目标类型的公开基类，通常是交叉转换。
- `-3`：源类型是多个公开基类，但不是虚基类。

![src2dst 提示的四种取值：0、-1、-2、-3](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-hints-cartoon-v1.png))

四张卡片对应四种编译期关系；0 是单个公开非虚基类，-1 没有提示，-2 通常是交叉转换，-3 是多个公开基类。具体调用点看下面的汇编。

交叉转换 `Left* → Right*` 的调用点，提示就是 `-2`：

```text
lea    typeinfo for Left, %rsi
lea    typeinfo for Right, %rdx
mov    $0xfffffffffffffffe, %rcx  # -2
call   __dynamic_cast@plt
```

而 `Base* → Diamond*` 因为 `Base` 是虚基类，提示是 `-1`：

```text
lea    typeinfo for Base, %rsi
lea    typeinfo for Diamond, %rdx
mov    $0xffffffffffffffff, %rcx  # -1
call   __dynamic_cast@plt
```

提示只影响快路径和搜索顺序，不改变语义。编译器知道多少，就先告诉运行时多少；不知道的部分，运行时再查。

### 3.2 运行时先回到完整对象

libstdc++ 的 `__dynamic_cast` 入口在 `libstdc++-v3/libsupc++/dyncast.cc`。去掉注释后，核心是这几步：

```cpp
const void *vtable = *static_cast<const void *const *>(src_ptr);
const vtable_prefix *prefix =
    adjust_pointer<vtable_prefix>(vtable, -offsetof(vtable_prefix, origin));
const void *whole_ptr = adjust_pointer<void>(src_ptr, prefix->whole_object);
const __class_type_info *whole_type = prefix->whole_type;
```

`prefix->whole_object` 就是 `vptr[-2]` 里的 `offset_to_top`，`prefix->whole_type` 就是 `vptr[-1]` 里的 `type_info`。先回到完整对象，再从完整对象的类型节点开始往下找。

然后是一个快路径：

```cpp
if (src2dst >= 0
    && src2dst == -prefix->whole_object
    && *whole_type == *dst_type)
  return const_cast<void *>(whole_ptr);
```

条件翻译成人话：编译器给了非负偏移，这个偏移和对象头里的 `offset_to_top` 对得上，并且完整对象的动态类型就是目标类型。三个条件同时成立，直接返回完整对象指针，不再走类型图。

`Base* → Derived*` 就命中这条路径：`src2dst` 是 0，`offset_to_top` 是 0，动态类型是 `Derived`，和 `dst_type` 相同。所以它虽然调了运行时函数，但没有做图搜索。

条件不成立，才进入慢路径：

```cpp
whole_type->__do_dyncast(src2dst, __class_type_info::__contained_public,
                         dst_type, whole_ptr, src_type, src_ptr, result);
```

`__do_dyncast` 是 `__class_type_info` 上的虚函数。单继承节点沿着 `__base_type` 递归一层；多继承节点遍历 `__base_info[]`，遇到虚基类再读 `vbase offset`。每到一个节点，都要比较一次 `*this == *dst_type`。

单继承节点的实现很短：

```cpp
if (*this == *dst_type) {
  result.dst_ptr = obj_ptr;
  result.whole2dst = access_path;
  // ...
  return false;
}
return __base_type->__do_dyncast(src2dst, access_path, dst_type, obj_ptr,
                                 src_type, src_ptr, result);
```

多继承节点则是一个循环：

```cpp
for (std::size_t i = __base_count; i--;) {
  ptrdiff_t offset = __base_info[i].__offset();
  bool is_virtual = __base_info[i].__is_virtual_p();
  const void *base = convert_to_base(obj_ptr, is_virtual, offset);
  __base_info[i].__base_type->__do_dyncast(src2dst, base_access, dst_type,
                                           base, src_type, src_ptr, result2);
}
```

`convert_to_base` 遇到虚基类时，不能直接用编译期偏移，要去当前子对象的 `vtable` 里读 `vbase offset`。这就是菱形继承比单继承多出来的内存访问。

![dynamic_cast 的四个步骤：回到完整对象，再沿类型图找目标](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-cast-flow-cartoon-v1.png))

记住这四步的顺序：先读对象头，再判断快路径，走不通才进类型图。参数和条件看上面的源码与汇编。

下一步看菱形继承：同样是这套流程，偏移为什么不能提前算完。

### 3.3 菱形继承的偏移在运行时才算得出来

`Diamond` 的 `vtable` 在 GCC 的 dump 里是这样分的：

```text
0     32              # Left 子对象的 vbase_offset
8     0               # Left 子对象的 offset_to_top
16    &_ZTI7Diamond   # RTTI
24    Diamond::~Diamond
32    Diamond::~Diamond
40    16              # Right 子对象的 vbase_offset
48    -16             # Right 子对象的 offset_to_top
56    &_ZTI7Diamond
...
80    -32             # Base 子对象的 vcall_offset
88    -32             # Base 子对象的 offset_to_top
96    &_ZTI7Diamond
```

三组表头对应三个子对象。`Left` 在 0，`Right` 在 16，`Base` 在 32；`Right` 的 `offset_to_top` 是 -16，`Base` 的是 -32。`vbase_offset` 告诉运行时“从这个子对象的 `vptr` 到共享基类还有多远”，这个值在编译期可能依赖具体完整对象，不能固定。`Base` 那一组表头换成 `vcall_offset`，用于虚调用时调整 `this`，和 `vbase_offset` 不是同一个槽。

所以 `dynamic_cast<Right*>(left)` 不能做一次指针加法。它要：

1. 从 `left` 的 `vptr[-2]` 回到 `Diamond` 的起点。
2. 从 `Diamond` 的类型节点遍历 `Left`、`Right` 两个基类项。
3. 找到 `Right` 子对象，返回 `Diamond + 16`。

真实输出对得上：

```text
typeid(left)=7Diamond typeid(right)=7Diamond typeid(diamond)=7Diamond
cross=0x7ffef5a54a98 expected=0x7ffef5a54a98 ok=1
most=0x7ffef5a54a88 diamond=0x7ffef5a54a88 ok=1
```

![Diamond 的三个子对象偏移：Left +0、Right +16、Base +32](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-diamond-offsets-cartoon-v1.png))

图里只画三个偏移；`vbase_offset`、`vcall_offset` 和指针调整看上面的 dump 与输出。

`dynamic_cast<void*>(left)` 返回的是 `Diamond` 起点，不是 `Left` 子对象。它只读一次 `offset_to_top`，不做目标类型搜索，所以比交叉转换便宜得多。

### 3.4 多路径不是“再试一次”，是图搜索

把菱形换成两个独立基类，交叉转换的路径更清楚：

```cpp
struct A { virtual ~A() {} };
struct B1 : A {};
struct B2 : A {};
struct C : B1, B2 {};

C obj;
B1* b1 = dynamic_cast<B1*>(&obj);       // +0
B2* b2 = dynamic_cast<B2*>(&obj);       // +16
A* a = static_cast<B1*>(&obj);          // B1 里的 A 子对象
B2* cross = dynamic_cast<B2*>(a);       // 交叉转换，+16
C* back = dynamic_cast<C*>(a);          // 回到完整对象，+0
```

真实输出：

```text
obj=0x7fff902ed1e0 B1=0x7fff902ed1e0(+0) B2=0x7fff902ed1f0(+16) A_b1=0x7fff902ed1e0 A_b2=0x7fff902ed1f0
A(b1)->B2=0x7fff902ed1f0 ok=1 A(b1)->C=0x7fff902ed1e0 ok=1
```

`A` 在 `C` 里有两份，分别位于 0 和 16。从 `B1` 的 `A` 子对象出发，`dynamic_cast<B2*>` 要跨到另一条继承链；`dynamic_cast<C*>` 要回到完整对象。这两个都不是“沿一条链往上走”，而是从当前节点回到根，再往下搜索。

如果目标改成 `A*`，编译器会直接拒绝：

```cpp
C obj;
C* whole = &obj;
A* a = dynamic_cast<A*>(whole);
```

```text
rtti_ambiguous_fail.cpp:13:12: error: ambiguous conversion from derived class 'C' to base class 'A':
    struct C -> B1 -> A
    struct C -> B2 -> A
```

不是所有错误都留到运行时。目标基类有歧义时，编译器在编译期就挡住了；运行时返回 `nullptr` 的，是那些语法合法、目标类型明确、但动态类型不匹配的转换。

### 3.5 找到节点，不等于转换成功

`__do_dyncast` 只负责把目标类型的节点找出来。找到之后，`__dynamic_cast` 还要验一遍：从目标回到源的那条路径，是不是公开的。

libstdc++ 在 `__do_dyncast` 返回后还有一段收尾：

```cpp
if (!result.dst_ptr)
  return NULL;
if (contained_public_p(result.dst2src))
  return const_cast<void *>(result.dst_ptr);
if (contained_public_p(__class_type_info::__sub_kind(
        result.whole2src & result.whole2dst)))
  return const_cast<void *>(result.dst_ptr);
if (contained_nonvirtual_p(result.whole2src))
  return NULL;
if (result.dst2src == __class_type_info::__unknown)
  result.dst2src = dst_type->__find_public_src(
      src2dst, result.dst_ptr, src_type, src_ptr);
if (contained_public_p(result.dst2src))
  return const_cast<void *>(result.dst_ptr);
return NULL;
```

这里有几个字段要分清：

- `dst_ptr`：目标类型子对象的地址，图搜索找到的候选。
- `dst2src`：从目标回到源的路径；只有公开路径才算成功。
- `whole2src`、`whole2dst`：从完整对象到源、到目标的路径；交叉转换要求两边都公开。
- `__find_public_src`：路径未知时，让目标节点反向查一次公开路径。

所以“找到目标类型的节点”只是必要条件，不是充分条件。私继承、保护继承、歧义路径都可能让 `dst_ptr` 存在，但 `dst2src` 不是公开路径，结果仍返回空。

举个标准行为的例子：`struct D : private B`，在 `D` 的成员函数里拿到 `B* b = this`，再 `dynamic_cast<D*>(b)`。类型节点能找到，`B` 到 `D` 的路径却是私有的，运行时会返回空。`dynamic_cast` 查的不只是“是不是这个类型”，还查“这条路能不能公开走”。

![dynamic_cast 的公开路径检查：找到节点还要能公开走回去](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-public-path-cartoon-v1.png))

图里把“找到节点”和“公开路径”拆成两道门；私有的那条路被锁住。具体字段和判断顺序看上面的源码。

## 四、慢在四层，不是一句“运行时检查”

### 4.1 把成本拆开量一次

写一个循环，每个转换跑 2000 万次，结果在同一台 Linux 机器、同一轮里：

```text
virtual call                       1.12 ns/op
static_cast down                   0.22 ns/op
dynamic_cast down ok               2.44 ns/op
dynamic_cast down fail             5.16 ns/op
dynamic_cast cross                16.87 ns/op
dynamic_cast<void*>                0.89 ns/op
typeid(*p)                         0.89 ns/op
```

具体数值会随机器和编译选项变化，比例更有意义。把这张表拆成四层：

- **一层，调用本身。** 需要类型图的 `dynamic_cast` 不是内联的几条指令，而是一次 `__dynamic_cast@plt` 调用；`static_cast` 只是一次偏移调整，通常直接进寄存器。
- **二层，对象头读取。** 运行时要从 `vptr[-2]` 取 `offset_to_top`，从 `vptr[-1]` 取 `type_info`，再算出完整对象地址。这是几次内存访问，但还不是大头。
- **三层，虚分派。** 慢路径要调 `whole_type->__do_dyncast`，这是一次虚函数调用；每进入一个基类节点，还可能再调一次。调用链不能内联。
- **四层，图搜索。** 多继承节点要遍历 `__base_info[]`，虚基类要读 `vbase offset`，每到一个节点还要比较 `type_info`。菱形继承的路径越多，搜索越长。

`dynamic_cast down ok` 只走到二层加一次快路径，所以是 2.44 ns；`down fail` 要走慢路径，进 `__do_dyncast` 才发现没有目标，涨到 5.16 ns；`cross` 要在两条继承链之间找，涨到 16.87 ns。`dynamic_cast<void*>` 和 `typeid(*p)` 只读对象头，不调 `__dynamic_cast`，落在 0.89 ns。

![dynamic_cast 的成本对比：短路径快，绕路慢](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-cost-cartoon-v1.png))

短路径像直走，交叉转换像绕迷宫。具体数字看上面的基准表。

真正拉开差距的是“有没有调用”和“要不要搜索”，不是某一条比较指令。

还有一层不容易从数字里直接看出来：图搜索是“散着走”的。`vtable`、`type_info` 节点、基类数组分散在只读数据里，每跳一次都可能换一条 cache line；`__do_dyncast` 还是间接调用，编译器没法把它内联进调用点。节点越多、路径越绕，指令缓存和分支预测越难帮上忙。交叉转换比单继承下行慢，不只是因为多走了几个节点，还因为多做了几次“取地址、跳过去、再取地址”的指针追逐。

`dynamic_cast<void*>` 和 `typeid(*p)` 只碰对象头，命中一次 cache line 就结束；`down ok` 走一次快路径；`cross` 要在两条继承链之间来回找。把这三类放在一起看，才知道“慢”不是一个固定倍数，而是随类型图形状变化的。

不同运行时的快路径也不完全一样。libc++abi 把入口拆成 `dyn_cast_to_derived`、`dyn_cast_try_downcast`、`dyn_cast_slow` 几个分支，源码注释里直接把 downcast 叫 hot path；libstdc++ 先看 `src2dst` 和 `whole_object` 是否对上，再决定要不要进 `__do_dyncast`。语义一样，成本结构略有差异。所以 benchmark 要在自己的 libstdc++/libc++ 组合上跑，别拿一篇博客的数字当协议。

### 4.2 `type_info` 的比较也不是免费的

慢路径里每到一个节点，都要判断 `*this == *dst_type`。`type_info::operator==` 在 libstdc++ 里先比名字指针，再决定要不要走字符串比较：

```cpp
if (__name == __arg.__name)
  return true;
#if !__GXX_TYPEINFO_EQUALITY_INLINE
return __equal(__arg);          // __equal 内部同样会落到 strcmp
#elif !__GXX_MERGED_TYPEINFO_NAMES
return __name[0] != '*' && __builtin_strcmp(__name, __arg.name()) == 0;
#else
return false;
#endif
```

编译出来的 `exact` 函数也能看到这条路径：

```text
mov    0x8(%rax),%rdi          # type_info::__name
lea    typeinfo name for Left,%rax
cmp    %rax,%rdi
je     true
cmpb   $0x2a,(%rdi)            # 名字以 '*' 开头？
jne    slow
...
call   strcmp@plt
```

注意，`typeid(*p)` 本身只是取指针；写成 `typeid(*p) == typeid(T)` 时，才会走到上面的比较逻辑。同一份二进制里，符号合并后通常先命中指针比较；跨共享库、隐藏可见性、或者链接器没有合并名字时，才会落到 `strcmp`。这也是为什么“`dynamic_cast` 就是比一下类名”这句话只对了一半：它可能比名字，但名字比较只是图搜索里的一小步。

### 4.3 不是所有 `dynamic_cast` 都慢

把汇编摊开，会发现有两类转换根本没有对 `__dynamic_cast` 的调用。

`dynamic_cast<void*>`：

```text
most(Left*):
  mov    (%rdi),%rcx
  add    -0x10(%rcx),%rax       # vptr[-2] = offset_to_top
  ret
```

`typeid(*p)`：

```text
dyn_type(Base*):
  mov    (%rdi),%rax
  mov    -0x8(%rax),%rax        # vptr[-1] = type_info
  ret
```

一个读 `vptr[-2]`，一个读 `vptr[-1]`，都是常数时间。向上转型到公开基类通常只做偏移调整；遇到虚基类会多读一次 `vbase offset`，但同样不走 `__dynamic_cast` 的图搜索。

所以“`dynamic_cast` 慢”要加限定：向下转型、交叉转型、跨虚继承的搜索才慢；`void*` 转型和已知基类的向上转型，成本接近几次内存读取。

### 4.4 构造和析构期间，动态类型是“当前这一层”

再看一段构造/析构探针：

```text
B::B: typeid=1B castD=(nil)
D::D: typeid=1D castD=0x7fffdc71cf18
main: typeid=1D
D::~D: typeid=1D castD=0x7fffdc71cf18
B::~B: typeid=1B castD=(nil)
```

`B::B` 执行时，`vptr` 还指向 `B`，`typeid(*this)` 是 `B`，`dynamic_cast<D*>(this)` 返回空。等 `D::D` 开始执行，`vptr` 换成 `D`，转换才成功。析构反过来：`D::~D` 里还是 `D`，进 `B::~B` 之后又变回 `B`。

这不是实现怪癖，标准就是这么规定的：构造和析构期间，动态类型按当前正在执行的构造函数/析构函数算。依赖“对象还没构造完就能转成派生类”的代码，在基类构造里会拿到空指针。

libstdc++ 在进入图搜索前还有一道保护。`__dynamic_cast` 根据 `src_ptr` 算出 `whole_ptr` 后，会再读一次完整对象的 `vptr`：

```cpp
const void *whole_vtable = *static_cast<const void *const *>(whole_ptr);
const vtable_prefix *whole_prefix =
    adjust_pointer<vtable_prefix>(whole_vtable,
                                  -offsetof(vtable_prefix, origin));
if (whole_prefix->whole_type != whole_type)
  return NULL;
```

如果 `whole_ptr` 的 `vtable` 里的 `type_info` 和 `src_ptr` 的 `whole_type` 对不上，说明当前正在构造一个 primary base，`src` 只是一个独立子对象。这时直接返回空，不再进 `__do_dyncast`。所以基类构造里的那次转换，连类型图都没走到。

![构造析构的 vptr 切换与 RTTI 关闭边界](https://aqjszz.com/img/cpp/aqjsp/Cpp/image/rtti-boundary-cartoon-v1.png))

构造析构时 vptr 会换，关掉 RTTI 后类型图也不能用。具体报错看上面的文本。

下面把 RTTI 关掉，看看还剩什么。

### 4.5 关掉 RTTI，虚调用还在

`-fno-rtti` 之后，需要类型图的向下转型直接编译失败：

```text
rtti_no_rtti.cpp:11:12: error: use of dynamic_cast requires -frtti
```

但 `dynamic_cast` 没有全部消失。`dynamic_cast<void*>` 和明确的向上转型仍然可以编译运行：

```text
void=0x7ffcaa230280 up=0x7ffcaa230280 obj=0x7ffcaa230280 same=1
```

`typeid` 则是另一种情况，连 `typeid(int)` 都会失败：

```text
rtti_typeid_nortti.cpp:5:37: error: use of typeid requires -frtti
```

所以关掉 RTTI 之后，虚调用、异常处理、`dynamic_cast<void*>` 和明确的向上转型都还在；消失的是需要类型图的向下转型、交叉转型，以及全部 `typeid`。异常处理不靠你手写的 `typeid` / `dynamic_cast`；抛出和捕获时，编译器会为需要的类型生成异常匹配信息。这也是嵌入式和一些性能敏感项目敢关 RTTI 的原因：它们不需要开放的类型图，只需要虚函数分派。代价是跨模块的类型识别要自己做标签，不能再依赖标准 RTTI。

## 五、工程上怎么选

### 5.1 先问类型关系能不能在编译期收敛

把选择压成一张表：

- 编译期已知是哪个派生类，且能确认对象真实类型：`static_cast`，成本较低，但没有运行时保护。
- 运行时可能失败，失败可接受：`dynamic_cast<T*>`，返回 `nullptr`。
- 失败必须走异常路径：`dynamic_cast<T&>`，抛 `std::bad_cast`。
- 只要完整对象地址：`dynamic_cast<void*>`，读一次 `offset_to_top`。
- 只要精确类型，不关心继承关系：`typeid`，但它回答的是“是不是这个类型”，不是“是不是这个类型的派生类”。
- 类型集合是封闭的，且调用在热路径：`std::variant` + `std::visit`、访问者、或者自己维护的类型标签，通常比反复 `dynamic_cast` 更稳。

`dynamic_cast` 的优势不是快，是正确：它把“这个指针到底能不能转”交给运行时类型图。把它从热路径拿掉，不是因为它错，而是因为它把一次编译期能解决的问题拖到了运行时。

### 5.2 热路径上，先量再换

如果 profile 显示 `dynamic_cast` 占比高，先看三件事：

- 能不能把转换提到循环外，只做一次，后面用转换后的指针。
- 能不能把开放继承改成封闭集合，用 `variant` 或标签分派。
- 能不能在构造时缓存类型信息，而不是每次调用都重新查图。

不要一上来就把 `dynamic_cast` 全换成 `static_cast`。前者失败返回空，后者失败是未定义行为；把安全检查删掉，只是把成本从运行时挪到了故障发生的时候。

### 5.3 跨模块的边界

RTTI 符号在 Itanium ABI 里是弱符号，动态链接器会尽量合并。但共享库的可见性设置、链接顺序、`-fvisibility=hidden` 都可能让同一类型在不同模块里有不同的 `type_info` 实例。在默认的 libstdc++ 配置下，`type_info::operator==` 会退到名字比较，`dynamic_cast` 仍然能工作，但 `typeid` 的指针身份不能当作跨模块协议。

所以跨 DSO 传对象时，不要用 `&typeid(x)` 做键，也不要把 `type_info::name()` 当稳定标识。要么在接口层定义自己的类型标签，要么让类型信息在同一个链接域里合并。

### 5.4 面试官末尾问的那句

面试官关掉共享屏幕前问：“那你在线上会用 `dynamic_cast` 吗？”

他说会，但会先问三个问题：这个转换在不在热路径；类型集合是不是封闭的；失败时调用方能不能处理空指针。三个问题有一个答不上来，就先不改，先把类型关系画清楚。

面试官点了点头，会议结束。他关掉窗口，把那张 RTTI 图存了下来。下次再被问到“为什么慢”，至少能从 `vptr[-2]` 开始讲，而不是停在“运行时检查”四个字。

## 六、代码附录

下面的程序都在 Linux x86_64 上编译或运行过：Ubuntu clang 21.1.8、g++ 15.2.0。地址每次不同，大小和偏移稳定；编译失败的用例单独标注。命令里的 `-O0` 用于看布局，`-O2` 用于看成本。

### 6.1 `rtti_layout.cpp`

```cpp
#include <cstdio>
#include <typeinfo>

struct Base {
    virtual ~Base() {}
    int b = 1;
};

struct Derived : Base {
    int d = 2;
};

struct Left : virtual Base {
    int l = 3;
};

struct Right : virtual Base {
    int r = 4;
};

struct Diamond : Left, Right {
    int x = 5;
};

int main() {
    std::printf("sizeof(Base)=%zu sizeof(Derived)=%zu sizeof(Left)=%zu "
                "sizeof(Right)=%zu sizeof(Diamond)=%zu\n",
                sizeof(Base), sizeof(Derived), sizeof(Left), sizeof(Right),
                sizeof(Diamond));

    Derived der;
    Base* base = &der;
    void* vptr = *(void**)&der;
    void* ti = ((void**)vptr)[-1];

    std::printf("base=%p derived=%p same_addr=%d\n", (void*)base, (void*)&der,
                (void*)base == (void*)&der);
    std::printf("vptr=%p vptr[-1]=%p &typeid=%p name=%s\n", vptr, ti,
                (void*)&typeid(der), typeid(der).name());

    Base* down = dynamic_cast<Derived*>(base);
    std::printf("downcast=%p ok=%d\n", (void*)down, down == &der);

    Diamond dia;
    Left* left = &dia;
    Right* right = &dia;
    Base* vbase = &dia;

    std::printf("diamond=%p left=%p(+%td) right=%p(+%td) base=%p(+%td)\n",
                (void*)&dia, (void*)left, (char*)left - (char*)&dia,
                (void*)right, (char*)right - (char*)&dia, (void*)vbase,
                (char*)vbase - (char*)&dia);

    std::printf("typeid(left)=%s typeid(right)=%s typeid(diamond)=%s\n",
                typeid(*left).name(), typeid(*right).name(),
                typeid(dia).name());

    Right* cross = dynamic_cast<Right*>(left);
    std::printf("cross=%p expected=%p ok=%d\n", (void*)cross, (void*)right,
                cross == right);

    void* most = dynamic_cast<void*>(left);
    std::printf("most=%p diamond=%p ok=%d\n", most, (void*)&dia, most == &dia);

    Base* up = dynamic_cast<Base*>(right);
    Diamond* back = dynamic_cast<Diamond*>(vbase);

    std::printf("up=%p ok=%d diamond_back=%p ok=%d\n", (void*)up, up == vbase,
                (void*)back, back == &dia);
}
```

### 6.2 `rtti_fail.cpp`

```cpp
#include <cstdio>
#include <typeinfo>

struct B {
    virtual ~B() {}
};

struct D1 : B {
    void one() {}
};

struct D2 : B {
    void two() {}
};

int main() {
    B* b = new D1;

    D2* d2 = dynamic_cast<D2*>(b);
    std::printf("pointer cast: d2=%p\n", (void*)d2);

    try {
        D2& ref = dynamic_cast<D2&>(*b);
        (void)ref;
    } catch (const std::bad_cast& e) {
        std::printf("reference cast: %s\n", e.what());
    }

    std::printf("typeid(b)=%s typeid(*b)=%s\n", typeid(b).name(),
                typeid(*b).name());

    B* null = nullptr;
    try {
        std::printf("typeid(*null)=%s\n", typeid(*null).name());
    } catch (const std::bad_typeid& e) {
        std::printf("null typeid: %s\n", e.what());
    }
}
```

### 6.3 `rtti_ambiguous.cpp`

```cpp
#include <cstdio>
#include <typeinfo>

struct A {
    virtual ~A() {}
    int a = 1;
};

struct B1 : A {
    int b1 = 2;
};

struct B2 : A {
    int b2 = 3;
};

struct C : B1, B2 {
    int c = 4;
};

int main() {
    C obj;
    C* whole = &obj;
    B1* b1 = dynamic_cast<B1*>(whole);
    B2* b2 = dynamic_cast<B2*>(whole);
    A* a_of_b1 = static_cast<B1*>(&obj);
    B2* cross = dynamic_cast<B2*>(a_of_b1);
    C* back = dynamic_cast<C*>(a_of_b1);

    std::printf("obj=%p B1=%p(+%td) B2=%p(+%td) A_b1=%p A_b2=%p\n", (void*)&obj,
                (void*)b1, (char*)b1 - (char*)&obj, (void*)b2,
                (char*)b2 - (char*)&obj, (void*)a_of_b1,
                (void*)(A*)(B2*)&obj);
    std::printf("C->B1=%p C->B2=%p\n", (void*)b1, (void*)b2);
    std::printf("A(b1)->B2=%p ok=%d A(b1)->C=%p ok=%d\n", (void*)cross,
                cross == b2, (void*)back, back == whole);
}
```

把 `A* a = dynamic_cast<A*>(whole);` 加回去，会得到正文里的歧义编译错误。

### 6.4 `rtti_ambiguous_fail.cpp`

```cpp
struct A {
    virtual ~A() {}
};

struct B1 : A {};
struct B2 : A {};

struct C : B1, B2 {};

int main() {
    C obj;
    C* p = &obj;
    A* a = dynamic_cast<A*>(p);
    (void)a;
}
```

### 6.5 `rtti_ctor.cpp`

```cpp
#include <cstdio>
#include <typeinfo>

struct D;

struct B {
    B();
    virtual ~B();
    void probe(const char* where);
};

struct D : B {
    D();
    ~D();
};

void B::probe(const char* where) {
    std::printf("%s: typeid=%s castD=%p\n", where, typeid(*this).name(),
                (void*)dynamic_cast<D*>(this));
}

B::B() { probe("B::B"); }
B::~B() { probe("B::~B"); }
D::D() { probe("D::D"); }
D::~D() { probe("D::~D"); }

int main() {
    D d;
    std::printf("main: typeid=%s\n", typeid(d).name());
}
```

### 6.6 `rtti_bench.cpp`

```cpp
#include <chrono>
#include <cstdio>
#include <typeinfo>

struct Base {
    virtual ~Base() {}
    virtual int f() { return b; }
    int b = 1;
};

struct Derived : Base {
    int d = 2;
};

struct Left : virtual Base {
    int l = 3;
};

struct Right : virtual Base {
    int r = 4;
};

struct Diamond : Left, Right {
    int x = 5;
};

Base* g_derived = nullptr;
Base* g_plain = nullptr;
Left* g_left = nullptr;

template <typename T>
inline void keep(T* p) {
    asm volatile("" : : "r"(p) : "memory");
}

__attribute__((noinline)) Derived* cast_static(Base* p) {
    return static_cast<Derived*>(p);
}

__attribute__((noinline)) Derived* cast_dynamic(Base* p) {
    return dynamic_cast<Derived*>(p);
}

__attribute__((noinline)) Right* cast_cross(Left* p) {
    return dynamic_cast<Right*>(p);
}

__attribute__((noinline)) void* cast_void(Left* p) {
    return dynamic_cast<void*>(p);
}

__attribute__((noinline)) const std::type_info& get_type(Base* p) {
    return typeid(*p);
}

__attribute__((noinline)) int call_virtual(Base* p) {
    return p->f();
}

template <typename F>
void run(const char* name, long n, F f) {
    auto t0 = std::chrono::steady_clock::now();
    for (long i = 0; i < n; ++i) {
        f();
    }
    auto t1 = std::chrono::steady_clock::now();
    double ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / n;
    std::printf("%-30s %8.2f ns/op\n", name, ns);
}

int main() {
    Derived* d = new Derived;
    Base* plain = new Base;
    Diamond* dia = new Diamond;
    g_derived = d;
    g_plain = plain;
    g_left = dia;

    const long N = 20000000;

    run("virtual call", N, [] { keep((void*)(long)call_virtual(g_derived)); });
    run("static_cast down", N, [] { keep(cast_static(g_derived)); });
    run("dynamic_cast down ok", N, [] { keep(cast_dynamic(g_derived)); });
    run("dynamic_cast down fail", N, [] { keep(cast_dynamic(g_plain)); });
    run("dynamic_cast cross", N, [] { keep(cast_cross(g_left)); });
    run("dynamic_cast<void*>", N, [] { keep(cast_void(g_left)); });
    run("typeid(*p)", N, [] { keep((void*)&get_type(g_derived)); });
}
```

### 6.7 `rtti_void.cpp`

```cpp
#include <cstdio>
#include <typeinfo>

struct Base {
    virtual ~Base() {}
    int b = 1;
};

struct Left : virtual Base {
    int l = 2;
};

__attribute__((noinline)) void* most(Left* p) {
    return dynamic_cast<void*>(p);
}

__attribute__((noinline)) const std::type_info& dyn_type(Base* p) {
    return typeid(*p);
}

__attribute__((noinline)) bool exact(Base* p) {
    return typeid(*p) == typeid(Left);
}

int main() {
    Left obj;
    std::printf("most=%p obj=%p\n", most(&obj), (void*)&obj);
    std::printf("type=%s exact=%d\n", dyn_type(&obj).name(), exact(&obj));
}
```

### 6.8 `rtti_no_rtti.cpp`

```cpp
struct B {
    virtual ~B() {}
};

struct D : B {
    void hello() {}
};

int main() {
    B* b = new B;
    D* d = dynamic_cast<D*>(b);
    (void)d;
}
```

### 6.9 `rtti_no_rtti_ok.cpp`

```cpp
#include <cstdio>

struct B {
    virtual ~B() {}
};

struct D : B {};

int main() {
    D d;
    D* p = &d;
    void* v = dynamic_cast<void*>(p);
    B* up = dynamic_cast<B*>(p);
    std::printf("void=%p up=%p obj=%p same=%d\n", v, (void*)up, (void*)&d,
                v == (void*)&d);
}
```

### 6.10 `rtti_typeid_nortti.cpp`

```cpp
#include <cstdio>
#include <typeinfo>

int main() {
    std::printf("typeid(int)=%s\n", typeid(int).name());
}
```

### 6.11 跑完看什么

```bash
clang++ -std=c++17 -O0 -g rtti_layout.cpp -o rtti_layout && ./rtti_layout
clang++ -std=c++17 -O0 -g rtti_fail.cpp -o rtti_fail && ./rtti_fail
clang++ -std=c++17 -O0 -g rtti_ambiguous.cpp -o rtti_ambiguous && ./rtti_ambiguous
clang++ -std=c++17 -O0 -g rtti_ctor.cpp -o rtti_ctor && ./rtti_ctor
clang++ -std=c++17 -O2 rtti_bench.cpp -o rtti_bench && ./rtti_bench
clang++ -std=c++17 -O2 -g rtti_void.cpp -o rtti_void && objdump -d --demangle rtti_void | sed -n '/<most/,/^$/p'
## 下面两行预期编译失败，用来确认边界
clang++ -std=c++17 -fno-rtti rtti_no_rtti.cpp -o /dev/null
clang++ -std=c++17 -fno-rtti rtti_typeid_nortti.cpp -o /dev/null
clang++ -std=c++17 -fno-rtti rtti_no_rtti_ok.cpp -o rtti_no_rtti_ok && ./rtti_no_rtti_ok

clang++ -std=c++17 -Xclang -fdump-vtable-layouts -c rtti_layout.cpp > vtable-layout.txt
g++ -std=c++17 -c rtti_layout.cpp -fdump-lang-class
nm -S -C rtti_layout | grep 'typeinfo for'
readelf -Ws rtti_layout | c++filt | grep 'typeinfo for'
objdump -d --demangle rtti_layout | grep -B6 -A2 __dynamic_cast
```

看五件事：

- `vptr[-1]` 是否等于 `&typeid(obj)`，名字编码是否和类型对得上。
- `Diamond` 的 `left/right/base` 偏移是不是 0/16/32，`dynamic_cast<void*>` 是否回到起点。
- `rtti_ctor` 的五条输出里，`typeid` 和 `castD` 是否跟着 `vptr` 切换。
- 基准测试里，`static_cast`、`dynamic_cast<void*>`、`typeid` 是否明显低于交叉转换；具体数值不重要，比例才重要。
- `nm` 里的 `typeinfo for` 大小是否和三种节点对上，`objdump` 里的 `__dynamic_cast` 调用是否只有需要类型图的那几处。

(完)
