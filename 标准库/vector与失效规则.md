# vector 与失效规则

vector 就是三只指针。扩容倍数、reserve、以及每次操作废掉哪一类句柄——这三件事决定了 90% 的 vector 事故。

---

## 第一部分 · 三只指针与扩容

循环里 `push_back`，手里还握着上一轮的迭代器或指向元素的指针：

![vector 扩容后旧缓冲释放，iterator 悬空](../image/vector-iter-invalid.svg)

```cpp
#include <vector>

int main() {
    std::vector<int> v{1, 2, 3};
    auto it = v.begin();                // 指向 1
    int* p = &v[0];
    for (int i = 0; i < 100; ++i) {
        v.push_back(i);                 // 某一次扩容：旧缓冲释放
    }
    // *it、*p 已经悬空；再读是 UAF，未定义行为
}
```

`vector` 是一块连续缓冲。满了就申请更大的、搬元素、释放旧的。搬完之后，指向旧缓冲的迭代器、指针、引用全部失效。不是「过期还能碰一下」，是对象已经析构、字节已经还给堆。内存篇的 UAF，容器版。Python 的 `list.append` 也可能搬底层数组，但名字绑的是 list 对象，元素是堆上的对象引用，你手里的元素引用不跟着数组走——你不会因为 append 把已经取出的元素弄悬。Go 的 `append` 可能换底层数组，旧 slice 头仍指着旧数组（或共享、或已不再被任何人用）。C++ 把「连续 + 扩容」的失效写进容器合同，不遵守就是 UB。

本篇从这条事故往下：三指针布局、扩容倍数、`reserve` 为什么是合同、失效规则全表、以及 `deque` / `list` / `map` / `unordered_map` 各自拿什么换什么。入门篇只演示过 `vector` 拷贝是深拷；这里把容器当内存模型讲。

---

### 一、vector 就是三只指针

#### 1、对象在栈上，元素在堆上

`std::vector<T>` 自己通常三个指针（或指针 + 两个 size）：`begin_`、`end_`、`cap_`。64 位上 `sizeof(vector<int>)` 常见 24。元素不在这 24 字节里。

```cpp
#include <iostream>
#include <vector>

int main() {
    std::vector<int> v;
    std::cout << sizeof(v) << "\n";     // 与 v.size() 无关，常见 24
    v.resize(1000);
    std::cout << sizeof(v) << "\n";     // 还是 24；1000 个 int 在堆上
}
```

`size()` 是 `end_ - begin_`。`capacity()` 是 `cap_ - begin_`。`empty()` 是 `begin_ == end_`，不是看 capacity。`data()` 返回 `begin_`，C API 要连续缓冲时用它，空 vector 的 `data()` 是否为 nullptr 实现可不同，C++17 保证空时也可以给一个非空但别解引用的指针——可移植代码空 vector 不要解引用 `data()`。

`v[i]` 是 `*(begin_ + i)`，不检查边界。`at(i)` 越界抛 `std::out_of_range`。热路径用 `[]`，边界来自外部输入用 `at` 或自己查 `size`。Python 的 `lst[i]` 越界抛 `IndexError`；Go 的 `s[i]` 越界 panic。C++ 的 `[]` 越界是 UB，不是抛。

下标类型是 `size_type`（无符号）。`for (int i = v.size() - 1; i >= 0; --i)` 在空 vector 上 `size() - 1` 下溢成巨大的正数。反向遍历用 `size_t` 小心，或用反向迭代器。

#### 2、连续：下标 O(1)，搬迁是税

元素按 `T` 的数组排，中间没有 per-element 堆头。遍历是顺序访存，cache 友好。`push_back` 均摊 O(1)，单次可能 O(n)（搬所有元素）。`insert` 在中间是 O(n)：后面的元素要挪。`erase` 同理。

`T` 必须能搬到新缓冲。C++17 下 `vector` 扩容优先走移动，移动抛则还可能走拷贝（具体看 traits）。移动最好 `noexcept`：否则 `vector` 不敢用移动来提供异常安全，只能拷。对象模型篇写过这条，容器是它的主战场。

```cpp
struct Heavy {
    std::string s;
    Heavy() = default;
    Heavy(const Heavy&) = default;
    Heavy(Heavy&& o) noexcept : s(std::move(o.s)) {}
    Heavy& operator=(const Heavy&) = default;
    Heavy& operator=(Heavy&& o) noexcept {
        s = std::move(o.s);
        return *this;
    }
};

std::vector<Heavy> v;
v.reserve(100);                         // 先订容量，后面 push 不搬
```

没有 `noexcept` 移动的类型，扩容可能拷 N 份。大 `string` / 又写了析构忘了移动的类，热路径上会看见分配器在跳。

#### 3、小对象、bool 特化、vector<T*>

`vector<char>`、`vector<int>` 紧凑。`vector<std::string>` 每个 string 自己可能再堆上一块（SSO 短字符串除外）。`vector<vector<int>>` 是「指针数组 + 多块缓冲」，不是二维连续。要一块矩阵，用单 `vector` + 自己算下标，或专门的矩阵类型。

`vector<bool>` 不是 `vector`。它是位压缩代理，`operator[]` 返回的不是 `bool&`，取地址、交给 `auto&` 都会疼。需要真正的 `bool` 序列用 `vector<char>` 或 `deque<bool>`。这是历史包袱，不是特性。

`vector<T*>` 拥有的是指针值，不拥有 `T`。内存篇说过假 RAII。拥有堆上多态对象：`vector<unique_ptr<T>>`。只观察：指针可以，寿命合同写清。

---

### 二、扩容：倍数、reserve、shrink

#### 1、几何增长

缓冲满时，新容量通常是旧的 2 倍（libstdc++ 常见 2，MSVC 曾 1.5）。几何增长让 `push_back` 均摊 O(1)：N 次 push 的搬迁总量是 O(N)，不是 O(N²)。算术增长（每次 +10）会把均摊打成 O(N)。

```cpp
std::vector<int> v;
std::size_t last = 0;
for (int i = 0; i < 100; ++i) {
    v.push_back(i);
    if (v.capacity() != last) {
        std::cout << "size=" << v.size()
                  << " cap=" << v.capacity() << "\n";
        last = v.capacity();
    }
}
```

自己跑一遍看你的标准库。不要依赖具体倍数写逻辑；依赖「均摊 O(1)」和「满了会搬」。

`push_back` 的强异常保证：`T` 的拷贝 / 移动若抛，`vector` 应回到调用前的状态（容量可能变，这点历史上有过争论，元素序列应不变）。`emplace_back` 直接在尾部构造，参数转发进去，少一次临时量。能 `emplace` 就 `emplace`，尤其元素构造很贵时。

`insert` 在中间：先保证容量（可能扩），再把尾部挪开，再构造新元素。失败路径要能把挪开的挪回来。所以 `T` 的移动 / 拷贝抛异常时，中间插入的安全档比 `push_back` 更脆，有的操作只给基本保证。

#### 2、reserve 是合同，不是提示

