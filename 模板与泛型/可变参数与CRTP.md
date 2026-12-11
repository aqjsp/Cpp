# 可变参数与 CRTP

> **一句话定位**：**可变参数模板**让函数接受任意个参数；**CRTP**让基类知道派生类是谁——前者解决「参数数量不定」，后者解决「编译期多态」。
> **前置**：[函数模板与类模板](函数模板与类模板.md)、[继承、多态与虚函数](../类与对象/继承、多态与虚函数.md)
> **读完你能**：读懂 `std::make_shared` 那层参数包，也能用 CRTP 把虚函数的开销去掉

---

## 一、参数包：`typename...` 和 `Args...`

```cpp
template <typename... Args>
void log(Args&&... args);      // Args 是类型包，args 是值包
```

三个基本操作：

```cpp
sizeof...(Args)                // 包里有多少个类型
sizeof...(args)                // 包里有多少个值
std::forward<Args>(args)...    // 逐个展开并转发
```

`sizeof...` 是**编译期常量**，里面的 `...` 是语法的一部分，不是省略号。

---

## 二、展开：从递归到折叠表达式

### C++11 的写法：递归 + 终止条件

```cpp
void print_all() { std::cout << "\n"; }        // 终止条件

template <typename T, typename... Rest>
void print_all(const T& first, const Rest&... rest) {
    std::cout << first << " ";
    print_all(rest...);                        // 递归，每次剥掉第一个
}
```

这个模式叫「头尾拆解」：`first` 是头，`rest...` 是尾。必须有一个**非模板的终止重载**，否则递归停不下来。

缺点：N 个参数会生成 N 个函数实例，编译慢、报错长。

### C++17 的写法：折叠表达式

```cpp
template <typename... Args>
void print_all(const Args&... args) {
    ((std::cout << args << " "), ...);         // 逗号折叠
    std::cout << "\n";
}
```

一行搞定，不递归。

### 四种折叠形式

设 `pack` 是 `a, b, c`，`op` 是某个二元运算符：

| 形式 | 展开结果 |
| --- | --- |
| `(pack op ...)` | `a op b op c` |
| `(... op pack)` | `a op b op c` |
| `(init op ... op pack)` | `init op a op b op c` |
| `(pack op ... op init)` | `a op b op c op init` |

左右两种写法在**结合律成立**时结果相同（`+`、`*`、`&&`、`\|\|`、`,`）；对 `-`、`/` 这种不满足结合律的运算符，方向会影响结果。

实际常用：

```cpp
template <typename... Ns>
auto sum(Ns... ns) { return (ns + ... + 0); }        // 带初始值 0，空包返回 0

template <typename... Ns>
bool all_positive(Ns... ns) { return ((ns > 0) && ...); }

template <typename... Ts>
void forward_all(Ts&&... ts) {
    (foo(std::forward<Ts>(ts)), ...);                // 依次调用，忽略返回值
}
```

**空包的处理**：`(ns + ...)` 在空包时是编译错误，必须写成 `(ns + ... + 0)` 给个初始值。`&&` 的初始值是 `true`，`||` 是 `false`，`,` 不需要。

---

## 三、包在类模板里的用法

```cpp
template <typename... Ts>
struct Tuple;

template <>
struct Tuple<> {};                       // 空包特化，递归终止

template <typename Head, typename... Tail>
struct Tuple<Head, Tail...> {            // 拆出第一个
    Head head;
    Tuple<Tail...> tail;
};
```

这是 `std::tuple` 的最简形态。真实的 `std::tuple` 用 EBO 优化空类型、用 `index_sequence` 做随机访问，但递归拆解的思路是一样的。

### `std::index_sequence`：按索引展开

```cpp
template <typename... Ts, size_t... Is>
void expand(const std::tuple<Ts...>& t, std::index_sequence<Is...>) {
    (std::cout << ... << std::get<Is>(t));     // 双层展开
}

template <typename... Ts>
void dump(const std::tuple<Ts...>& t) {
    expand(t, std::index_sequence_for<Ts...>{});
}
```

`std::index_sequence_for<Ts...>` 生成 `0,1,2,...` 的整数序列。两个包（类型包和索引包）**同时展开**，这是实现 `std::apply`、`std::make_unique` 这类工具的核心手法。

---

## 四、CRTP：基类拿派生类当模板参数

```cpp
template <typename Derived>
class Base {
public:
    void interface() {
        static_cast<Derived*>(this)->implementation();   // 编译期绑定
    }
};

class Impl : public Base<Impl> {
public:
    void implementation() { std::cout << "impl\n"; }
};
```

`Derived` 在编译期就确定了，`static_cast` 没有运行时开销，调用可以内联。

### 和虚函数的对比

| | 虚函数 | CRTP |
| --- | --- | --- |
| 绑定时机 | 运行期查 vtable | **编译期**直接调用 |
| 对象大小 | 每个对象多一个 vptr | **零额外开销** |
| 能否内联 | 通常不能 | **能** |
| 是否要求继承 | 是 | 是（但要写模板参数） |
| 能否异构容器存放 | ✅ `vector<unique_ptr<Base>>` | ❌ 每个派生类是不同类型 |
| 运行时替换实现 | ✅ | ❌ |

