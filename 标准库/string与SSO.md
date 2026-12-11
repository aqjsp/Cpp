# string 与 SSO

string 不是 vector<char>：短字符串优化让它在 16 字节内完全不碰堆，但「连续」和「失效」的规则又和 vector 一致。

## 一、string、SSO、以及「连续」的亲戚

### 1.1 string 不是 vector\<char\>，但失效像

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

### 1.2 array、valarray、bitset

`std::array<T, N>` 是对象内连续，`sizeof` 约 `N * sizeof(T)`，没有堆，拷贝就是 N 个 T。迭代器永不因「扩容」失效——它不能扩。长度编译期。栈上巨大 `array` 会爆栈，大缓冲仍 `vector`。和 C 数组互操作：`a.data()`，不会退化成指针传丢长度。指针篇的退化，`array` 是解药之一。

`bitset<N>` 位压缩，N 编译期。`vector<bool>` 是运行时长度的错误答案；`bitset` 是编译期长度的正当答案。`valarray` 数值阵列，几乎不要在通用代码里用，生态薄。

### 1.3 queue / stack / priority_queue 是适配器

它们不是独立容器，是在 `deque` / `vector` 上套接口。`stack<T>` 默认 `deque<T>`，改成 `stack<T, vector<T>>` 往往更干净。适配器不提供迭代器——不能误打误撞遍历。要遍历就不要用适配器，直接用底层容器。`priority_queue` 的 `top` 是最高优先，`push`/`pop` O(log n)，底层 `vector` + heap。自定义比较器类型是 `priority_queue` 的一部分，lambda 要先 `decltype` 或写成函数对象 class。

`std::set` / `multiset` 和 `map` 同一棵树，只是不存 mapped value。元素即键，`const`，改元素等于改键，禁止。需要「有序且要改非键字段」用 `map` 或 `set` + `mutable` 成员（比较器不能看 mutable 那部分，否则树坏）。`unordered_set` 同理。

小整数键、密集 ID：`vector<T>` 按下标当字典，空槽用 `optional<T>` 或专门的空值。`map<int, T>` 在 ID 从 0 连续到 N 时是在用树模拟数组。选型表的「默认 vector」包含这一条。稀疏 ID、要删除中间键、键不可当开下标，才上哈希或树。

`unordered_map` 的 `rehash(n)` / `reserve(n)` 在已知最终元素数时先订桶，避免查找路径上 rehash 把迭代器废掉。迭代器稳定性：C++17 哈希表是结点式，元素引用在 insert 导致 rehash 后仍有效，**迭代器**仍废。代码里握着 `it` 边插边用，按会废处理。握着 `&map[k]` 当元素地址，rehash 后仍指向那个结点——这是和 `vector` 不同的点。不要把这条推广到「哈希表什么都不废」。

`equal_range` 在 `multimap` 上给出同键区间，区间在没 erase 这些结点时有效。`lower_bound` / `upper_bound` 是树的专长，哈希表没有有序边界（`unordered_multimap` 的 `equal_range` 只是同键桶内范围，无全序）。需要「>= k 的第一个」用 `map`，不要对哈希表排序键。

---
