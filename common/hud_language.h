#pragma once
#include <string.h>
// Index sent in bits 56..63 of the existing HUD snapshot.
static inline unsigned omniLanguage(const char *code) {
    static const char *const supported[]={"en","zh-cn","zh-tw","ja","ko","de","fr","es","it","pt","nl","pl","ru","uk"};
    for(unsigned i=0;i<sizeof(supported)/sizeof(*supported);++i)
        if(!strcmp(code,supported[i])) return i;
    if(!strcmp(code,"zh-hans") || !strcmp(code,"zh")) return 1;
    if(!strcmp(code,"zh-hant") || !strcmp(code,"zh-hk")) return 2;
    return 0;
}
static inline const char *omniAuthor(unsigned lang) {
    return lang==1 || lang==2?"忘忧":"dokiss";
}
