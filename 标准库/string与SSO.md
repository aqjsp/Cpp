# string 与 SSO

string 不是 vector<char>：短字符串优化让它在 16 字节内完全不碰堆，但「连续」和「失效」的规则又和 vector 一致。

---

## 第一部分 · string、SSO 与「连续」的亲戚

> 来源：`进阶/STL与vector.md`
### 六、string、SSO、以及「连续」的亲戚

#### 1、string 不是 vector\<char\>，但失效像

`std::string` 连续、几何增长、`push_back` / `append` 可能重分配，迭代器 / 指针 / 引用 / `string_view` 全部失效。短字符串实现常 SSO（small string optimization）：小缓冲开在对象内部，没有堆。`sizeof(string)` 常见 24 或 32。SSO 阈值常见 15 或 22 个 `char`（还要 `\0`）。超过才上堆。

```cpp
std::string a = "short";                // 可能无堆
std::string b = "a long string that spills";  // 堆
const char* p = a.c_str();
a.push_back('!');                       // 可能仍 SSO，p 可能仍有效；不要赌
```

`c_str()` / `data()` C++17 起 `data()` 非 const 可写。始终以 `\0` 结尾，`c_str()` 可给 C API。`string_view` **不**保证 `\0`。从 `string` 取出的指针，`append` 之后当悬处理。SSO 让「小字符串没堆」成为实现细节，逻辑上仍按「可能重分配」写。

`operator+` 造新 string，循环里 `s = s + x` 每次分配，用 `+=` / `append`。已知总长度先 `reserve`。这和 `vector` 同一合同。

`string` 的 `operator[]` 不检查；`at` 抛。`s[s.size()]` C++11 起允许读那个 `\0`，写它是 UB。`substr` 拷新串。`find` 失败返回 `npos`，不是 `-1` 再拿去下标——`npos` 是巨大的 `size_t`，拿去 `s[pos]` 是越界 UB。`compare` / `==` 按字典序。二进制数据不要用 `string` 当袋：`char` 的符号、`c_str` 的额外 0、SSO，都会让协议代码多想。`vector<uint8_t>` 没有这几条隐含约定。

`append(s, pos, n)`、`replace`、`insert` 都可能重分配。`erase` 字符不缩容。`shrink_to_fit` 同样只是请求。短字符串 SSO 时 `shrink_to_fit` 常常什么都不做——本来就没堆。

---

#### 2、array、valarray、bitset

`std::array<T, N>` 是对象内连续，`sizeof` 约 `N * sizeof(T)`，没有堆，拷贝就是 N 个 T。迭代器永不因「扩容」失效——它不能扩。长度编译期。栈上巨大 `array` 会爆栈，大缓冲仍 `vector`。和 C 数组互操作：`a.data()`，不会退化成指针传丢长度。指针篇的退化，`array` 是解药之一。

`bitset<N>` 位压缩，N 编译期。`vector<bool>` 是运行时长度的错误答案；`bitset` 是编译期长度的正当答案。`valarray` 数值阵列，几乎不要在通用代码里用，生态薄。

#### 3、queue / stack / priority_queue 是适配器

它们不是独立容器，是在 `deque` / `vector` 上套接口。`stack<T>` 默认 `deque<T>`，改成 `stack<T, vector<T>>` 往往更干净。适配器不提供迭代器——不能误打误撞遍历。要遍历就不要用适配器，直接用底层容器。`priority_queue` 的 `top` 是最高优先，`push`/`pop` O(log n)，底层 `vector` + heap。自定义比较器类型是 `priority_queue` 的一部分，lambda 要先 `decltype` 或写成函数对象 class。

`std::set` / `multiset` 和 `map` 同一棵树，只是不存 mapped value。元素即键，`const`，改元素等于改键，禁止。需要「有序且要改非键字段」用 `map` 或 `set` + `mutable` 成员（比较器不能看 mutable 那部分，否则树坏）。`unordered_set` 同理。

小整数键、密集 ID：`vector<T>` 按下标当字典，空槽用 `optional<T>` 或专门的空值。`map<int, T>` 在 ID 从 0 连续到 N 时是在用树模拟数组。选型表的「默认 vector」包含这一条。稀疏 ID、要删除中间键、键不可当开下标，才上哈希或树。

