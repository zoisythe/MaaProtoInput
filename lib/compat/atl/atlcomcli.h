#pragma once

#include <Windows.h>
#include <memory>
#include <oleauto.h>
#include <unknwn.h>
#include <utility>

// Minimal standard-layout C++20 COM smart pointer & BSTR shim eliminating
// the proprietary Visual Studio ATL workload dependency (atlbase.h / atlcomcli.h).

template <typename T>
class CComPtr {
public:
    T* p = nullptr;

    constexpr CComPtr() noexcept = default;
    constexpr CComPtr(std::nullptr_t) noexcept : p(nullptr) {}

    CComPtr(T* lp) noexcept : p(lp) {
        if (p != nullptr) {
            p->AddRef();
        }
    }

    CComPtr(const CComPtr& other) noexcept : p(other.p) {
        if (p != nullptr) {
            p->AddRef();
        }
    }

    CComPtr(CComPtr&& other) noexcept : p(std::exchange(other.p, nullptr)) {}

    ~CComPtr() noexcept {
        Release();
    }

    CComPtr& operator=(const CComPtr& other) noexcept {
        if (this != std::addressof(other)) {
            if (other.p != nullptr) {
                other.p->AddRef();
            }
            Release();
            p = other.p;
        }
        return *this;
    }

    CComPtr& operator=(CComPtr&& other) noexcept {
        if (this != std::addressof(other)) {
            Release();
            p = std::exchange(other.p, nullptr);
        }
        return *this;
    }

    CComPtr& operator=(T* lp) noexcept {
        if (p != lp) {
            if (lp != nullptr) {
                lp->AddRef();
            }
            Release();
            p = lp;
        }
        return *this;
    }

    void Release() noexcept {
        T* tmp = p;
        if (tmp != nullptr) {
            p = nullptr;
            tmp->Release();
        }
    }

    operator T*() const noexcept {
        return p;
    }

    T& operator*() const noexcept {
        return *p;
    }

    T** operator&() noexcept {
        Release();
        return &p;
    }

    T* operator->() const noexcept {
        return p;
    }
};

class CComBSTR {
public:
    BSTR m_str = nullptr;

    constexpr CComBSTR() noexcept = default;

    explicit CComBSTR(const wchar_t* src) noexcept {
        if (src != nullptr) {
            m_str = ::SysAllocString(src);
        }
    }

    CComBSTR(const CComBSTR& other) noexcept {
        if (other.m_str != nullptr) {
            m_str = ::SysAllocStringLen(other.m_str, ::SysStringLen(other.m_str));
        }
    }

    CComBSTR(CComBSTR&& other) noexcept : m_str(std::exchange(other.m_str, nullptr)) {}

    ~CComBSTR() noexcept {
        Empty();
    }

    CComBSTR& operator=(const CComBSTR& other) noexcept {
        if (this != std::addressof(other)) {
            Empty();
            if (other.m_str != nullptr) {
                m_str = ::SysAllocStringLen(other.m_str, ::SysStringLen(other.m_str));
            }
        }
        return *this;
    }

    CComBSTR& operator=(CComBSTR&& other) noexcept {
        if (this != std::addressof(other)) {
            Empty();
            m_str = std::exchange(other.m_str, nullptr);
        }
        return *this;
    }

    void Empty() noexcept {
        if (m_str != nullptr) {
            ::SysFreeString(m_str);
            m_str = nullptr;
        }
    }

    BSTR* operator&() noexcept {
        Empty();
        return &m_str;
    }

    operator BSTR() const noexcept {
        return m_str;
    }
};