`reserve(n)` 保证 `capacity() >= n`。之后只要 `size()` 不超过这个容量，`push_back` / `emplace_back` **不得使迭代器、指针、引用失效**。循环前能估到上限，先 `reserve`。这是消灭开头那类 bug 的正招，也是性能正招：少次分配、少次搬迁。

```cpp
std::vector<int> v;
v.reserve(100);
auto it = v.begin();                    // 空 vector 的 begin 仍有效（可等于 end）
for (int i = 0; i < 100; ++i) {
    v.push_back(i);                     // 不扩容，已有元素的指针不失效
}
// 注意：push_back 仍会使 end() 之前那个「尾后」迭代器失效——尾后每次 size 变都要重取
```

`resize(n)` 改的是 size：变大则在尾部值初始化（或填副本），变小则析构多余元素，**容量不一定缩小**。`resize` 变大超过 capacity 会扩容，已有元素可能搬。`resize` 变小不搬，只析构尾巴，前面的指针仍有效。

`clear()` 析构全部元素，size 变 0，容量通常保留。随后 `push_back` 不一定分配。要还给堆：`shrink_to_fit()`，这是**请求**，不保证。或 `vector<T>().swap(v)` / C++11 起 `v = vector<T>{}` 视实现可能释放。真正要释放，swap 空 vector 是老写法，仍然有效。

```cpp
v.clear();                              // 容量还在
v.shrink_to_fit();                      // 请求释放；可能仍留着
std::vector<int>().swap(v);             // 常见实现下容量变 0
```

#### 3、不要在循环里反复扩、也不要过度 reserve

每次 `push_back` 前 `reserve(v.size()+1)` 等于把几何增长打成每次分配，O(N²)。估不准宁可让它自己翻倍。估得过大，内存峰值难看，但正确性还在。服务器上「每个请求 reserve 一百万」会把 RSS 打满——`reserve` 是合同也是账单。

`capacity()` 没有标准化的缩小路径，除了 `shrink_to_fit` 和换一个新 vector。不要自己 `new` 一块当 vector 用还手写扩容——`vector` 就是这件事的标准答案。

已知长度：`vector<T> v(n)` 构造 n 个值初始化的 T；`vector<T> v(n, x)` n 份 x 的拷贝；`v.assign(n, x)` 同类。随后用下标填，不要 `push_back` n 次还忘了 reserve——直接定 size 更干净，前提是 T 能值初始化且你马上会覆盖。

`emplace` vs `push`：`push_back(T{})` 先造临时再移进；`emplace_back()` 在尾部直接构造。对不可拷、临时量贵的类型差得明显。`insert(it, args...)` 有拷贝版本和 `emplace` 版本。`vector<unique_ptr<T>>` 只能 `push_back(std::move(p))` 或 `emplace_back(...)`，不能拷一份 `unique_ptr` 进去。

`data()`、`&v[0]`、空容器：C++11 起 `data()` 空时可以是 nullptr 也可以是非空不可解引用指针。`&v[0]` 在空 vector 上是 UB（`v[0]` 越界）。写 C API 时：

```cpp
void c_api(int* p, std::size_t n);

c_api(v.data(), v.size());              // n==0 时 p 可能空，C API 必须接受
if (!v.empty()) c_api(&v[0], v.size()); // 另一种写法，空则根本不调
```

`swap` 是 O(1)：三个指针对调，迭代器、指针、引用仍指向原来的元素，只是这些元素现在属于另一个 vector。这和扩容相反。`v.swap(u)` 之后，原先指向 `v[0]` 的指针现在指向「在 `u` 里的那个元素」，地址没变。失效规则表经常漏 `swap`：它不失效指向元素的句柄，但「属于哪个容器」换了。

`assign`、`operator=` 从别的 vector / 初始化列表：视容量可能重分配，按插入同类处理，假设可能全废。自赋值 `v = v` 必须安全，标准库会做对。

---

### 三、失效规则：哪一次操作废掉哪一类句柄

#### 1、vector / string / deque 的连续（或半连续）

指向元素的迭代器、指针、引用，在「这个元素被挪走或析构」时失效。`vector`：

- `push_back` / `emplace_back` / `insert` / `resize` 变大：若引起扩容，**全部**失效；若未扩容，指向插入点之前的仍有效，插入点及之后的失效（被挪了），尾后失效。
- `erase`：被删的、以及其后的全部失效；之前的仍有效。返回值是指向被删者之后那个元素的新迭代器，必须用返回值，不要 `++` 已失效的。
- `clear` / 析构：全部失效。
- `reserve` 引起扩容：全部失效。`reserve` 不扩（已有足够容量）：不失效。
- `shrink_to_fit` 可能重分配：按扩容同样处理，假设会失效。

```cpp
std::vector<int> v{0, 1, 2, 3, 4};
for (auto it = v.begin(); it != v.end(); ) {
    if (*it % 2 == 0) it = v.erase(it); // 必须接返回值
    else ++it;
}
```

`erase` 返回下一个。`it = v.erase(it)` 是唯一合法写法。`v.erase(it++)` 在 vector 上是 UB：`it++` 的旧值已经失效，后置自增还要用旧迭代器。list 上后置自增碰巧能用，因为只失效被删那个——不要靠这个，一律接返回值。

循环里对当前 `vector` `push_back`：即使 `reserve` 过，**范围 for** 用的是 `begin`/`end` 的副本，`end` 在 size 变时逻辑上过期。范围 for 扩容器是未定义（至少是错误）。要边遍历边 push，用下标：

```cpp
for (std::size_t i = 0; i < v.size(); ++i) {
    if (need_more(v[i])) v.push_back(derive(v[i]));
}
```

下标在未扩容时稳；扩容后元素搬了，下标仍是下标，只要你没握指针。`reserve` 足够则连搬都没有。这是循环里增长的标准写法。

`insert(it, first, last)` 从另一段输入插进来：若输入迭代器指向**同一个 vector** 的元素，而插入引起扩容或元素挪动，源迭代器失效，标准把这类「插入范围来自自身」定得很窄，可移植代码不要 `v.insert(v.end(), v.begin(), v.end())` 指望翻倍——未指定或 UB。要拼接自己，先拷到临时再插，或 `v.insert(v.end(), tmp.begin(), tmp.end())`。

`erase(first, last)` 删区间，返回 `last` 之后那个元素的迭代器。区间里每个元素析构，其后的元素前移。指向其后的句柄失效，指向其前的（未引起别的重分配，erase 不缩容）仍有效。

`pop_back()` 析构最后一个，不重分配，不失效其它元素的指针。`pop_front` 不是 vector 的成员——头删 O(n)，要用自己 `erase(begin())` 或换 deque。误把 vector 当队列从头删，是 O(n²) 的经典写法。

---

#### 2、deque：两端，块状

`deque` 分块，块指针表再指到固定大小的块。头尾 `push`/`pop` 均摊 O(1)，不搬所有元素。下标仍 O(1)（算块 + 块内偏移），常数比 vector 大。中间 `insert`/`erase` 仍 O(n)。

