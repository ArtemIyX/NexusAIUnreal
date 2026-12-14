#pragma once

#if defined(NEXUSFOLIAGE_SHARED)
#undef NEXUSFOLIAGE_API
#if defined(_WIN32)
#if defined(NEXUSFOLIAGE_EXPORTS)
#define NEXUSFOLIAGE_API __declspec(dllexport)
#else
#define NEXUSFOLIAGE_API __declspec(dllimport)
#endif
#else
#define NEXUSFOLIAGE_API __attribute__((visibility("default")))
#endif
#elif defined(NEXUSFOLIAGE_STATIC)
#undef NEXUSFOLIAGE_API
#define NEXUSFOLIAGE_API
#elif !defined(NEXUSFOLIAGE_API)
#define NEXUSFOLIAGE_API
#endif
