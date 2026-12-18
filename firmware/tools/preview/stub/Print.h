#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
class Print {
public:
    virtual ~Print() = default;
    virtual size_t write(uint8_t) = 0;
    virtual size_t write(const uint8_t* b, size_t n) {
        size_t k = 0;
        while (n--) k += write(*b++);
        return k;
    }
    size_t write(const char* s) { return write(reinterpret_cast<const uint8_t*>(s), std::strlen(s)); }
    size_t print(const char* s) { return write(s); }
};