失效：

- 两端 `push`/`pop`：指向**其他元素**的引用 / 指针仍有效；迭代器是否失效，`push` 两端会使**迭代器**失效（引用常仍有效——这是 deque 的细规则，写代码时迭代器当会失效处理更安全，或查你用的标准：C++11 起 `push_front`/`push_back` 使所有迭代器失效，引用和指针仍有效）。
- 中间 `insert`/`erase`：全部失效。

deque 适合「两端进出、偶尔下标」。不要当 vector 用——局部性差一截。也不要当 list 用——中间删仍贵。

#### 3、list / forward_list：只失效被删的

`list` 双向链表，节点各自堆分配。`insert` / `erase` 不搬其他元素：只有被擦除的迭代器失效，其他一律有效。`splice` 整段 O(1) 挪到另一个 list（同分配器）。没有随机下标，`size` 在 C++11 起 O(1)。

```cpp
std::list<int> ls{1, 2, 3, 4};
for (auto it = ls.begin(); it != ls.end(); ) {
    if (*it == 2) it = ls.erase(it);
    else ++it;
}
```

节点分配器开销、指针追逐对 cache 不友好。除非你真的需要稳定迭代器、O(1) splice，否则不要用 list。算法题里「链表」是节点题，不是 `std::list` 题；工程里 `list` 出现的频率应当很低。

`forward_list` 单向，没有 `size()`，`before_begin()`，更省一个指针。更窄的场景。

#### 4、关联容器：键序或哈希

`map` / `set`：结点树（通常红黑树）。迭代器只在该结点被 erase 时失效。`insert` 不使已有迭代器失效。`erase(it)` 返回下一个（C++11），同样接返回值。下标 `map[k]`：**不存在则插入**默认值，这是读路径上的坑。只查用 `find` / `count` / C++20 `contains`，C++17 用 `find != end`。

```cpp
std::map<std::string, int> m;
m["a"] = 1;
auto it = m.find("b");
if (it != m.end()) use(it->second);
// int x = m["b"];                      // 插入 b -> 0，不是只读
```

`unordered_map` / `unordered_set`：哈希桶。`insert` 可能 rehash，rehash 使**所有迭代器失效**，引用 / 指针到元素在标准里仍有效（结点没搬，搬的是桶里的指针）。`erase` 只失效被删的迭代器。`reserve(n)` / `rehash` 控制桶数，避免查找路径上 rehash。负载因子默认 max_load_factor 1.0。

哈希表对 `Key` 要 `hash` 和 `==`。自定义类型必须两个都给，且相等的键哈希必须相等。指针当 key 是比地址，不是比对象。`string` 当 key 每次查找都要算哈希；热路径上可以 Intern 成 ID。

`map` 有序、下界、范围查询 O(log n)。`unordered_map` 均摊 O(1)，最坏 O(n)（被哈希碰撞打满一个桶）。需要最坏 O(log n) 或有序遍历用 `map`。需要均摊 O(1) 且键无序用 `unordered_map`。不要默认「哈希一定更快」——小 n、字符串键、差的哈希，树可能更快。

`multimap` / `multiset` / `unordered_multimap`：重复键。`equal_range` 取等值区间。`erase(key)` 删全部相等键，返回个数；`erase(it)` 删一个。

C++17 结点句柄：`extract` 把结点从容器摘下来不析构，改 key 再 `insert` 回去——用来改 `map` 的 key 而不 reinsert。点到即可：需要改 key 时再查。

---

---

## 第二部分 · vector 详解

说起vector，那肯定是C++岗位面试中非常高频的一个考点。

为什么它会经常被问到？因为它是C++STL最具有代表的容器之一，也是在日常开发中非常常用的容器之一。

面试过程中一定会被问到的问题，你会怎么回答？

**`std::vector` 是 C++ 标准库中的一种动态数组容器，它提供了连续的内存存储，并支持动态调整大小。**

### 四、底层原理

#### 1、基本实现

先看源码：

```cpp
template<typename _Tp, typename _Alloc = std::allocator<_Tp> >

    class vector : protected _Vector_base<_Tp, _Alloc>
    {};
```

可以明显看到，使用了模板和保护继承。

其中：

`template<typename _Tp, typename _Alloc = std::allocator<_Tp> >`

- `_Tp`：表示 `std::vector` 中存储的元素类型。
- `_Alloc`：表示用于分配内存的分配器，默认为 `std::allocator<_Tp>`，即标准库提供的默认分配器。

`class vector : protected _Vector_base<_Tp, _Alloc>{}`

- `std::vector` 通过 **保护继承** (`protected`) 从 `_Vector_base<_Tp, _Alloc>` 继承。保护继承意味着 `_Vector_base` 的公有成员在 `std::vector` 中变为保护成员，而保护成员保持不变。
- `_Vector_base` 是一个内部基类，负责管理内存分配和释放等底层操作。通过将这些功能放在基类中，可以简化 `std::vector` 的实现，并且使代码更模块化和易于维护。

那再来看看内部基类 `_Vector_base`：

