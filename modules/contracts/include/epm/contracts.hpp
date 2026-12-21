#ifndef EPM_CONTRACTS_HPP
#define EPM_CONTRACTS_HPP

#if defined(__cpp_contracts)
#define EPM_PRE(condition) pre(condition)
#define EPM_POST(result, condition) post(result : condition)
#define EPM_ASSERT(condition) contract_assert(condition)
#else
#define EPM_PRE(condition)
#define EPM_POST(result, condition)
#define EPM_ASSERT(condition) static_cast<void>(0)
#endif

#endif
