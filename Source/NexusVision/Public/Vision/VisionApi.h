#pragma once

#if defined(NEXUSVISION_SHARED)
// UBT's platform macro requires Unreal headers. Portable headers use compiler attributes.
#undef NEXUSVISION_API
#if defined(_WIN32)
#if defined(NEXUSVISION_EXPORTS)
#define NEXUSVISION_API __declspec(dllexport)
#else
#define NEXUSVISION_API __declspec(dllimport)
#endif
#else
#define NEXUSVISION_API __attribute__((visibility("default")))
#endif
#elif defined(NEXUSVISION_STATIC)
#undef NEXUSVISION_API
#define NEXUSVISION_API
#elif !defined(NEXUSVISION_API)
#define NEXUSVISION_API
#endif
