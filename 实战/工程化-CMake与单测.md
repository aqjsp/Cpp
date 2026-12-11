# 工程化：CMake 与单元测试

> **一句话定位**：让「编译这个世界」从「我记得那串 g++ 参数」变成一条 `cmake --build build`，并且让改动有东西替你验证。
> **前置**：[编译、链接与调试](../环境/编译、链接与调试.md)
> **读完你能**：给一个多文件 C++ 项目配上 CMake、Debug/Release、sanitizer 和最小可用的单元测试
> **配套文件**：`CMakeLists.txt`（19 行）

---

## 一、为什么不能一直手敲 g++

单文件时：

```bash
g++ -std=c++17 -O2 main.cpp -o app
```

三个文件还可以忍。到「十个源文件 + 两个第三方库 + 三套编译选项 + 需要跑测试」的时候，手敲就变成：

- 参数记不住，靠翻历史命令
- 改一个头文件不知道谁需要重编
- 换台机器全是路径问题

CMake 的价值不是「帮你敲 g++」，而是**描述依赖关系**，让增量编译和跨平台成为默认行为。

---

## 二、这份 CMakeLists 逐行看

```cmake
cmake_minimum_required(VERSION 3.14)
project(CppCoreComponents CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include_directories(src)

add_executable(cpp_suite
    src/main.cpp
)

if (MSVC)
    target_compile_options(cpp_suite PRIVATE /W4)
else()
    target_compile_options(cpp_suite PRIVATE -Wall -Wextra -pedantic)
endif()
```

**`cmake_minimum_required(VERSION 3.14)`**

不是越大越好。3.14 是分水岭：这个版本起 `FindPython`、`target_link_options` 等现代用法才稳定。写太高会限制别人的 CMake 版本。

**`project(... CXX)`**

指定语言，跳过 C 和 Fortran 的探测，配置阶段能快一点。

**`CMAKE_CXX_STANDARD_REQUIRED ON`**

少了这一行，编译器不支持 C++17 时会**静默降级**到 C++14，然后你在一堆莫名其妙的报错里找原因。

**`include_directories(src)`**

把 `src/` 加进头文件搜索路径，这样 `#include "concurrency/thread_pool.hpp"` 能找到。

> 现代写法是 `target_include_directories`（只对目标生效），避免污染全局。单目标时两者等价，多目标时差别很大——见第五节。

**`target_compile_options(... PRIVATE ...)`**

`PRIVATE` 表示「只用于编译这个目标，不传给依赖它的目标」。还有 `PUBLIC`（自己用也给依赖者用）和 `INTERFACE`（自己不用，只给依赖者用）。

---

## 三、Debug / Release 与 sanitizer

CMake 默认有四种构建类型：`Debug`、`Release`、`RelWithDebInfo`、`MinSizeRel`。切换靠 `-DCMAKE_BUILD_TYPE`：

```bash
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug
cmake -S . -B build-rel   -DCMAKE_BUILD_TYPE=Release
cmake --build build-debug -j
```

**为什么一定要分开目录**：CMake 会缓存配置（`CMakeCache.txt`），同一个目录改构建类型不会重新生成编译参数——这是新手最常踩的坑。

### 加 sanitizer

```cmake
option(SANITIZE "Enable sanitizers" OFF)

if (SANITIZE)
    target_compile_options(cpp_suite PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
    target_link_options(cpp_suite PRIVATE -fsanitize=address,undefined)
endif()
```

```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DSANITIZE=ON
cmake --build build-asan -j && ./build-asan/cpp_suite
```

ASan 抓越界、UAF、double free；UBSan 抓有符号溢出、空指针解引用、非法移位。**这两个开着跑一遍测试，能挡掉大部分内存类 bug**。

线程相关的用 TSan（`-fsanitize=thread`），注意它与 ASan **不能同时开**——两个都要就得分两次构建。

---

## 四、单元测试：不引入第三方库的最小方案

`src/` 下 9 个组件目前**没有任何测试**。这在「能跑」和「可靠」之间差着一整道坎。

不想引 GoogleTest 的话，40 行就能搭一个够用的：

```cpp
// tests/tiny_test.hpp
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace tiny {

inline std::vector<std::pair<std::string, std::function<void()>>>& registry() {
    static std::vector<std::pair<std::string, std::function<void()>>> r;
    return r;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) {
        registry().emplace_back(name, std::move(fn));
    }
};

} // namespace tiny

#define TEST(name)                                                     \
    static void name();                                                \
    static tiny::Registrar reg_##name(#name, name);                    \
    static void name()

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            throw std::runtime_error("check failed");                  \
        }                                                              \
    } while (0)

inline int run_all() {
    int failed = 0;
    for (auto& [name, fn] : tiny::registry()) {
        try {
            fn();
            std::printf("[ OK ] %s\n", name.c_str());
        } catch (const std::exception& e) {
            std::printf("[FAIL] %s  (%s)\n", name.c_str(), e.what());
            ++failed;
        }
    }
    std::printf("\n%d cases, %d failed\n", (int)tiny::registry().size(), failed);
    return failed ? 1 : 0;
}
```

写用例：

