#include "../windows/photo.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    FILE *file=fopen("build/sample.webp","rb");
    assert(file);
    fseek(file,0,SEEK_END);
    long len=ftell(file);
    assert(len>12);
    rewind(file);
    uint8_t *data=malloc(len);
    assert(data && fread(data,1,len,file)==(size_t)len);
    fclose(file);
    Photo p={0};
    assert(!decodeWebP(data,11,200,&p));
    assert(decodeWebP(data,len,200,&p));
    assert(p.width==800 && p.height==600 && p.w==200 && p.h==150);
    assert(p.bytes[2]>p.bytes[0] && abs(p.bytes[3]-153)<2 && p.bytes[2]<=p.bytes[3]);
    free(p.bytes);
    assert(decodeWebP(data,len,-800,&p) && p.w==800 && p.h==600);
    free(p.bytes); free(data);
    puts("Windows WebP fallback tests passed");
}