```cpp
  template<typename _Tp, typename _Alloc>
    struct _Vector_base
    {
      typedef typename __gnu_cxx::__alloc_traits<_Alloc>::template
	rebind<_Tp>::other _Tp_alloc_type;
      typedef typename __gnu_cxx::__alloc_traits<_Tp_alloc_type>::pointer
       	pointer;

      struct _Vector_impl_data
      {
	pointer _M_start;
	pointer _M_finish;
	pointer _M_end_of_storage;

	_Vector_impl_data() _GLIBCXX_NOEXCEPT
	: _M_start(), _M_finish(), _M_end_of_storage()
	{ }

#if __cplusplus >= 201103L
	_Vector_impl_data(_Vector_impl_data&& __x) noexcept
	: _M_start(__x._M_start), _M_finish(__x._M_finish),
	  _M_end_of_storage(__x._M_end_of_storage)
	{ __x._M_start = __x._M_finish = __x._M_end_of_storage = pointer(); }
#endif

	void
	_M_copy_data(_Vector_impl_data const& __x) _GLIBCXX_NOEXCEPT
	{
	  _M_start = __x._M_start;
	  _M_finish = __x._M_finish;
	  _M_end_of_storage = __x._M_end_of_storage;
	}

	void
	_M_swap_data(_Vector_impl_data& __x) _GLIBCXX_NOEXCEPT
	{
	  // Do not use std::swap(_M_start, __x._M_start), etc as it loses
	  // information used by TBAA.
	  _Vector_impl_data __tmp;
	  __tmp._M_copy_data(*this);
	  _M_copy_data(__x);
	  __x._M_copy_data(__tmp);
	}
      };

      struct _Vector_impl
	: public _Tp_alloc_type, public _Vector_impl_data
      {
	_Vector_impl() _GLIBCXX_NOEXCEPT_IF(
	    is_nothrow_default_constructible<_Tp_alloc_type>::value)
	: _Tp_alloc_type()
	{ }

	_Vector_impl(_Tp_alloc_type const& __a) _GLIBCXX_NOEXCEPT
	: _Tp_alloc_type(__a)
	{ }

#if __cplusplus >= 201103L
	// Not defaulted, to enforce noexcept(true) even when
	// !is_nothrow_move_constructible<_Tp_alloc_type>.
	_Vector_impl(_Vector_impl&& __x) noexcept
	: _Tp_alloc_type(std::move(__x)), _Vector_impl_data(std::move(__x))
	{ }

	_Vector_impl(_Tp_alloc_type&& __a) noexcept
	: _Tp_alloc_type(std::move(__a))
	{ }

	_Vector_impl(_Tp_alloc_type&& __a, _Vector_impl&& __rv) noexcept
	: _Tp_alloc_type(std::move(__a)), _Vector_impl_data(std::move(__rv))
	{ }
#endif
    public:
      typedef _Alloc allocator_type;

      _Tp_alloc_type&
      _M_get_Tp_allocator() _GLIBCXX_NOEXCEPT
      { return this->_M_impl; }

      const _Tp_alloc_type&
      _M_get_Tp_allocator() const _GLIBCXX_NOEXCEPT
      { return this->_M_impl; }

      allocator_type
      get_allocator() const _GLIBCXX_NOEXCEPT
      { return allocator_type(_M_get_Tp_allocator()); }

#if __cplusplus >= 201103L
      _Vector_base() = default;
#else
      _Vector_base() { }
#endif

      _Vector_base(const allocator_type& __a) _GLIBCXX_NOEXCEPT
      : _M_impl(__a) { }

      // Kept for ABI compatibility.
#if !_GLIBCXX_INLINE_VERSION
      _Vector_base(size_t __n)
      : _M_impl()
      { _M_create_storage(__n); }
#endif

      _Vector_base(size_t __n, const allocator_type& __a)
      : _M_impl(__a)
      { _M_create_storage(__n); }

#if __cplusplus >= 201103L
      _Vector_base(_Vector_base&&) = default;

      // Kept for ABI compatibility.
      _Vector_base(_Tp_alloc_type&& __a) noexcept
      : _M_impl(std::move(__a)) { }

      _Vector_base(_Vector_base&& __x, const allocator_type& __a)
      : _M_impl(__a)
      {
	if (__x.get_allocator() == __a)
	  this->_M_impl._M_swap_data(__x._M_impl);
	else
	  {
	    size_t __n = __x._M_impl._M_finish - __x._M_impl._M_start;
	    _M_create_storage(__n);
	  }
      }

      _Vector_base(const allocator_type& __a, _Vector_base&& __x)
      : _M_impl(_Tp_alloc_type(__a), std::move(__x._M_impl))
      { }
#endif

      ~_Vector_base() _GLIBCXX_NOEXCEPT
      {
	_M_deallocate(_M_impl._M_start,
		      _M_impl._M_end_of_storage - _M_impl._M_start);
      }

    public:
      _Vector_impl _M_impl;

      pointer
      _M_allocate(size_t __n)
      {
	typedef __gnu_cxx::__alloc_traits<_Tp_alloc_type> _Tr;
	return __n != 0 ? _Tr::allocate(_M_impl, __n) : pointer();
      }

      void
      _M_deallocate(pointer __p, size_t __n)
      {
	typedef __gnu_cxx::__alloc_traits<_Tp_alloc_type> _Tr;
	if (__p)
	  _Tr::deallocate(_M_impl, __p, __n);
      }

    protected:
      void
      _M_create_storage(size_t __n)
      {
	this->_M_impl._M_start = this->_M_allocate(__n);
	this->_M_impl._M_finish = this->_M_impl._M_start;
	this->_M_impl._M_end_of_storage = this->_M_impl._M_start + __n;
      }
    };
```

删掉了一些无关紧要的代码，从上面的`_Vector_base`可以看出它定义了一个`_Vector_impl_data`结构体：

```cpp
struct _Vector_impl_data {
	pointer _M_start;
	pointer _M_finish;
	pointer _M_end_of_storage;
	
	// ...构造函数等等
};
```

内部维护了三个指针来管理内存和元素：

- `_M_start`：指向当前已分配内存块的第一个元素。
- `_M_finish`：指向当前已使用内存块的最后一个元素之后的位置。
- `_M_end_of_storage`：指向已分配但未使用的内存位置。

这些指针用于管理容器的容量（capacity）和大小（size）。

具体来说：

> - **size** = `_M_finish - _M_start`，表示当前容器中实际存储的元素个数。
> - **capacity** = `_M_end_of_storage - _M_start`，表示已分配但不一定使用的内存大小。

以上便是vector底层的一些实现。

#### 2、扩容策略

看完了上面的一些底层实现，可以很清晰的知道容器的容量（capacity）和大小（size）是怎么来的。

那么，它的扩容策略怎么实现，继续往下看。

##### 什么时候扩容？

当调用 `push_back()` 或其他插入方法时，`std::vector` 会检查是否有足够的空间来容纳新元素。如果没有足够空间，即 `_M_finish == _M_end_of_storage`，则会触发扩容操作。

对于`push_back()`，有两种方式：

一种是接受常量引用（`const T&`）的元素，另一种是接受右值引用（`T&&`）的元素。后一种（右值引用版本）支持通过移动语义高效地插入临时对象，而无需进行不必要的复制。

```cpp
void push_back(const value_type& __x)
void push_back(value_type&& __x)
```

源码：

```cpp
void push_back(const value_type& __x)
      {
	if (this->_M_impl._M_finish != this->_M_impl._M_end_of_storage)
	  {
	    _GLIBCXX_ASAN_ANNOTATE_GROW(1);
	    _Alloc_traits::construct(this->_M_impl, this->_M_impl._M_finish,
				     __x);
	    ++this->_M_impl._M_finish;
	    _GLIBCXX_ASAN_ANNOTATE_GREW(1);
	  }
	else
	  _M_realloc_insert(end(), __x);
      }

#if __cplusplus >= 201103L
      void push_back(value_type&& __x)
      { emplace_back(std::move(__x)); }
```

可以看出在接受右值引用（`T&&`）元素的时候，里面实际上调用的是`emplace_back(std::move(__x));`。

再看看接受常量引用（`const T&`）的元素时，`push_back()`的实现：

1. 如果`_M_finish`还没有到`_M_end_of_storage`的时候，直接会将元素添加到`_M_finish`后面；
2. 如果超出`_M_end_of_storage`，就会调用`_M_realloc_insert(end(), __x);`。

##### 怎么扩容？

这里就要从`_M_realloc_insert(end(), __x);`说起。

