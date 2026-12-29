#include "Config.h"
#include <Windows.h>
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace {
using View = std::string_view;

[[noreturn]] void invalid() { throw std::invalid_argument("Invalid controller JSON"); }

std::wstring wide(View s)
{
    if (s.empty())
        return {};
    if (s.size() > INT_MAX || s.find('\0') != View::npos)
        invalid();
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    std::wstring result(size, 0);
    if (!size || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), result.data(), size))
        invalid();
    return result;
}

template<typename T>
T integer(View s, int base = 10)
{
    T value;
    auto end = s.data() + s.size();
    auto parsed = std::from_chars(s.data(), end, value, base);
    if (parsed.ec != std::errc() || parsed.ptr != end)
        invalid();
    return value;
}

class Parser
{
    View rest;

    char peek() const { return rest.empty() ? 0 : rest.front(); }
    bool take(char c)
    {
        if (peek() != c)
            return false;
        rest.remove_prefix(1);
        return true;
    }
    void expect(char c) { if (!take(c)) invalid(); }
    void space()
    {
        while (take(' ') || take('\r') || take('\n') || take('\t')) {}
    }
    bool literal(View token)
    {
        if (!rest.starts_with(token))
            return false;
        rest.remove_prefix(token.size());
        return true;
    }

    wchar_t code_unit()
    {
        if (rest.size() < 4)
            invalid();
        auto code = integer<uint16_t>(rest.substr(0, 4), 16);
        rest.remove_prefix(4);
        return wchar_t(code);
    }

    std::string string()
    {
        expect('"');
        std::string out;
        while (!take('"')) {
            if (static_cast<unsigned char>(peek()) < 32)
                invalid();
            if (!take('\\')) {
                out += peek();
                rest.remove_prefix(1);
                continue;
            }
            if (take('u')) {
                wchar_t units[2] = {code_unit()};
                int count = 1;
                if (IS_HIGH_SURROGATE(units[0])) {
                    if (!literal("\\u"))
                        invalid();
                    units[count++] = code_unit();
                }
                char bytes[4];
                int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, units, count, bytes, 4, nullptr, nullptr);
                if (!n)
                    invalid();
                out.append(bytes, n);
            }
            else {
                auto pos = View("\"\\/bfnrt").find(peek());
                if (pos == View::npos)
                    invalid();
                out += "\"\\/\b\f\n\r\t"[pos];
                rest.remove_prefix(1);
            }
        }
        return out;
    }

    void digits()
    {
        auto n = rest.find_first_not_of("0123456789");
        if (!n)
            invalid();
        rest.remove_prefix(n == View::npos ? rest.size() : n);
    }

    View number()
    {
        auto start = rest;
        take('-');
        if (!take('0'))
            digits();
        if (take('.'))
            digits();
        if (take('e') || take('E')) {
            if (!take('+'))
                take('-');
            digits();
        }
        return start.substr(0, start.size() - rest.size());
    }

    std::string key()
    {
        space();
        auto name = string();
        space();
        expect(':');
        space();
        return name;
    }

    // Validate unknown fields too, without constructing a full document tree.
    void skip(unsigned depth = 0)
    {
        if (depth > 64)
            invalid();
        if (peek() == '{' || peek() == '[') {
            bool object = take('{');
            if (!object)
                expect('[');
            char end = object ? '}' : ']';
            space();
            if (take(end))
                return;
            do {
                space();
                if (object)
                    key();
                skip(depth + 1);
                space();
            } while (take(','));
            expect(end);
        }
        else if (peek() == '"')
            string();
        else if (!literal("true") && !literal("false") && !literal("null"))
            number();
    }

    uint64_t method()
    {
        if (peek() != '"')
            return integer<uint64_t>(number());
        auto name = string();
        if (name == "FramePool") return MaaWin32ScreencapMethod_FramePool;
        if (name == "PrintWindow") return MaaWin32ScreencapMethod_PrintWindow;
        if (name == "Background") return MaaWin32ScreencapMethod_Background;
        if (name == "GDI") return MaaWin32ScreencapMethod_GDI;
        if (name == "ScreenDC") return MaaWin32ScreencapMethod_ScreenDC;
        if (name == "DXGI_DesktopDup_Window") return MaaWin32ScreencapMethod_DXGI_DesktopDup_Window;
        invalid();
    }

    void field(ControllerConfig& c, View name)
    {
        if (name == "hwnd") {
            if (peek() == '"') {
                auto s = string();
                if (!s.starts_with("0x") && !s.starts_with("0X"))
                    invalid();
                c.hwnd = reinterpret_cast<void*>(integer<uintptr_t>(View(s).substr(2), 16));
            }
            else
                c.hwnd = reinterpret_cast<void*>(integer<uintptr_t>(number()));
        }
        else if (name == "runtime_dir") c.runtime = wide(string());
        else if (name == "class_name") c.class_name = wide(string());
        else if (name == "window_title") c.title = wide(string());
        else if (name == "flags") c.input.flags = integer<uint32_t>(number());
        else if (name == "focus_loop_interval_ms") c.input.focus_loop_interval_ms = integer<int32_t>(number());
        else if (name == "input_width") c.input.input_width = integer<int32_t>(number());
        else if (name == "input_height") c.input.input_height = integer<int32_t>(number());
        else if (name == "click_hold_ms") c.hold_ms = integer<int32_t>(number());
        else if (name == "features") c.features = integer<uint64_t>(number());
        else if (name == "screencap_method") c.method = method();
        else if (name == "detach_on_inactive") {
            c.detach_on_inactive = literal("true");
            if (!c.detach_on_inactive && !literal("false"))
                invalid();
        }
        else
            skip();
    }

public:
    explicit Parser(View json) : rest(json) {}

    ControllerConfig parse()
    {
        if (rest.size() > INT_MAX || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, rest.data(), int(rest.size()), nullptr, 0))
            invalid();
        ControllerConfig c;
        space();
        expect('{');
        space();
        if (!take('}')) {
            do {
                field(c, key());
                space();
            } while (take(','));
            expect('}');
        }
        space();
        if (!rest.empty())
            invalid();
        return c;
    }
};
}

ControllerConfig parse_config(const char* json)
{
    return Parser(json).parse();
}
