#pragma once

#include <cstdio>
#include <initializer_list>
#include <string>

namespace test_util
{
    inline int failures = 0;
    inline const char* current_case = nullptr;

    inline void set_case(const char* name)
    {
        current_case = name;
    }

    inline void fail(const char* file, int line, const char* function, const char* expr)
    {
        const char* context = current_case != nullptr ? current_case : function;
        std::fprintf(stderr, "FAIL %s:%d [%s]: %s\n", file, line, context, expr);
        ++failures;
    }

    inline int report(const char* name)
    {
        if (failures == 0) {
            std::printf("all %s passed\n", name);
            return 0;
        }
        std::fprintf(stderr, "%d %s failed\n", failures, name);
        return 1;
    }

    inline std::string bytes(std::initializer_list<int> xs)
    {
        std::string s;
        for (int x : xs) {
            s.push_back(static_cast<char>(x));
        }
        return s;
    }
}  // namespace test_util

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            test_util::fail(__FILE__, __LINE__, __func__, #cond);                                                      \
        }                                                                                                              \
    } while (0)

#define RUN_TEST(fn)                                                                                                   \
    do {                                                                                                               \
        test_util::set_case(#fn);                                                                                      \
        fn();                                                                                                          \
        test_util::set_case(nullptr);                                                                                  \
    } while (0)
