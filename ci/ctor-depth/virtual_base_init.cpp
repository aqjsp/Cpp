#include <cstdio>

struct V {
    explicit V(int x) { std::printf("V(%d)\n", x); }
    ~V() { std::printf("~V()\n"); }
};

struct A : virtual V {
    A() : V(1) { std::printf("A()\n"); }
    ~A() { std::printf("~A()\n"); }
};

struct B : virtual V {
    B() : V(2) { std::printf("B()\n"); }
    ~B() { std::printf("~B()\n"); }
};

struct D : A, B {
    D() : V(3) { std::printf("D()\n"); }
    ~D() { std::printf("~D()\n"); }
};

int main() {
    D d;
}
