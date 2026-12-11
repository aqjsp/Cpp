# epoll 服务器

> **一句话定位**：用一个 `epoll_wait` 代替「每连接一线程」，把「等哪些 fd 有数据」交给内核，单线程就能扛住上万连接。
> **前置**：[线程与同步原语](../并发/线程与同步原语.md)、[原子与内存序](../并发/原子与内存序.md)
> **读完你能**：说清 LT 与 ET 的区别、ET 为什么必须配非阻塞、以及这份实现缺了什么才敢上生产
> **配套代码**：`src/network/epoll_server.hpp`（124 行，Linux Only，可编译）

---

## 一、为什么是 epoll

三种多路复用的对比：

| | `select` | `poll` | `epoll` |
| --- | --- | --- | --- |
| 每次调用要传的集合 | 全量 fd_set | 全量数组 | **一次注册，之后只传内核句柄** |
| 内核如何找就绪 fd | 遍历全部 | 遍历全部 | **回调驱动，直接给你就绪列表** |
| 复杂度 | O(n) | O(n) | **O(就绪数)** |
| fd 上限 | FD_SETSIZE（通常 1024） | 无 | 无 |

连接数上千之后，`select`/`poll` 每次调用都要把整个集合从用户态拷到内核态、再遍历一遍——**CPU 花在「问哪些就绪」而不是「处理就绪的」**。epoll 把这一步交给内核的回调。

---

## 二、三个系统调用

```cpp
epoll_create1(0);                        // 建一个 epoll 实例，返回句柄
epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev); // 注册/修改/删除关注的 fd
epoll_wait(epfd, events, max, timeout);  // 等，返回就绪的 fd 数组
```

关键在于**注册一次，长期有效**。`epoll_wait` 返回的 `events` 里只有就绪的 fd，不需要每次传全量集合，也不需要遍历全部。

---

## 三、初始化：监听 socket + 注册

```cpp
listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);

int opt = 1;
setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

set_nonblocking(listen_fd_);            // ①

sockaddr_in addr{};
addr.sin_family = AF_INET;
addr.sin_addr.s_addr = INADDR_ANY;
addr.sin_port = htons(port_);

bind(listen_fd_, (sockaddr*)&addr, sizeof(addr));
listen(listen_fd_, 128);                // ②

epoll_event event{};
event.events = EPOLLIN | EPOLLET;       // ③
event.data.fd = listen_fd_;
epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, listen_fd_, &event);
```

**① 监听 fd 也要非阻塞**

很多人只给 client fd 设非阻塞，忘了 listen fd。`handle_accept` 里那个 `while(true)` 依赖 `accept` 返回 `EAGAIN` 来退出——如果 listen fd 是阻塞的，这个循环会**卡死在 accept 上**，整个事件循环停摆。

**② `listen` 的 backlog 不是「最大连接数」**

128 是**已完成三次握手、等待 accept 的队列长度**。超过这个数，新连接会被丢弃或收到 RST。真正能撑多少连接取决于 fd 上限（`ulimit -n`）。

**③ `EPOLLET` 是边缘触发**

| 模式 | 通知时机 | 要求 |
| --- | --- | --- |
| LT（水平触发，默认） | 只要缓冲区还有数据就一直通知 | 可以不读完 |
| **ET（边缘触发）** | **只在状态变化时通知一次** | **必须一次读到 `EAGAIN`** |

ET 效率更高（减少 epoll_wait 返回次数），但代价是：**必须配合非阻塞 fd，且必须循环读到 `EAGAIN`**。否则剩下的数据永远不会再触发通知，连接就「卡住」了。

---

## 四、事件循环

```cpp
void run() {
    while (true) {
        int n = epoll_wait(epoll_fd_, events_.data(), max_events_, -1);
        for (int i = 0; i < n; ++i) {
            if (events_[i].data.fd == listen_fd_) {
                handle_accept();
            } else {
                handle_read(events_[i].data.fd);
            }
        }
    }
}
```

用 `data.fd` 区分「监听 fd」和「client fd」。生产实现通常用 `data.ptr` 指向一个连接对象，因为 `fd` 会被复用（关闭后新连接可能拿到同一个 fd 号）。

---

## 五、accept：ET 模式下必须循环

```cpp
void handle_accept() {
    while (true) {
        int client_fd = accept(listen_fd_, (sockaddr*)&client_addr, &len);
        if (client_fd < 0) break;        // EAGAIN：没有更多连接了

        set_nonblocking(client_fd);
        epoll_event event{};
        event.events = EPOLLIN | EPOLLET;
        event.data.fd = client_fd;
        epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, client_fd, &event);
    }
}
```

ET 模式下，监听 fd 只会在**「从无连接变为有连接」**时通知一次。如果只 `accept` 一个就返回，同一时刻到达的其余连接就要等下一条新连接到来才被处理——**可能永远等不到**。

