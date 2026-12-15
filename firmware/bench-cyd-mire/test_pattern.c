#include <assert.h>
#include "main/pattern.h"
int main(void) {
    for (int x=0;x<320;x++) {
        assert(pixel(x,0)==0xffff && pixel(x,239)==0xffff);
        assert(pixel(x,50)==(x<2 || x>=318 ? 0xffff : x<107 ? 0xf800 : x<213 ? 0x07e0 : 0x001f));
    }
    assert(pixel(8,8)==0xffff && pixel(25,8)==0xf800 && pixel(311,8)==0x001f);
    const char *rows[]={"##. #.# ##.","#.# #.# #.#","##. #.# ##.","#.# #.# #.#","#.# .#. ##."};
    for(int y=0;y<5;y++) for(int b=0;b<3;b++) for(int x=0;x<3;x++)
        assert((pixel(45+106*b+6*x,108+6*y)==0)==(rows[y][4*b+x]=='#'));
}