`unordered_map` 的 `rehash(n)` / `reserve(n)` 在已知最终元素数时先订桶，避免查找路径上 rehash 把迭代器废掉。迭代器稳定性：C++17 哈希表是结点式，元素引用在 insert 导致 rehash 后仍有效，**迭代器**仍废。代码里握着 `it` 边插边用，按会废处理。握着 `&map[k]` 当元素地址，rehash 后仍指向那个结点——这是和 `vector` 不同的点。不要把这条推广到「哈希表什么都不废」。

`equal_range` 在 `multimap` 上给出同键区间，区间在没 erase 这些结点时有效。`lower_bound` / `upper_bound` 是树的专长，哈希表没有有序边界（`unordered_multimap` 的 `equal_range` 只是同键桶内范围，无全序）。需要「>= k 的第一个」用 `map`，不要对哈希表排序键。

---

### 七、对照 Python list、Go slice

#### 1、list 是指针数组，vector 是值数组

Python `list` 底层是 `PyObject*` 的连续数组，扩容同样几何增长。元素对象在堆上，list 槽里是指针。`a = lst[0]; lst.append(x)` 之后 `a` 仍指着那个对象——你握的是对象，不是槽。C++ `vector<int>` 的元素就是 int 本身，扩容把 int 搬到新地址。`vector<string>` 搬的是 string 对象（SSO 或指针偷走），不是 Python 那种「永远再间接一次」。

所以 Python 里「取出元素再 append」安全；C++ 里「取出指针 / 引用 / 迭代器再 push_back」不安全。Go 的 `s := a[0]; a = append(a, x)`：`s` 若是 int 是拷贝；若 `a` 是 `[]T`、`s := a[0:1]`，append 可能换数组，旧 slice 仍指旧数组——Go 的坑在「两个 slice 共享还是不共享」，C++ 的坑在「句柄还指不指得上」。

Python `list` 可以异构：`[1, "a", None]`。C++ `vector<T>` 元素类型钉死。要异构：`vector<variant<...>>` 闭集，或 `vector<unique_ptr<Base>>` 开集。不要 `vector<void*>` 当异构袋——类型和所有权都丢了。Go 的 `[]any`（以前 `[]interface{}`）类似擦除，每个元素一个接口值；C++ 没有默认的那个袋。

`list.sort` 在 Python 是 Timsort，稳定。C++ `std::sort` 不保证稳定，`std::stable_sort` 才稳，要额外内存。`list.reverse` 对应 `std::reverse`。不要假设 `sort` 稳，比较器相等的元素相对位置会换。

---

#### 2、Go slice 头 vs vector 三指针

Go slice 是 `{ptr, len, cap}`，值拷贝这个头，底层数组共享。`b := a; append` 到 cap 内，`a` 能看见；超出 cap 换数组，`a` 看不见。C++ `vector` 拷贝是深拷整份元素；要共享用 `shared_ptr<vector<T>>` 或干脆别共享、传引用。不要把 Go 的 slice 赋值直觉用在 `vector b = a` 上——入门篇写过，这里钉在扩容上：C++ 没有「共享底层数组的 vector 赋值」。

`string_view` / C++17 没有标准 `span`（C++20 才有），观察连续缓冲用指针 + 长度或自己写 span。观察者同样在 `vector` 扩容后悬空。`string_view` 指着 `string` 或字面量，`string` 扩容 / 析构后 view 悬。和迭代器同一类合同。

Go 里 `s = s[:0]` 保留 cap，对应 `v.clear()` 保留 capacity。`s = nil` 丢掉底层数组，对应 `vector<T>().swap(v)`。Go 没有 `shrink_to_fit` 这种请求接口，GC 扫不到的数组靠你不再引用。C++ 必须显式还堆，否则 RSS 钉在历史峰值——服务端循环里 `clear` 不 `shrink` 是常见的「内存只涨不跌」。该不该 shrink：热路径保留容量避免再分配；请求结束、对象要活很久且这次特别大，再还。

`append` 的第一个返回值必须接：`a = append(a, x)`。C++ `push_back` 是成员，改的就是这个对象，没有「忘了接返回值」这一种 slice 事故，换成「忘了失效」。两种语言的连续缓冲，坑的形状不同，根都是「底层数组可能换」。

---

#### 3、字典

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