所以必须循环到 `accept` 返回 `-1` + `errno == EAGAIN`。

---

## 六、读写：同样必须读到 EAGAIN

```cpp
void handle_read(int fd) {
    char buf[1024];
    while (true) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno != EAGAIN) {          // 真错误
                close(fd);
                epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, nullptr);
            }
            break;                          // EAGAIN：读完了，正常退出
        } else if (n == 0) {                // 对端关闭
            close(fd);
            break;
        }
        write(fd, buf, n);                  // 简单回显
    }
}
```

三条分支对应三件事：

- `n > 0`：读到数据，继续读（ET 要求读到没数据为止）
- `n == 0`：对端 `close`，本端也要关
- `n < 0`：`EAGAIN` 是「暂时没数据」，其他是错误

`close(fd)` 会自动把 fd 从 epoll 集合里移除，所以 `n == 0` 那条分支不需要显式 `EPOLL_CTL_DEL`。

---

## 七、这份实现的五个缺口

教学骨架，不是生产代码。缺的东西按重要性排：

### ① `write` 可能丢数据

```cpp
write(fd, buf, n);   // 返回值没检查
```

fd 是非阻塞的，**发送缓冲区满时 `write` 返回 `-1` + `EAGAIN`，数据直接丢了**。也可能只写入一部分（返回 `< n`）。

生产实现必须给每个连接配一个写缓冲区：

```
收到数据 → 处理 → 结果追加到写缓冲 → 尝试 flush
   flush 遇到 EAGAIN → 注册 EPOLLOUT，等可写事件再继续
```

这是「非阻塞 + ET」下最容易被忽略、也最容易出线上事故的地方。

### ② 只处理了 `EPOLLIN`

```cpp
event.events = EPOLLIN | EPOLLET;
```

没有关注 `EPOLLERR`、`EPOLLHUP`、`EPOLLRDHUP`。对端异常断开（RST）时，`read` 会返回 `-1` + 非 `EAGAIN`，恰好能被兜住；但注册 `EPOLLRDHUP` 能更早发现「对端半关闭」。

### ③ 没处理 `EINTR`

```cpp
ssize_t n = read(fd, buf, sizeof(buf));
if (n < 0) {
    if (errno != EAGAIN) { close(fd); ... }   // 信号中断也会走这里，连接被误关
```

`read` 被信号打断时返回 `-1` + `EINTR`。正确写法是 `if (errno == EINTR) continue;`。

### ④ 单线程 + 单 epoll

所有 fd 在一个线程里处理，CPU 只能用一个核。生产实现要么多线程 `accept`（`SO_REUSEPORT` 或 `EPOLLEXCLUSIVE`），要么一主多从（每个线程一个 epoll）。

### ⑤ 没有优雅退出

`run()` 是 `while (true)`，只靠进程被杀。至少要有 `volatile sig_atomic_t` 或 `eventfd` 来中断循环。

---

## 八、一份能跑的测试

```cpp
// epoll_demo.cpp
// g++ -std=c++17 -O2 epoll_demo.cpp -I.. -o epoll_demo
#include "network/epoll_server.hpp"

int main() {
    aq::EpollServer server(9000);
    server.run();       // Ctrl-C 退出
}
```

测试用 `nc` 就够：

```bash
./epoll_demo &

# 回显测试
echo "hello" | nc 127.0.0.1 9000

# 并发连接：开 1000 个连接各发一条，看是否都能回
seq 1 1000 | xargs -P 100 -I{} sh -c 'echo "msg-{}" | nc -q1 127.0.0.1 9000' | sort -u | wc -l
```

第 3 条如果没有输出 1000，说明 ET 模式下有没读完的数据，或者 accept 循环有问题。

---

## 九、从骨架到生产还差什么

按投入产出排序：

1. **写缓冲区 + `EPOLLOUT`**（必做，否则丢数据）
2. **`EINTR` 处理**（必做，一行）
3. **`data.ptr` 指向连接对象**，而不是 `data.fd`（fd 会复用）
4. **多线程**：主线程 accept，分发给若干 worker epoll
5. **连接生命周期管理**：超时、心跳、主动关闭
6. **协议解析**：粘包/半包处理（这是另一个话题，见 [网络编程](https://notes.kamacoder.com/network/) 专栏）

---

## 十、检查清单

- [ ] 监听 fd 和 client fd 都设了非阻塞
- [ ] ET 模式下 `accept` 循环到 `EAGAIN`
- [ ] ET 模式下 `read` 循环到 `EAGAIN`
- [ ] `write` 检查返回值和 `EAGAIN`（否则丢数据）
- [ ] 处理 `EINTR`
- [ ] `SO_REUSEADDR` 避免重启时 `Address already in use`
- [ ] 知道 `listen` 的 backlog 不是最大连接数