```cpp
void
vector<_Tp, _Alloc>::
_M_realloc_insert(iterator __position, _Args&&... __args)
#else
template<typename _Tp, typename _Alloc>
void
vector<_Tp, _Alloc>::
_M_realloc_insert(iterator __position, const _Tp& __x)
#endif
{
    // 检查并确保向量有足够的容量来容纳新元素。
    const size_type __len =
        _M_check_len(size_type(1), "vector::_M_realloc_insert");

    pointer __old_start = this->_M_impl._M_start;
    pointer __old_finish = this->_M_impl._M_finish;

    // 计算插入位置之前的元素数量。
    const size_type __elems_before = __position - begin();

    // 分配新的内存块。
    pointer __new_start(this->_M_allocate(__len));
    pointer __new_finish(__new_start);

    __try
    {
        // 构造新元素到新分配的内存中。
        // 对于 C++11 及以上版本，使用完美转发构造参数；对于 C++11 之前版本，使用拷贝构造。
#if __cplusplus >= 201103L
        _Alloc_traits::construct(this->_M_impl,
                                 __new_start + __elems_before,
                                 std::forward<_Args>(__args)...);
#else
        _Alloc_traits::construct(this->_M_impl,
                                 __new_start + __elems_before,
                                 __x);
#endif

        // 如果支持快速重定位，则使用重定位方式移动元素，否则使用未初始化移动算法。
#if __cplusplus >= 201103L
        if _GLIBCXX17_CONSTEXPR (_S_use_relocate())
        {
            // 使用重定位方式移动元素。
            __new_finish = _S_relocate(__old_start, __position.base(),
                                       __new_start, _M_get_Tp_allocator());

            ++__new_finish;

            __new_finish = _S_relocate(__position.base(), __old_finish,
                                       __new_finish, _M_get_Tp_allocator());
        }
        else
#endif
        {
            // 使用未初始化移动算法移动元素。
            __new_finish
                = std::__uninitialized_move_if_noexcept_a
                  (__old_start, __position.base(),
                   __new_start, _M_get_Tp_allocator());

            ++__new_finish;

            __new_finish
                = std::__uninitialized_move_if_noexcept_a
                  (__position.base(), __old_finish,
                   __new_finish, _M_get_Tp_allocator());
        }
    }
    __catch(...)
    {
        // 异常处理：如果发生异常，销毁已构造的对象并释放新分配的内存。
        if (!__new_finish)
            _Alloc_traits::destroy(this->_M_impl,
                                   __new_start + __elems_before);
        else
            std::_Destroy(__new_start, __new_finish, _M_get_Tp_allocator());
        _M_deallocate(__new_start, __len);
        __throw_exception_again;
    }

    // 如果不支持快速重定位，则销毁旧内存中的元素。
#if __cplusplus >= 201103L
    if _GLIBCXX17_CONSTEXPR (!_S_use_relocate())
#endif
        std::_Destroy(__old_start, __old_finish, _M_get_Tp_allocator());

    // 注释掉旧内存并更新向量的状态。
    _GLIBCXX_ASAN_ANNOTATE_REINIT;
    _M_deallocate(__old_start,
                  this->_M_impl._M_end_of_storage - __old_start);

    // 更新向量的起始、结束和存储末尾指针。
    this->_M_impl._M_start = __new_start;
    this->_M_impl._M_finish = __new_finish;
    this->_M_impl._M_end_of_storage = __new_start + __len;
}
```

这里面有一个函数至关重要，`_M_check_len`：

```cpp
size_type
_M_check_len(size_type __n, const char* __s) const
{
    // 检查是否添加 __n 个元素会导致超过最大容量。
    if (max_size() - size() < __n)
        __throw_length_error(__N(__s));  // 如果会超过最大容量，则抛出长度错误异常

    // 计算新容量：
    // 新容量为当前大小加上当前大小和需要增加的元素数量中的较大值。
    // 这种策略确保了当需要增加大量元素时，容量能够一次性扩展足够大。
    const size_type __len = size() + (std::max)(size(), __n);

    // 确保新容量不会小于当前大小且不超过最大容量。
    // 如果新容量小于当前大小或超过最大容量，则返回最大容量。
    return (__len < size() || __len > max_size()) ? max_size() : __len;
}
```

那么**二倍**具体是怎么体现出来的呢！？

这行代码：`const size_type __len = size() + (std::max)(size(), __n);`

- 如果当前 `vector` 的大小较大，则新长度为 `size() + size()`，即原来的两倍。
- 如果插入的元素数量较大（如批量插入），则新长度为 `size() + __n`，这可能不是严格的二倍扩容，但通常情况下 `__n` 是 1，因此会实现二倍扩容。

### 五、一些成员函数

#### 1、`resize()`

允许你调整 `vector` 容器的大小，**增大或缩小容器的大小**。

源码：

```cpp
void resize(size_type __new_size)
{
  // 如果新大小大于当前大小
  if (__new_size > size())
    // 调用 _M_default_append 添加 (新大小 - 当前大小) 个默认构造的元素
    _M_default_append(__new_size - size());
  // 如果新大小小于当前大小
  else if (__new_size < size())
    // 调用 _M_erase_at_end 删除从当前位置到末尾的多余元素
    _M_erase_at_end(this->_M_impl._M_start + __new_size);
}

_GLIBCXX20_CONSTEXPR
void resize(size_type __new_size, const value_type& __x)
{
  // 如果新大小大于当前大小
  if (__new_size > size())
    // 调用 _M_fill_insert 在末尾插入 (新大小 - 当前大小) 个由 __x 初始化的元素
    _M_fill_insert(end(), __new_size - size(), __x);
  // 如果新大小小于当前大小
  else if (__new_size < size())
    // 调用 _M_erase_at_end 删除从当前位置到末尾的多余元素
    _M_erase_at_end(this->_M_impl._M_start + __new_size);
}
```

- **增大大小**：当新的大小大于当前大小时，`resize()` 会向容器添加新的元素。这些新元素的值将被初始化为给定的 `value`（如果提供）或者类型 `T` 的默认值。
- **缩小大小**：当新的大小小于当前大小时，`resize()` 会删除多余的元素，容器的大小会被减少到指定的新大小。

其中核心函数有三个，分别是：

```cpp
void _M_default_append(size_type __n)
{
  // 确保有足够的容量来容纳新的元素
  // 使用默认构造函数创建并添加 __n 个新元素
}
```

```cpp
void _M_fill_insert(iterator __position, size_type __n, const value_type& __x)
{
  // 确保有足够的容量来容纳新的元素
  // 在指定位置 __position 插入 __n 个由 __x 初始化的新元素
}
```

```cpp
void _M_erase_at_end(pointer __pos)
{
  // 销毁从 __pos 开始到末尾的所有元素
  // 更新 vector 的结束指针
}
```

具体源码就在这里不展示了，大家有兴趣可以去看看。

#### 2、`reserve（）`

用于 **预先分配内存**，以避免频繁的内存重新分配和拷贝操作。通过提前分配足够的内存，能够提高程序的性能，尤其是在已知容器大小或元素数量时。

源码：