**结论**：需要运行时多态（比如插件、策略在配置里选）用虚函数；追求性能且类型在编译期已知，用 CRTP。

---

## 五、CRTP 的三种实用套路

### ① 注入通用接口

```cpp
template <typename Derived>
struct Comparable {
    bool operator!=(const Derived& other) const {
        return !(static_cast<const Derived*>(this)->operator==(other));
    }
    bool operator>(const Derived& other) const {
        return other < *static_cast<const Derived*>(this);
    }
};

class Version : public Comparable<Version> {
public:
    explicit Version(int v) : v_(v) {}
    bool operator==(const Version& o) const { return v_ == o.v_; }
    bool operator<(const Version& o) const { return v_ < o.v_; }
private:
    int v_;
};

// Version 自动获得 != 和 >
```

只写两个运算符，剩下的从 CRTP 基类白拿。

### ② 混入：给类加能力

```cpp
template <typename Derived>
struct NonCopyable {
    NonCopyable() = default;
    NonCopyable(const NonCopyable&) = delete;
    NonCopyable& operator=(const NonCopyable&) = delete;
};

class Socket : public NonCopyable<Socket> { };
// Socket s1; Socket s2 = s1;   // 编译错误
```

C++11 起可以直接写 `= delete`，不需要 CRTP 了。但 `boost::noncopyable` 就是这么实现的。

### ③ 静态计数

```cpp
template <typename Derived>
struct Counted {
    static int count;
    Counted() { ++count; }
    Counted(const Counted&) { ++count; }
    ~Counted() { --count; }
};

template <typename D> int Counted<D>::count = 0;

class A : public Counted<A> {};
class B : public Counted<B> {};

// A::count 和 B::count 是两个独立的静态变量
```

**这是虚函数做不到的**：虚函数的静态成员只有一份，CRTP 里的 `Derived` 让每个派生类拥有独立的基类实例。

`std::enable_shared_from_this<T>` 也是 CRTP——基类需要知道「派生类的 `shared_ptr` 类型」才能让 `shared_from_this()` 返回正确的类型。

---

## 六、CRTP 的两个坑

### ① 派生类在基类构造期间还不完整

```cpp
template <typename D>
struct Base {
    Base() { static_cast<D*>(this)->init(); }   // ❌ UB：D 还没构造完
};
```

构造期间访问派生类成员是未定义行为。要初始化就放到派生类构造里，或者提供一个 `start()` 让使用者显式调用。

这和 [构造与析构](../类与对象/构造与析构.md) 里「构造函数里不能 `shared_from_this`」是同一类问题。

### ② 不能放进异构容器

```cpp
std::vector<std::unique_ptr<Base<Impl>>> v;   // 每个派生类是不同的 Base<X>
```

`Base<A>` 和 `Base<B>` 是两个完全无关的类型。需要异构存储就只能回到虚函数，或者加一层类型擦除（`std::function` 式的接口）。

---

## 七、一份能跑的验证

```cpp
// variadic_crtp.cpp
// g++ -std=c++17 -O2 variadic_crtp.cpp -o variadic_crtp
#include <cstdio>
#include <string>
#include <tuple>
#include <utility>

// 折叠表达式
template <typename... Args>
void print_all(const Args&... args) {
    ((std::printf("%s ", std::to_string(args).c_str())), ...);
    std::printf("\n");
}

template <typename... Ns>
auto sum(Ns... ns) { return (ns + ... + 0); }

// index_sequence 展开 tuple
template <typename Tup, size_t... Is>
void dump_impl(const Tup& t, std::index_sequence<Is...>) {
    ((std::printf("[%zu]=%s ", Is, std::to_string(std::get<Is>(t)).c_str())), ...);
    std::printf("\n");
}

template <typename... Ts>
void dump(const std::tuple<Ts...>& t) {
    dump_impl(t, std::index_sequence_for<Ts...>{});
}

// CRTP
template <typename Derived>
struct Counted {
    static int count;
    Counted() { ++count; }
    Counted(const Counted&) { ++count; }
    ~Counted() { --count; }
};
template <typename D> int Counted<D>::count = 0;

struct A : Counted<A> {};
struct B : Counted<B> {};

int main() {
    print_all(1, 2.5, "three", 'x');
    std::printf("sum = %d\n", sum(1, 2, 3, 4));
    std::printf("sum() = %d\n", sum());

    dump(std::make_tuple(10, 2.5, std::string("hi")));

    { A a1, a2; B b1; std::printf("A.count=%d B.count=%d\n", A::count, B::count); }
    std::printf("after scope: A.count=%d B.count=%d\n", A::count, B::count);
}
```

最后两行输出会证明：`A` 和 `B` 的计数是**各自独立**的——这正是 CRTP 相对虚函数的独特价值。

---

## 八、检查清单

- [ ] `sizeof...(Args)` 是编译期常量
- [ ] 折叠表达式空包要有初始值（`&&` 用 `true`，`+` 用 `0`）
- [ ] 递归展开必须有非模板的终止重载
- [ ] `index_sequence` 用来按索引同时展开类型包和下标包
- [ ] CRTP 的 `static_cast` 只在派生类**完全构造之后**才安全
- [ ] CRTP 做不到异构容器，需要运行时多态还是得用虚函数
- [ ] CRTP 的核心价值：零开销 + 每个派生类独立的静态成员
