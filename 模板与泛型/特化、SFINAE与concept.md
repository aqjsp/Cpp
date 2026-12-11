# 特化、SFINAE 与 concept

> **一句话定位**：让同一个模板对不同类型走不同实现。三代写法：**特化**（改实现）→ **SFINAE**（改候选集）→ **concept**（改约束）。
> **前置**：[函数模板与类模板](函数模板与类模板.md)
> **读完你能**：看懂 `enable_if` 那一坨，也能用 concept 把它写清楚

---

## 一、全特化：给某个具体类型单独写

```cpp
template <typename T>
struct Printer {
    static void print(const T& v) { std::cout << v << "\n"; }
};

// 全特化：T 完全确定
template <>
struct Printer<bool> {
    static void print(bool v) { std::cout << (v ? "true" : "false") << "\n"; }
};
```

`Printer<int>` 用主模板，`Printer<bool>` 用特化版。

**全特化是「另起炉灶」**——它和主模板没有任何继承关系，完全是另一份代码。

### 函数模板可以全特化，但不能偏特化

```cpp
template <typename T> void f(T) { }        // 主模板

template <> void f<int>(int) { }           // ✅ 全特化

template <typename T> void f(T*) { }       // ❌ 这不是偏特化，是「另一个主模板」
```

上面第三行不是「对指针的偏特化」，而是**函数模板重载**——它和第一行是两个不同的模板，重载决议时一起参与。这在实践中通常就是你想要的效果，但语义上要清楚：**函数模板靠重载，类模板靠偏特化**。

---

## 二、偏特化：只约束一部分参数

类模板才有偏特化：

```cpp
template <typename T>
struct Storage {                       // 主模板
    T value;
    void dump() { std::cout << "generic\n"; }
};

template <typename T>
struct Storage<T*> {                   // 偏特化：指针
    T* ptr;
    void dump() { std::cout << "pointer\n"; }
};

template <typename T>
struct Storage<std::vector<T>> {       // 偏特化：vector
    std::vector<T> v;
    void dump() { std::cout << "vector of " << typeid(T).name() << "\n"; }
};

template <typename K, typename V>
struct Storage<std::pair<K, V>> {      // 偏特化：两个参数都约束
    std::pair<K, V> p;
    void dump() { std::cout << "pair\n"; }
};
```

**偏特化的匹配优先级**：越具体越优先。`Storage<int*>` 会选指针版而不是主模板。

### 常见的实战用法：类型萃取

```cpp
template <typename T>
struct is_pointer { static constexpr bool value = false; };

template <typename T>
struct is_pointer<T*> { static constexpr bool value = true; };

static_assert(is_pointer<int*>::value);
static_assert(!is_pointer<int>::value);
```

`std::is_pointer`、`std::remove_reference`、`std::decay` 全都是这个套路。

---

## 三、SFINAE：替换失败不是错误

SFINAE = **S**ubstitution **F**ailure **I**s **N**ot **A**n **E**rror。

规则：模板参数替换过程中如果产生了非法类型/表达式，**不报错，只是把这个候选从重载集里删掉**。

```cpp
template <typename T>
auto size_of(const T& c) -> decltype(c.size()) {    // 只有 c 有 size() 才成立
    return c.size();
}

template <typename T>
size_t size_of(const T&) {                           // 兜底
    return sizeof(T);
}
```

`size_of(std::vector<int>)` 时，第一个模板的 `decltype(c.size())` 合法 → 两个候选都在，但第一个更特化 → 选它。
`size_of(42)` 时，`decltype(c.size())` 非法 → 第一个被移除 → 只剩兜底版。

**关键点**：非法发生在**函数签名的替换阶段**，不是函数体。函数体里的错误照样是硬错误。

### `enable_if`：把条件塞进签名

```cpp
template <typename T,
          typename = std::enable_if_t<std::is_integral_v<T>>>
void only_int(T v) { /* 只有整数能进来 */ }

only_int(42);      // ✅
// only_int(3.14); // ❌ 没有匹配的重载
```

`std::enable_if_t<cond>` 在 `cond` 为假时**不存在这个类型** → 替换失败 → 该候选被移除。

### 更常见的形态：用返回类型做开关

```cpp
template <typename T>
std::enable_if_t<std::is_integral_v<T>, std::string>
describe(T) { return "integral"; }

template <typename T>
std::enable_if_t<std::is_floating_point_v<T>, std::string>
describe(T) { return "floating"; }
```

这是 C++11/14 时代的标准写法。缺点是：

- 返回类型被占用了，真正的返回类型要往后挤
- 报错信息极其难读（「no matching function」+ 一堆 `enable_if<false, ...>`）
- 两个重载的签名看起来几乎一样，改起来容易出错

---

## 四、`if constexpr`：能解决就别用 SFINAE

C++17 起，很多 SFINAE 场景可以换成编译期分支：

```cpp
template <typename T>
std::string describe(T) {
    if constexpr (std::is_integral_v<T>)      return "integral";
    else if constexpr (std::is_floating_point_v<T>) return "floating";
    else                                       return "other";
}
```

