#pragma once
inline int os_get_random(unsigned char* buf,size_t len) {
    static uint64_t counter=100;
    ++counter;
    assert(len==sizeof counter);
    std::memcpy(buf,&counter,len);
    return 0;
}