```cpp
// tests/test_thread_pool.cpp
#include "tiny_test.hpp"
#include "concurrency/thread_pool.hpp"
#include <atomic>

TEST(pool_runs_all_tasks) {
    std::atomic<int> n{0};
    {
        aq::ThreadPool pool(4);
        for (int i = 0; i < 1000; ++i) pool.enqueue([&] { n.fetch_add(1); });
    }
    CHECK(n.load() == 1000);
}

TEST(pool_propagates_exception) {
    aq::ThreadPool pool(2);
    auto f = pool.enqueue([]() -> int { throw std::runtime_error("boom"); });
    bool caught = false;
    try { f.get(); } catch (const std::runtime_error&) { caught = true; }
    CHECK(caught);
}

TEST(pool_rejects_enqueue_after_stop) {
    aq::ThreadPool pool(1);
    // 析构之后再 enqueue 属于 UB，这里只测「析构能正常 join」
    // 真正的 stop 后 enqueue 要用一个能提前 stop 的接口，当前实现没有暴露
}
```

CMake 里加一个测试目标：

```cmake
enable_testing()

add_executable(cpp_tests
    tests/test_main.cpp
    tests/test_thread_pool.cpp
)
target_include_directories(cpp_tests PRIVATE src tests)
target_link_libraries(cpp_tests PRIVATE pthread)
add_test(NAME cpp_tests COMMAND cpp_tests)
```

```bash
cmake --build build -j && ctest --test-dir build --output-on-failure
```

---

## 五、要扩展时，改成 target 驱动

当前写法有个隐患：`include_directories` 是**全局**的。一旦加第二个可执行文件（比如测试），它也会继承这些路径——通常不是问题，但目录一多就会互相污染。

现代写法是每个 target 自己声明依赖：

```cmake
add_library(aq_core INTERFACE)
target_include_directories(aq_core INTERFACE src)
target_compile_features(aq_core INTERFACE cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(aq_core INTERFACE Threads::Threads)

add_executable(cpp_suite src/main.cpp)
target_link_libraries(cpp_suite PRIVATE aq_core)

add_executable(cpp_tests tests/test_main.cpp tests/test_thread_pool.cpp)
target_link_libraries(cpp_tests PRIVATE aq_core)
```

`INTERFACE` 库不产生任何编译产物，只承载「头文件路径 + 编译特性 + 依赖库」这三样信息。所有使用者自动获得，不需要重复声明。

### 平台相关代码

`epoll_server.hpp` 里有 `#if defined(__linux__)`。想让它只在 Linux 上参与编译：

```cmake
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(cpp_tests PRIVATE tests/test_epoll.cpp)
endif()
```

---

## 六、当前工程缺的三样东西

1. **没有测试**。9 个组件全靠 `main.cpp` 手工跑一遍看输出——改动之后没有任何自动校验。
2. **没有 CI**。本地能过不等于换台机器能过（编译器版本、标准库实现都会变）。
3. **没有 sanitizer 配置**。`memory_pool` 里那些「重复释放会成环」的坑，恰恰是 ASan 最擅长抓的。

补齐顺序建议：**先加测试**（能复现 bug 才有意义）→ 再加 ASan 构建 → 最后接 CI。

---

## 七、一份完整可用的 CMakeLists

把上面所有东西合起来：

```cmake
cmake_minimum_required(VERSION 3.14)
project(CppCoreComponents LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # 给 clangd / IDE 用

option(SANITIZE "Enable ASan + UBSan" OFF)
option(BUILD_TESTS "Build unit tests" ON)

find_package(Threads REQUIRED)

add_library(aq_core INTERFACE)
target_include_directories(aq_core INTERFACE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(aq_core INTERFACE Threads::Threads)

add_executable(cpp_suite src/main.cpp)
target_link_libraries(cpp_suite PRIVATE aq_core)

if (BUILD_TESTS)
    enable_testing()
    add_executable(cpp_tests
        tests/test_main.cpp
        tests/test_thread_pool.cpp
        tests/test_lru_cache.cpp
    )
    target_link_libraries(cpp_tests PRIVATE aq_core)
    add_test(NAME cpp_tests COMMAND cpp_tests)
endif()

if (MSVC)
    target_compile_options(aq_core INTERFACE /W4)
else()
    target_compile_options(aq_core INTERFACE -Wall -Wextra -pedantic)
endif()

if (SANITIZE)
    foreach (t cpp_suite cpp_tests)
        if (TARGET ${t})
            target_compile_options(${t} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
            target_link_options(${t} PRIVATE -fsanitize=address,undefined)
        endif()
    endforeach()
endif()
```

日常三条命令：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

---

## 八、检查清单

- [ ] `CMAKE_CXX_STANDARD_REQUIRED ON`，别让编译器静默降级
- [ ] Debug / Release 用**不同的构建目录**
- [ ] sanitizer 单独一个构建目录（ASan 和 TSan 不能同时开）
- [ ] 用 `target_include_directories` 而不是全局 `include_directories`
- [ ] 平台相关源文件用 `if (CMAKE_SYSTEM_NAME ...)` 隔离
- [ ] 每个组件至少有一个测试用例，跑在 `ctest` 下
- [ ] `CMAKE_EXPORT_COMPILE_COMMANDS ON`，让 IDE 能补全
