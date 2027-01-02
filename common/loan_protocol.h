#pragma once
#include <stdint.h>
#include <stddef.h>

// omrec command 12: one POD argument. SF sorts separate scalars by
// alignment, whereas libnx sends the client's bytes in declaration order.
typedef struct {
    uint32_t request;
    uint32_t reserved;
    uint64_t size;
    uint64_t nv_size;
} OmniLoan;

#ifdef __cplusplus
static_assert(sizeof(OmniLoan)==24 && offsetof(OmniLoan,request)==0 &&
              offsetof(OmniLoan,size)==8 && offsetof(OmniLoan,nv_size)==16);
#else
_Static_assert(sizeof(OmniLoan)==24 && offsetof(OmniLoan,request)==0 &&
               offsetof(OmniLoan,size)==8 && offsetof(OmniLoan,nv_size)==16, "omrec loan ABI");
#endif