```cpp
void vector<_Tp, _Alloc>::reserve(size_type __n)
{
  // 检查新容量是否超过最大允许的大小
  if (__n > this->max_size())
    __throw_length_error(__N("vector::reserve"));  // 如果超过，则抛出长度错误异常

  // 如果当前容量小于所需的新容量，则需要重新分配内存
  if (this->capacity() < __n)
  {
    const size_type __old_size = size();  // 记录当前向量的大小（元素数量）

    pointer __tmp;  // 用于存储新分配的内存指针

#if __cplusplus >= 201103L
    // 如果编译器支持 C++11 及以上版本，并且可以使用 relocate 优化
    if _GLIBCXX17_CONSTEXPR (_S_use_relocate())
    {
      // 分配新的内存块，大小为 __n
      __tmp = this->_M_allocate(__n);

      // 使用 relocate 方法将现有元素移动到新分配的内存中
      _S_relocate(this->_M_impl._M_start, this->_M_impl._M_finish,
                  __tmp, _M_get_Tp_allocator());
    }
    else
#endif
    {
      // 分配新的内存并复制或移动现有元素到新内存中
      __tmp = _M_allocate_and_copy(__n,
        _GLIBCXX_MAKE_MOVE_IF_NOEXCEPT_ITERATOR(this->_M_impl._M_start),
        _GLIBCXX_MAKE_MOVE_IF_NOEXCEPT_ITERATOR(this->_M_impl._M_finish));

      // 销毁旧内存中的元素
      std::_Destroy(this->_M_impl._M_start, this->_M_impl._M_finish,
                    _M_get_Tp_allocator());
    }

    // 释放旧的内存块
    _M_deallocate(this->_M_impl._M_start,
                  this->_M_impl._M_end_of_storage - this->_M_impl._M_start);

    // 更新指向新内存的指针
    this->_M_impl._M_start = __tmp;
    this->_M_impl._M_finish = __tmp + __old_size;
    this->_M_impl._M_end_of_storage = this->_M_impl._M_start + __n;
  }
}
```

#### 3、`emplace_back()`

用于在容器末尾构造一个新元素。它与 `push_back` （上面已详细讲解，这里不再赘述）类似，但有一个重要的区别：`emplace_back` 直接在 `vector` 内部构造元素，而不是先创建元素后再将其复制或移动到 `vector` 中。这意味着 `emplace_back` 可能会比 `push_back` 更高效，尤其是在元素类型较为复杂、构造过程昂贵时。

源码：

```cpp
vector<_Tp, _Alloc>::emplace_back(_Args&&... __args)
{
  // 检查当前向量的结束指针是否指向存储区的末尾
  if (this->_M_impl._M_finish != this->_M_impl._M_end_of_storage)
  {
    // 在当前结束位置构造一个新的元素，使用传递的参数进行完美转发
    _Alloc_traits::construct(this->_M_impl, this->_M_impl._M_finish,
                             std::forward<_Args>(__args)...);

    // 将结束指针向前移动一位，表示新元素已加入
    ++this->_M_impl._M_finish;
  }
  else
  {
    // 如果当前存储区已满，则需要重新分配内存并在新的位置插入元素
    _M_realloc_insert(end(), std::forward<_Args>(__args)...);
  }

#if __cplusplus > 201402L
  // 如果编译器支持 C++17 及以上版本，则返回新插入的元素引用
  return back();
#endif
}
```

#### 4、`erase()`

用于从容器中删除一个或多个元素。它具有灵活的使用方式，允许删除单个元素或删除一个元素范围。`erase` 会修改容器的大小，并且会重新调整容器中元素的排列顺序。

源码1：

```cpp
erase(const_iterator __position)
{
  // 计算传入的 const_iterator 在 vector 中的位置索引
  // 通过将传入的迭代器减去 cbegin() 得到偏移量
  // 然后将这个偏移量加到 begin() 上，得到对应的普通迭代器位置
  return _M_erase(begin() + (__position - cbegin()));
}
```

这里面的`_M_erase()`是这样实现的：

非bool型：

```cpp
typename vector<_Tp, _Alloc>::iterator
vector<_Tp, _Alloc>::_M_erase(iterator __position)
{
  // 如果要删除的元素不是最后一个元素
  if (__position + 1 != end())
  {
    // 将 [__position + 1, end()) 范围内的元素向前移动一位，覆盖被删除的元素
    _GLIBCXX_MOVE3(__position + 1, end(), __position);
  }

  // 更新结束指针，使其指向新的最后一个有效元素的位置
  --this->_M_impl._M_finish;

  // 销毁刚刚更新后的结束位置处的元素（即原来最后一个元素的位置）
  _Alloc_traits::destroy(this->_M_impl, this->_M_impl._M_finish);

  // 更新 AddressSanitizer 的注解，表明已缩小一个元素
  _GLIBCXX_ASAN_ANNOTATE_SHRINK(1);

  // 返回指向被删除元素位置的迭代器
  return __position;
}
```

bool型：

```cpp
typename vector<bool, _Alloc>::iterator
vector<bool, _Alloc>::_M_erase(iterator __position)
{
  // 如果要删除的元素不是最后一个元素
  if (__position + 1 != end())
  {
    // 将 [__position + 1, end()) 范围内的元素向前移动一位，覆盖被删除的元素
    std::copy(__position + 1, end(), __position);
  }

  // 更新结束指针，使其指向新的最后一个有效元素的位置
  --this->_M_impl._M_finish;

  // 返回指向被删除元素位置的迭代器
  return __position;
}
```

源码2：

```cpp
erase(const_iterator __first, const_iterator __last)
{
  // 获取 vector 的起始位置的普通迭代器和常量迭代器
  const auto __beg = begin();    // 普通迭代器，指向 vector 的第一个元素
  const auto __cbeg = cbegin();  // 常量迭代器，指向 vector 的第一个元素

  // 计算传入的范围 [__first, __last) 在 vector 中的位置索引
  // 将传入的 const_iterator 转换为对应的普通迭代器
  return _M_erase(__beg + (__first - __cbeg), __beg + (__last - __cbeg));
}
```

这里的`_M_erase`是这样实现的：

非bool型：

```cpp
typename vector<_Tp, _Alloc>::iterator
vector<_Tp, _Alloc>::_M_erase(iterator __first, iterator __last)
{
  // 如果要删除的范围不为空（即 __first 和 __last 不相等）
  if (__first != __last)
  {
    // 如果要删除的范围不是到末尾的整个范围
    if (__last != end())
    {
      // 将 [__last, end()) 范围内的元素向前移动，覆盖被删除的元素
      _GLIBCXX_MOVE3(__last, end(), __first);
    }

    // 更新结束指针，使其指向新的最后一个有效元素的位置
    // 计算需要销毁的元素数量，并调用 _M_erase_at_end 来处理这些元素
    _M_erase_at_end(__first.base() + (end() - __last));
  }

  // 返回指向删除范围起始位置的迭代器
  return __first;
}
```

bool型：

```cpp
typename vector<bool, _Alloc>::iterator
vector<bool, _Alloc>::_M_erase(iterator __first, iterator __last)
{
  // 如果要删除的范围不为空（即 __first 和 __last 不相等）
  if (__first != __last)
  {
    // 将 [__last, end()) 范围内的元素向前移动，覆盖被删除的元素
    // std::copy 返回指向新复制结束位置的迭代器
    iterator new_end = std::copy(__last, end(), __first);

    // 更新结束指针，使其指向新的最后一个有效元素的位置
    // 调用 _M_erase_at_end 来处理多余的元素并销毁它们
    _M_erase_at_end(new_end);
  }

  // 返回指向删除范围起始位置的迭代器
  return __first;
}
```

