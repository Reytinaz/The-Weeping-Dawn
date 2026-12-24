#ifndef TARGET_ARCH_H
#define TARGET_ARCH_H

#if defined(_M_X64) || defined(__x86_64__)
#define _AMD64_
#pragma message("Target Architecture: x64")
#elif defined(_M_IX86) || defined(__i386__)
#define _X86_
#pragma message("Target Architecture: x86")
#elif defined(_M_ARM64) || defined(__aarch64__) || defined(__arm64__)
#define _ARM64_
#pragma message("Target Architecture: ARM64")
#elif defined(_M_ARM) || defined(__arm__)
#define _ARM_
#pragma message("Target Architecture: ARM")
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif

#endif // TARGET_ARCH_H