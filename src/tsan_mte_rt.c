#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/prctl.h>

// IRG: random tag generation & insert
#define insert_random_tag(ptr) ({                 \
  uint64_t __val;                                 \
  asm("irg %0, %1" : "=r" (__val) : "r" (ptr));   \
  __val;                                          \
})

// STG: set the allocation tag on the destination address
#define set_tag(tagged_addr) do {                                \
  asm volatile("stg %0, [%0]" : : "r" (tagged_addr) : "memory"); \
} while (0)

// tag managing functions
static inline uintptr_t untag_ptr(const void* p) { return ((uintptr_t)p & 0x00FFFFFFFFFFFFFFULL); }
static inline uint8_t  get_tag(const void* p)    { return ((uintptr_t)p >> 56) & 0x0F; }
static inline void*    insert_tag(void* p, uint8_t tag) {
  return (void*)((untag_ptr(p)) | (((uintptr_t)tag & 0x0F) << 56));
}

void __attribute__((constructor)) init_tsan_mte_runtime() {
}