ok，上面基本上就是我今天想分享的内容，从源码的角度分析了一下vector的扩容策略和一些常用成员函数。

看完你一定会豁然开朗，原来vector这么简单！

记得三连支持一下哦~

---

## 第三部分 · 对照与可跑实验

### 六、对照、易错点和一份能跑的实验

失效压缩：

- `vector` 扩容：迭代器、指针、引用全废。
- `vector` 中间 insert / erase：其后废，其前（未扩容时）还在。
- `deque` 两端 push：迭代器废，引用常在；中间操作全废。
- `list` / `map` / `set`：只废被删结点。
- `unordered_*`：rehash 废迭代器，引用常在；erase 废被删。

易错点：

- 循环 `push_back` 还握着 `begin` / `&v[0]` / 范围 for。
- `erase` 不接返回值。
- `for (int i = v.size()-1; ...)` 空容器下溢。
- `map[k]` 当查找。
- `vector<bool>` 当真正的序列。
- `vector<Base>` 装派生，切片。
- `vector<T*>` 当拥有者。
- 每次 push 前 `reserve(size()+1)`。
- 依赖 capacity 的具体倍数。
- `remove_if` 不 `erase`。
- 对 `list` 调 `std::sort`。
- `string_view` 指临时 `string`。
- 哈希表自定义类型只写了 `==` 没写 `hash`，或两者不一致。
- 边遍历 `unordered_map` 边 insert 导致 rehash，迭代器废。
- `s = s + x` 循环里反复分配。
- 依赖 SSO「短字符串指针永远有效」。
- `stack` / `queue` 上找迭代器。
- `pmr::vector` 的 resource 先于容器死。
- `try_emplace` 该用却用 `[]` 逼 `V` 默认构造。
- `hash` 和 `==` 不一致。
- 巨大 `std::array` 放栈上。
- `priority_queue` 当可遍历容器。
- 对 `string` 取 `c_str()` 再 `append`。
- `vector<string>` 当二维字节缓冲，却假设连续。
- `erase(remove_if)` 的 pred 里再改容器。

`g++ -std=c++17 -O0 -Wall -Wextra -o vec vec.cpp && ./vec`：

```cpp
// vec.cpp — 布局、reserve、失效、选型对照。C++17。
#include <algorithm>
#include <iostream>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

int main() {
    std::vector<int> v;
    std::cout << "sizeof=" << sizeof(v)
              << " size=" << v.size()
              << " cap=" << v.capacity() << "\n";

    v.reserve(8);
    const int* p = v.data();            // 空时不要解引用；只存地址做比较
    for (int i = 0; i < 8; ++i) v.push_back(i);
    std::cout << "after8 cap=" << v.capacity()
              << " data_moved=" << (v.data() != p && p != nullptr) << "\n";
    // reserve(8) 后 8 次 push 不应换缓冲；p 可能是 nullptr（空 data）

    v.push_back(8);                     // 可能扩容
    std::cout << "after9 cap=" << v.capacity() << "\n";

    auto it = v.begin();
    it = v.erase(it);                   // 接返回值
    std::cout << "front=" << *it << " size=" << v.size() << "\n";

    v.erase(std::remove_if(v.begin(), v.end(),
                           [](int x) { return x % 2 == 0; }),
            v.end());
    std::cout << "odd=";
    for (int x : v) std::cout << x << " ";
    std::cout << "\n";

    std::map<std::string, int> m;
    m["a"] = 1;
    if (m.find("b") == m.end()) std::cout << "no b\n";
    std::cout << "map_size_before_index=" << m.size() << "\n";
    (void)m["b"];                       // 插入
    std::cout << "map_size_after_index=" << m.size() << "\n";

    std::unordered_map<int, int> u;
    u.reserve(16);
    for (int i = 0; i < 10; ++i) u[i] = i * i;
    std::cout << "umap=" << u.size() << " bucket=" << u.bucket_count() << "\n";

    std::vector<int> a{1, 2, 3};
    std::vector<int> b;
    b.swap(a);
    std::cout << "swap a=" << a.size() << " b=" << b.size() << "\n";

    std::string s = "short";
    s.reserve(64);
    const char* cs = s.c_str();
    s.append("!");                      // 容量足够，SSO 或堆缓冲都可能不搬
    std::cout << "str=" << s << " c_str_same=" << (cs == s.c_str()) << "\n";

    std::map<int, std::string> im;
    im.try_emplace(1, 3, 'x');
    im.insert_or_assign(1, "y");
    std::cout << "try=" << im[1] << " size=" << im.size() << "\n";
}
```

跑完对照：`sizeof` 与元素个数无关；`reserve(8)` 后八次 `push_back` 容量不变；第九次可能翻倍；`erase` 接返回值后还能解引用；`remove_if` + `erase` 留下奇数；`m["b"]` 把 size 从 1 变 2；`swap` 交换 size；`try_emplace` 不存在才造、`insert_or_assign` 覆盖成 `"y"`。把开头那段「循环 push 还用旧迭代器」加上 ASAN 再跑，应能打到堆 UAF。

`swap` 之后原先指向 `a` 元素的指针仍指向那块缓冲，只是缓冲现在属于 `b`——失效表里「swap 不废元素句柄」可以在实验里把 `const int* p = &a[0]; a.swap(b);` 再读 `*p` 验证，地址没变。`string` 在 `reserve` 足够时 `append` 常常不换 `c_str()`，不够时必换；不要把这次输出的 `c_str_same` 写进协议。

检查清单：默认 `vector`；循环增长先 `reserve` 或用下标；句柄的寿命写进注释或干脆不存；`erase` 接返回值；查找 `map` 用 `find`；字节用 `vector<uint8_t>`；多态用 `vector<unique_ptr<Base>>`。Python list / Go slice 的「取出后还能 append」在 C++ 的连续容器上不成立——连续是性能，失效是账单。热路径上 `clear` 保留 capacity 是特性；进程级缓存还历史峰值，才 `shrink_to_fit` 或 swap 空容器。容器选型先问：要不要连续、句柄要不要稳、键要不要有序。三个问题的答案把 `vector` / `deque` / `list` / `map` / `unordered_map` 切开，剩下的是适配器和 `string` 这类连续亲戚。

开头那次循环 `push_back` 还握着 `it` / `&v[0]`，是连续容器的原罪演示：性能来自「元素在一块」，正确性账单是「这块会换」。`reserve` 把账单延后到你声明的上限之外；下标循环根本不握句柄；结点容器把账单改成「只废被删的」，另付一份指针追逐。没有免费的连续。Python list 把元素再间接一次，Go slice 把换数组的事实写进 `append` 的返回值，C++ 把换数组藏进成员函数、用失效规则收税。三门语言同一块连续缓冲，税单开在不同窗口。写 C++ 的窗口在迭代器、指针、引用、`string_view` 上——握了就按会废写，不握才自由。

