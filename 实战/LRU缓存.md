# LRU 缓存

> **一句话定位**：用「哈希表 + 双向链表」把 `get`/`put` 都做到 O(1)，淘汰规则是「最久未使用的先走」。
> **前置**：[哈希与无序容器](../标准库/哈希与无序容器.md)、[可调用对象与 lambda](../标准库/可调用对象与lambda.md)
> **读完你能**：手写一个正确的 LRU，并说清它在高并发下为什么会被一把锁拖死
> **配套代码**：`src/structures/lru_cache.hpp`（90 行，可编译）

---

## 一、为什么是「哈希表 + 双向链表」

只用一个结构做不到 O(1)：

| 只用 | 查找 | 更新「最近使用」顺序 | 淘汰最旧 |
| --- | --- | --- | --- |
| `unordered_map` | O(1) | 无序，做不到 | 做不到 |
| `list` | O(n) | O(1)（挪到头部） | O(1)（摘尾巴） |

组合起来各取所长：

- **`unordered_map<Key, list::iterator>`**：O(1) 找到节点在链表里的位置
- **`list<pair<Key,Value>>`**：头部是最近使用，尾部是最久未使用

```
map:  key ──→ iterator ──┐
                          ↓
list: [最近] A ⇄ B ⇄ C ⇄ D [最久]
       ↑head                ↑tail
       命中的挪到这里        满了从这里淘汰
```

关键点：**map 里存的是迭代器，不是值**。`std::list` 的迭代器在 `splice` 之后仍然有效（节点没搬家，只是指针换了），所以挪动顺序不需要更新 map。

这是 `std::list` 相对 `std::vector` 的核心优势——**插入删除不失效其他迭代器**。

---

## 二、`get`：命中就挪到头部

```cpp
std::optional<Value> get(const Key& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = map_.find(key);
    if (it == map_.end()) {
        return std::nullopt;
    }
    list_.splice(list_.begin(), list_, it->second);   // 挪到头部，O(1)
    return it->second->second;
}
```

`splice` 是这里的关键：

```cpp
list_.splice(pos, other_list, it);   // 把 it 指向的节点摘下来，插到 pos 之前
```

它只改几个指针，**不拷贝元素、不重新分配**。迭代器 `it->second` 挪完之后仍然指向同一个节点，所以 map 不用动。

如果用 `erase` + `push_front` 实现：

```cpp
// 错误做法：迭代器会失效，map 里的记录全废
auto kv = *it->second;
list_.erase(it->second);
list_.push_front(kv);
map_[key] = list_.begin();
```

代价是两次内存操作 + map 更新，而且中间一旦抛异常，缓存就处于不一致状态。

> **`get` 为什么不是 `const`**：LRU 的「读」会改变内部顺序。这是 LRU 的语义决定的，不是实现缺陷。`mutable` 也救不了——它改变的是可观察的淘汰顺序。

---

## 三、`put`：更新 / 插入 / 淘汰

```cpp
void put(const Key& key, const Value& value) {
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = map_.find(key);
    if (it != map_.end()) {
        it->second->second = value;                      // ① 更新值
        list_.splice(list_.begin(), list_, it->second);  // ② 挪到头部
        return;
    }

    if (list_.size() >= capacity_) {                     // ③ 淘汰
        auto& last = list_.back();
        map_.erase(last.first);                          // 先删 map
        list_.pop_back();                                // 再删链表
    }

    list_.emplace_front(key, value);                     // ④ 插到头部
    map_[key] = list_.begin();                           // ⑤ 记录位置
}
```

三个顺序问题：

**③ 淘汰时先 `map_.erase` 再 `pop_back`**

反过来的话，`list_.pop_back()` 之后 `last` 已经析构，`last.first` 是悬垂引用——UB。

**④⑤ 先插链表再记 map**

如果反过来，中间抛异常（`map_` 插入失败）会留下一个「在 map 里但不在链表里」的键，后续 `get` 拿到无效迭代器。

**② 更新已存在的键也要挪到头部**

