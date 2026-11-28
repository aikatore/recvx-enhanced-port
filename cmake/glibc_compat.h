/* RECVX_GLIBC_COMPAT (Linux): force-included into every C/C++ file (also SDL, ImGui, ...) so the
   executable runs on older glibc. glibc 2.43 gave these math functions new symbol versions on
   i386 and x86_64 (arm64: none so far); bind them to their original ones (same functions for our use). The rest is in
   glibc_compat.c; docs/BUILDING.md "Running on older distributions (glibc)". */
#if defined(__x86_64__)
#define GLIBC_COMPAT_BASE "GLIBC_2.2.5"
#elif defined(__aarch64__)
#define GLIBC_COMPAT_BASE "GLIBC_2.17"
#else
#define GLIBC_COMPAT_BASE "GLIBC_2.0"
#endif
__asm__(".symver fmodf,fmodf@" GLIBC_COMPAT_BASE);
__asm__(".symver fmod,fmod@" GLIBC_COMPAT_BASE);
__asm__(".symver log10f,log10f@" GLIBC_COMPAT_BASE);
__asm__(".symver atan2f,atan2f@" GLIBC_COMPAT_BASE);
__asm__(".symver asinf,asinf@" GLIBC_COMPAT_BASE);
__asm__(".symver acosf,acosf@" GLIBC_COMPAT_BASE);
__asm__(".symver sqrtf,sqrtf@" GLIBC_COMPAT_BASE);
