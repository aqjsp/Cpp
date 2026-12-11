#include <cstdio>

struct B {
    B() { std::printf("B()\n"); }
    ~B() { std::printf("~B()\n"); }
};

struct M1 {
    M1() { std::printf("M1()\n"); }
    ~M1() { std::printf("~M1()\n"); }
};

struct M2 {
    M2() {
        std::printf("M2()\n");
        throw 2;
    }
    ~M2() { std::printf("~M2()\n"); }
};

struct D : B {
    M1 m1;
    M2 m2;
    D() { std::printf("D()\n"); }
    ~D() { std::printf("~D()\n"); }
};

int main() {
    try {
        D d;
    } catch (int) {
        std::printf("catch int\n");
    }
}
