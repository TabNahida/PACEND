#include "pattern.hpp"

#ifndef PCRE2_CODE_UNIT_WIDTH
#define PCRE2_CODE_UNIT_WIDTH 8
#endif
#include <pcre2.h>

#include <stdexcept>

namespace pacend
{
struct pattern::program
{
    std::unique_ptr<pcre2_code, decltype(&pcre2_code_free)> compiled{nullptr, pcre2_code_free};
    std::unique_ptr<pcre2_match_context, decltype(&pcre2_match_context_free)> context{
        pcre2_match_context_create(nullptr), pcre2_match_context_free};
};

pattern::pattern(const directive& d, std::string_view source, bool ignore_case)
{
    auto p = std::make_shared<program>();
    if (!p->context)
    {
        throw std::bad_alloc();
    }
    int error;
    PCRE2_SIZE offset;
    p->compiled.reset(pcre2_compile(reinterpret_cast<PCRE2_SPTR>(source.data()), source.size(),
                                    ignore_case ? PCRE2_CASELESS : 0, &error, &offset, nullptr));
    if (!p->compiled)
    {
        PCRE2_UCHAR message[256]{};
        pcre2_get_error_message(error, message, sizeof(message));
        fail(d, "invalid regex at byte " + std::to_string(offset) + ": " + reinterpret_cast<char*>(message));
    }
    pcre2_set_match_limit(p->context.get(), 100000);
    pcre2_set_depth_limit(p->context.get(), 500);
    // The interpreter remains available on platforms without JIT support.
    pcre2_jit_compile(p->compiled.get(), PCRE2_JIT_COMPLETE);
    code = std::move(p);
}

bool pattern::matches(std::string_view subject, captures* groups) const
{
    thread_local std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)> data{
        pcre2_match_data_create(10, nullptr), pcre2_match_data_free};
    if (!data)
    {
        throw std::bad_alloc();
    }
    const auto input = reinterpret_cast<PCRE2_SPTR>(subject.empty() ? "" : subject.data());
    int n = pcre2_match(code->compiled.get(), input, subject.size(), 0, 0, data.get(), code->context.get());
    if (n == PCRE2_ERROR_NOMATCH)
    {
        return false;
    }
    if (n < 0)
    {
        throw std::runtime_error("regex match failed: " + std::to_string(n));
    }
    if (groups)
    {
        *groups = {};
        auto offsets = pcre2_get_ovector_pointer(data.get());
        for (std::size_t i = 0; i < (n ? static_cast<unsigned>(n) : 10u); ++i)
        {
            auto start = offsets[2 * i];
            if (start != PCRE2_UNSET)
            {
                (*groups)[i] = subject.substr(start, offsets[2 * i + 1] - start);
            }
        }
    }
    return true;
}
} // namespace pacend