**和普通 `if` 的区别**：`if constexpr` 的条件为假时，那个分支**不会被实例化**。所以即使是依赖模板参数的非法代码，只要在没选中的分支里，也不会报错。

```cpp
template <typename T>
void dump(const T& v) {
    if constexpr (std::is_pointer_v<T>) {
        std::cout << *v;          // T 不是指针时，这一行不会被实例化
    } else {
        std::cout << v;
    }
}
```

用普通 `if` 就不行——两个分支都要能编译通过。

---

## 五、C++20 concept：把约束写成一句话

```cpp
template <typename T>
concept Integral = std::is_integral_v<T>;

template <typename T>
concept Sized = requires(T t) { t.size(); };      // 要求有 size()

template <Integral T>
std::string describe(T) { return "integral"; }

template <Sized T>
size_t len(const T& t) { return t.size(); }
```

三种等价写法：

```cpp
template <Integral T> void f(T);            // 简写
template <typename T> requires Integral<T> void f(T);
void f(Integral auto x);
```

### `requires` 表达式

```cpp
template <typename T>
concept Container = requires(T t, const T ct) {
    typename T::value_type;      // 要求有嵌套类型
    { t.size() } -> std::convertible_to<size_t>;    // 要求返回值可转 size_t
    { ct.begin() } -> std::input_iterator;          // 要求迭代器
};
```

四种要求：

| 写法 | 含义 |
| --- | --- |
| `typename T::x;` | 要求嵌套类型存在 |
| `t.foo();` | 要求表达式合法 |
| `{ expr } -> Concept;` | 要求表达式合法且返回值满足某个 concept |
| `requires Concept<T>;` | 要求嵌套约束成立 |

### concept 相比 SFINAE 的收益

| | SFINAE | concept |
| --- | --- | --- |
| 可读性 | 签名被 `enable_if` 糊住 | 约束独立命名 |
| 报错 | `no matching function` + 几十行 | `constraint not satisfied: 'Integral<T>'` + 哪条不满足 |
| 重载冲突 | 两个模板可能产生歧义 | concept 有**偏序**，更具体的自动优先 |
| 组合 | 嵌套 `enable_if` | `Integral<T> && Sized<T>` |

第三条尤其重要：

```cpp
template <typename T> void f(T);              // ① 无约束
template <Integral T> void f(T);              // ② 约束更强

f(42);      // 选 ②：约束更具体的优先，不歧义
```

SFINAE 时代要手动保证两个 `enable_if` 条件互斥，否则直接报歧义。

---

## 六、三者怎么选

```
需要「对某个具体类型换实现」   → 特化
需要「根据类型是否满足某条件选重载」→ concept（C++20）/ if constexpr（C++17）
需要在函数体里根据类型分支     → if constexpr
维护 C++14 代码             → 只能 enable_if
```

**新代码不要再用 `enable_if` 写新东西**——除非要支持 C++17 及以前的编译器。

---

## 七、一份能跑的验证

```cpp
// constraint_demo.cpp
// g++ -std=c++20 -O2 constraint_demo.cpp -o constraint_demo
#include <concepts>
#include <cstdio>
#include <string>
#include <type_traits>
#include <vector>

// 特化
template <typename T> struct Kind { static constexpr const char* v = "generic"; };
template <>           struct Kind<int> { static constexpr const char* v = "int"; };
template <typename T> struct Kind<T*>  { static constexpr const char* v = "pointer"; };

// if constexpr
template <typename T>
const char* describe(T) {
    if constexpr (std::is_integral_v<T>)           return "integral";
    else if constexpr (std::is_floating_point_v<T>) return "floating";
    else                                            return "other";
}

// concept
template <typename T>
concept Sized = requires(const T& t) { { t.size() } -> std::convertible_to<size_t>; };

template <Sized T>
size_t len(const T& t) { return t.size(); }

int main() {
    std::printf("Kind<int>   = %s\n", Kind<int>::v);
    std::printf("Kind<int*>  = %s\n", Kind<int*>::v);
    std::printf("Kind<double>= %s\n", Kind<double>::v);

    std::printf("describe(42)    = %s\n", describe(42));
    std::printf("describe(3.14)  = %s\n", describe(3.14));
    std::printf("describe(\"hi\") = %s\n", describe("hi"));

    std::vector<int> v{1, 2, 3};
    std::string s = "hello";
    std::printf("len(vector) = %zu   len(string) = %zu\n", len(v), len(s));
    // std::printf("%zu\n", len(42));   // 编译错误：int 不满足 Sized
}
```

把最后一行注释掉，编译就能过——这一行就是 concept 的拦截点。

---

## 八、检查清单

- [ ] 类模板才有偏特化，函数模板只能重载
- [ ] 全特化是「另起炉灶」，和主模板无继承关系
- [ ] SFINAE 只作用于**签名替换**，函数体里的错误照样是硬错误
- [ ] C++17 能用 `if constexpr` 就别用 `enable_if`
- [ ] C++20 新代码用 concept，报错可读、重载有偏序
- [ ] `requires` 表达式可以检查嵌套类型、表达式、返回值、嵌套约束
