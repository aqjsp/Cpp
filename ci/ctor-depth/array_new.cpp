#include <cstdio>
#include <cstdlib>
#include <new>

struct D {
    static int n;
    int id;
    D() : id(++n) { std::printf("ctor %d\n", id); }
    ~D() { std::printf("dtor %d\n", id); }

    static void* operator new[](std::size_t n) {
        std::printf("operator new[] size=%zu\n", n);
        return std::malloc(n);
    }
    static void operator delete[](void* p) {
        std::printf("operator delete[]\n");
        std::free(p);
    }
};

int D::n = 0;

int main() {
    std::printf("sizeof(D)=%zu\n", sizeof(D));
    D* p = new D[3];
    delete[] p;
}