`vector` 是默认容器，不是唯一容器。连续、reserve、失效、选型，四件事能讲清，其它 STL 容器只是在这张合同上换布局。默认写 `vector`，句柄要稳再离开连续，键要查再上树或哈希。这和「先 `new` 再想所有权」一样，是把税单提前摊开。

循环里 `push_back` 之前问三句：容量够不够、手里有没有指向元素的句柄、`end()` 是不是还拿着旧的。三句都过，连续才安全。不够就 `reserve` 或改下标；有句柄就别扩；旧 `end` 丢掉重取。入门篇把 `vector` 当深拷贝的例子；本篇把它当一块会搬家的堆缓冲。搬家是特性，失效是合同，选型是付哪一种税。

`push_back` 之前容量不够会换缓冲；换了，旧迭代器就是野指针。这句话够把本篇钉在 UAF 上，其余容器是同一句话的变体：谁搬家、搬多少、哪些句柄跟着死。默认 `vector`，换容器时把这句重问一遍。

Python 的名字握的是元素对象，Go 的 slice 头握的是数组窗口，C++ 的迭代器握的是元素地址。三种握法，只有 C++ 在扩容后把地址作废当 UB。写循环先 `reserve`，或改成下标——下标不是地址，缓冲换了下标还在。

连续是性能。失效是账单。默认付这笔账，比先选 `list` 再问为什么慢要便宜。

句柄、下标、结点，三条路，选一条走完。

---

## 对照 Python list、Go slice

### 1、list 是指针数组，vector 是值数组

Python `list` 底层是 `PyObject*` 的连续数组，扩容同样几何增长。元素对象在堆上，list 槽里是指针。`a = lst[0]; lst.append(x)` 之后 `a` 仍指着那个对象——你握的是对象，不是槽。C++ `vector<int>` 的元素就是 int 本身，扩容把 int 搬到新地址。`vector<string>` 搬的是 string 对象（SSO 或指针偷走），不是 Python 那种「永远再间接一次」。

所以 Python 里「取出元素再 append」安全；C++ 里「取出指针 / 引用 / 迭代器再 push_back」不安全。Go 的 `s := a[0]; a = append(a, x)`：`s` 若是 int 是拷贝；若 `a` 是 `[]T`、`s := a[0:1]`，append 可能换数组，旧 slice 仍指旧数组——Go 的坑在「两个 slice 共享还是不共享」，C++ 的坑在「句柄还指不指得上」。

Python `list` 可以异构：`[1, "a", None]`。C++ `vector<T>` 元素类型钉死。要异构：`vector<variant<...>>` 闭集，或 `vector<unique_ptr<Base>>` 开集。不要 `vector<void*>` 当异构袋——类型和所有权都丢了。Go 的 `[]any`（以前 `[]interface{}`）类似擦除，每个元素一个接口值；C++ 没有默认的那个袋。

`list.sort` 在 Python 是 Timsort，稳定。C++ `std::sort` 不保证稳定，`std::stable_sort` 才稳，要额外内存。`list.reverse` 对应 `std::reverse`。不要假设 `sort` 稳，比较器相等的元素相对位置会换。

---

### 2、Go slice 头 vs vector 三指针

Go slice 是 `{ptr, len, cap}`，值拷贝这个头，底层数组共享。`b := a; append` 到 cap 内，`a` 能看见；超出 cap 换数组，`a` 看不见。C++ `vector` 拷贝是深拷整份元素；要共享用 `shared_ptr<vector<T>>` 或干脆别共享、传引用。不要把 Go 的 slice 赋值直觉用在 `vector b = a` 上——入门篇写过，这里钉在扩容上：C++ 没有「共享底层数组的 vector 赋值」。

`string_view` / C++17 没有标准 `span`（C++20 才有），观察连续缓冲用指针 + 长度或自己写 span。观察者同样在 `vector` 扩容后悬空。`string_view` 指着 `string` 或字面量，`string` 扩容 / 析构后 view 悬。和迭代器同一类合同。

Go 里 `s = s[:0]` 保留 cap，对应 `v.clear()` 保留 capacity。`s = nil` 丢掉底层数组，对应 `vector<T>().swap(v)`。Go 没有 `shrink_to_fit` 这种请求接口，GC 扫不到的数组靠你不再引用。C++ 必须显式还堆，否则 RSS 钉在历史峰值——服务端循环里 `clear` 不 `shrink` 是常见的「内存只涨不跌」。该不该 shrink：热路径保留容量避免再分配；请求结束、对象要活很久且这次特别大，再还。

`append` 的第一个返回值必须接：`a = append(a, x)`。C++ `push_back` 是成员，改的就是这个对象，没有「忘了接返回值」这一种 slice 事故，换成「忘了失效」。两种语言的连续缓冲，坑的形状不同，根都是「底层数组可能换」。

---

### 3、字典

Python `dict` 是哈希 + 插入序。Go `map` 是哈希，遍历顺序每次可能不同。C++ `map` 是树（键序），`unordered_map` 是哈希（桶序，rehash 会变）。要从 Python 过来：默认别用 `map` 当 dict，多数场景 `unordered_map` 更接近；要有序遍历再 `map` 或 `vector` + sort。`map[k]` 插入默认值这点，Python 的 `d[k]` 没有键是 `KeyError`，Go 的 `m[k]` 没有键是零值且不插入——三门语言三个行为，C++ 的 `operator[]` 最「有副作用」。

`unordered_map` 的桶里是链表或开寻址（实现定义，C++17 标准只要求结点容器的引用稳定性：元素指针在 rehash 后仍有效）。不要依赖遍历顺序。不要依赖 `max_load_factor` 的默认值在所有库上一样。自定义 `Key` 必须 `==` 与 `hash` 一致：`a == b` 则 `hash(a) == hash(b)`。不相等的键哈希碰撞只影响性能；相等的键哈希不同是正确性 bug，查找会丢。

`map` 的键是 `const`：`it->first` 不能改。改键等于换结点，C++17 `extract` 再改再插。`[]` 对 `map<K, unique_ptr<V>>` 在缺失时尝试插入默认 `unique_ptr`（空），然后你再赋值——合法。对不可默认构造的 `V`，`[]` 编译失败，用 `try_emplace` / `insert_or_assign`（C++17）。`try_emplace` 只在键不存在时构造映射值，避免先造一个临时再扔掉。热路径插入用它，不要 `m[k] = V{...}` 那种必须 `V` 可默认构造 + 可赋值的路径。

```cpp
std::map<int, std::string> m;
m.try_emplace(1, 10, 'a');              // 只在没有 1 时构造 string(10, 'a')
m.insert_or_assign(1, "b");             // 有则赋，无则插
```

Python `d.setdefault` / `d[k] = v` 混在一起；C++ 把「只在缺失时造」和「有则覆盖」拆开。从 Python 过来会把 `[]` 当 lookup，这是容器篇最贵的一处误读。

---