这是最容易漏的一步。很多实现只更新了值，忘了 LRU 的语义是「**访问**就刷新」，写也算访问。

---

## 四、这份实现的三个真实局限

### ① `get` 返回的是值拷贝

```cpp
std::optional<Value> get(const Key& key);   // 返回 Value 的副本
```

`Value` 是大对象时（比如 `std::string` 存了几 KB），每次命中都要拷一份。生产实现通常返回 `const Value*` 或 `shared_ptr<const Value>`，配合「值不可变」的约定。

### ② 一把大锁，读也互斥

```cpp
std::lock_guard<std::mutex> lock(mutex_);   // get 也要加锁
```

因为 `get` 要改链表顺序，所以读操作也被串行化了。**读多写少的场景下，这把锁就是瓶颈**。

正解是**分片（sharding）**：

```cpp
// 按 key 的哈希取模，分到 N 个独立的 LRU 实例上
std::vector<std::unique_ptr<LRUCache>> shards_;
size_t idx = std::hash<Key>{}(key) % shards_.size();
```

每个分片一把锁，锁竞争降到 1/N。代价是「全局容量」变成「每分片容量」，淘汰不再全局最优。这是绝大多数生产缓存的做法。

### ③ 没有过期时间

只有「容量」这一个淘汰维度。要支持 TTL，得在节点里存时间戳，并在 `get` 时检查——或者用独立的定时轮清理。

---

## 五、一份能跑的测试

```cpp
// lru_demo.cpp
// g++ -std=c++17 -O2 -pthread lru_demo.cpp -I.. -o lru_demo
#include "structures/lru_cache.hpp"
#include <iostream>
#include <thread>
#include <vector>

int main() {
    aq::LRUCache<int, std::string> cache(3);

    cache.put(1, "one");
    cache.put(2, "two");
    cache.put(3, "three");
    std::cout << "1 = " << *cache.get(1) << "\n";     // one，同时 1 变成最近使用

    cache.put(4, "four");                             // 容量 3，淘汰最久未用的 2
    std::cout << "2 evicted? " << !cache.get(2).has_value() << "\n";   // 1
    std::cout << "3 alive?   " << cache.get(3).has_value() << "\n";    // 1

    // 并发压测：多线程读写，验证不崩、不丢
    {
        aq::LRUCache<int, int> c(1024);
        std::vector<std::thread> ts;
        for (int t = 0; t < 8; ++t) {
            ts.emplace_back([&c, t] {
                for (int i = 0; i < 20000; ++i) {
                    int k = (i * 7 + t) % 2048;
                    if (i % 3 == 0) c.put(k, i);
                    else            c.get(k);
                }
            });
        }
        for (auto& th : ts) th.join();
        std::cout << "final size = " << c.size() << " (<= 1024)\n";
    }
}
```

第二段跑在 TSan 下才有意义：

```bash
g++ -std=c++17 -O1 -g -fsanitize=thread -pthread lru_demo.cpp -I.. -o lru_tsan && ./lru_tsan
```

---

## 六、面试里会追问的三件事

**Q1：为什么不用 `vector` 存链表？**
`vector` 插入删除会失效迭代器，而 map 里存着迭代器。用 `vector` 就得存下标，但中间删除还是 O(n)。

**Q2：`list` 和 `forward_list` 选哪个？**
必须双向。淘汰要从尾部摘，`forward_list` 只有单向，摘尾巴是 O(n)。

**Q3：怎么支持并发？**
分片（推荐）、读写锁（读操作其实也要写，锁不上）、或者无锁 —— 后者基本不可行，因为要同时原子地更新两个结构。

---

## 七、检查清单

- [ ] map 里存 `list` 的**迭代器**，不存值
- [ ] 挪动顺序用 `splice`，不要 `erase` + `push_front`
- [ ] `get` 不是 `const`（它改顺序）
- [ ] `put` 更新已有键时也要挪到头部
- [ ] 淘汰时先 `map_.erase` 再 `pop_back`
- [ ] 插入时先 `emplace_front` 再记 map
- [ ] 知道一把大锁在高并发下是瓶颈，必要时分片
