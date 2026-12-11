#include <cstdio>
#include <cstdlib>

struct A {
    ~A() { std::printf("~A()\n"); }
};

A global;

int main() {
    A local;
    std::printf("before exit\n");
    std::exit(0);
}
