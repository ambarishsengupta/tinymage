#include "folder.h"
#include <shlwapi.h>
#include <stdlib.h>
#include <wchar.h>

// Only the image worker reads or replaces this names-only cache.
static WCHAR **names;
static int capacity, length;
static FILETIME modified;
static WCHAR directory[MAX_PATH];

void clearFolder(void) {
    for (int i=0;i<length;i++) free(names[i]);
    free(names); names=NULL; length=capacity=0; directory[0]=0;
}
static int compareNames(const void *a,const void *b) {
    const WCHAR *x=*(WCHAR *const *)a, *y=*(WCHAR *const *)b;
    int order=StrCmpLogicalW(x,y);
    return order?order:wcscmp(x,y);
}
static bool possibleImage(const WCHAR *name) {
    const WCHAR *dot=wcsrchr(name,L'.');
    if (!dot) return false;
    char ext[12];
    if (!WideCharToMultiByte(CP_UTF8,0,dot+1,-1,ext,sizeof(ext),NULL,NULL)) return false;
    return tm_image_extension(ext);
}
static bool appendName(const WCHAR *name) {
    if (length==capacity) {
        int next=capacity ? capacity*2:32;
        WCHAR **more=realloc(names,sizeof(*names)*next);
        if (!more) return false;
        names=more; capacity=next;
    }
    names[length]=_wcsdup(name);
    if (!names[length]) return false;
    length++;
    return true;
}
static bool refreshFolder(const WCHAR *path,const WCHAR *current) {
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    WCHAR base[MAX_PATH]; wcscpy(base,path);
    size_t n=wcslen(base);
    if (n>3 && base[n-1]==L'\\') base[n-1]=0;
    if (!GetFileAttributesExW(base,GetFileExInfoStandard,&attributes)) return false;
    if (!_wcsicmp(path,directory) && !CompareFileTime(&modified,&attributes.ftLastWriteTime)) return true;
    clearFolder();
    WCHAR pattern[MAX_PATH];
    if (wcslen(path)+2>MAX_PATH) return false;
    wcscpy(pattern,path); wcscat(pattern,L"*");
    WIN32_FIND_DATAW data;
    HANDLE search=FindFirstFileW(pattern,&data);
    if (search==INVALID_HANDLE_VALUE) return false;
    bool ok=true, found=false;
    do {
        const WCHAR *name=data.cFileName;
        if (data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM) ||
            name[0]==L'.' || wcslen(path)+wcslen(name)>=MAX_PATH || !possibleImage(name)) continue;
        if (!_wcsicmp(name,current)) found=true;
        if (!appendName(name)) { ok=false; break; }
    } while (FindNextFileW(search,&data));
    FindClose(search);
    if (!ok || (!found && !appendName(current))) { clearFolder(); return false; }
    qsort(names,length,sizeof(*names),compareNames);
    wcscpy(directory,path); modified=attributes.ftLastWriteTime;
    return true;
}
bool readNeighbor(const WCHAR *path,int direction,int edge,WCHAR *destination,
                  Photo *photo,int *position,int *count) {
    *count=-1;
    const WCHAR *name=wcsrchr(path,L'\\');
    if (!name || wcslen(path)>=MAX_PATH) return false;
    name++;
    WCHAR dir[MAX_PATH];
    size_t n=(size_t)(name-path);
    wmemcpy(dir,path,n); dir[n]=0;
    if (!refreshFolder(dir,name)) return false;
    int pos=0;
    while (pos<length && _wcsicmp(name,names[pos])) pos++;
    if (pos>=length) { clearFolder(); return false; }
    while (length>1) {
        int i=tm_destination(pos,length,direction);
        if (i==pos) break;
        wcscpy(destination,dir); wcscat(destination,names[i]);
        if (readPhoto(destination,edge,photo)) {
            *position=i+1; *count=length;
            return true;
        }
        free(names[i]);
        memmove(names+i,names+i+1,(length-i-1)*sizeof(*names));
        length--;
        if (i<pos) pos--;
    }
    *position=pos+1; *count=length;
    return false;
}
