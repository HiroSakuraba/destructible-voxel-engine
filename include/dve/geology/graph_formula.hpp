#pragma once
// ============================================================================
// DVE-ProceduralGeology — Small formulas for node graphs (MIT)
//
//   Formula f = Formula::compile("d+0.02*noise(x*5,y*5,z*5)", {"x", "y", "z", "d"}, dial);
//   float v = f(values);           // one value for each name, in the same order
//
// $name is a dial of the graph. Dials are fixed numbers by the time a formula runs.
// Operators: + - * / ^ < >   Functions: see formula_help().
// A formula cannot loop, read files or use much memory, so graphs from others are safe to open.
// ============================================================================

#include "geology_math.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace dve::geo {

class FormulaError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

[[nodiscard]] inline const char* formula_help() noexcept {
    return "+ - * / ^ < > and sin cos tan abs sqrt exp log floor fract sign min max mod pow atan2 step(edge,v) clamp(v,low,high) mix(a,b,t) smooth(low,high,v) if(test,yes,no) length(x,y,z) noise(x,y,z) cells(x,y,z), pi, $dial";
}

class Formula {
public:
    using Dial = std::function<float(const std::string&)>;

    [[nodiscard]] static Formula compile(std::string_view text, std::vector<std::string> names, const Dial& dial) {
        if (text.size() > 2000U) throw FormulaError("the formula is too long");
        Parser p{text, names, dial, {}, 0U, 0, 0, 0};
        p.sum();
        if (p.at < text.size()) throw FormulaError(std::string("unexpected '") + text[p.at] + "'");
        Formula f{};
        f.steps_ = std::move(p.out);
        return f;
    }
    [[nodiscard]] float operator()(const float* values) const noexcept {
        std::array<float, kDepth> s; // the parser has checked that this is deep enough
        std::size_t n = 0U;
        for (const Step& q : steps_) {
            switch (q.op) {
                case Op::Number: s[n++] = q.number; break;
                case Op::Name: s[n++] = values[q.index]; break;
                case Op::Negate: s[n - 1U] = -s[n - 1U]; break;
                case Op::Sin: s[n - 1U] = std::sin(s[n - 1U]); break;
                case Op::Cos: s[n - 1U] = std::cos(s[n - 1U]); break;
                case Op::Tan: s[n - 1U] = std::tan(s[n - 1U]); break;
                case Op::Abs: s[n - 1U] = std::abs(s[n - 1U]); break;
                case Op::Sqrt: s[n - 1U] = std::sqrt(std::max(s[n - 1U], 0.0f)); break;
                case Op::Exp: s[n - 1U] = std::exp(std::min(s[n - 1U], 80.0f)); break;
                case Op::Log: s[n - 1U] = std::log(std::max(s[n - 1U], 1.0e-30f)); break;
                case Op::Floor: s[n - 1U] = std::floor(s[n - 1U]); break;
                case Op::Fract: s[n - 1U] -= std::floor(s[n - 1U]); break;
                case Op::Sign: s[n - 1U] = s[n - 1U] > 0.0f ? 1.0f : s[n - 1U] < 0.0f ? -1.0f : 0.0f; break;
                case Op::Add: --n; s[n - 1U] += s[n]; break;
                case Op::Subtract: --n; s[n - 1U] -= s[n]; break;
                case Op::Multiply: --n; s[n - 1U] *= s[n]; break;
                case Op::Divide: --n; s[n - 1U] = s[n] == 0.0f ? 0.0f : s[n - 1U] / s[n]; break;
                case Op::Power: --n; s[n - 1U] = power(s[n - 1U], s[n]); break;
                case Op::Less: --n; s[n - 1U] = s[n - 1U] < s[n] ? 1.0f : 0.0f; break;
                case Op::More: --n; s[n - 1U] = s[n - 1U] > s[n] ? 1.0f : 0.0f; break;
                case Op::Min: --n; s[n - 1U] = std::min(s[n - 1U], s[n]); break;
                case Op::Max: --n; s[n - 1U] = std::max(s[n - 1U], s[n]); break;
                case Op::Mod: --n; s[n - 1U] = s[n] == 0.0f ? 0.0f : s[n - 1U] - s[n] * std::floor(s[n - 1U] / s[n]); break;
                case Op::Atan2: --n; s[n - 1U] = std::atan2(s[n - 1U], s[n]); break;
                case Op::Step: --n; s[n - 1U] = s[n] >= s[n - 1U] ? 1.0f : 0.0f; break;
                case Op::Clamp: n -= 2U; s[n - 1U] = std::min(std::max(s[n - 1U], s[n]), s[n + 1U]); break;
                case Op::Mix: n -= 2U; s[n - 1U] += (s[n] - s[n - 1U]) * s[n + 1U]; break;
                case Op::Smooth: {
                    n -= 2U;
                    const float w = s[n] - s[n - 1U], t = w == 0.0f ? (s[n + 1U] >= s[n] ? 1.0f : 0.0f) : std::min(std::max((s[n + 1U] - s[n - 1U]) / w, 0.0f), 1.0f);
                    s[n - 1U] = t * t * (3.0f - 2.0f * t);
                    break;
                }
                case Op::If: n -= 2U; s[n - 1U] = s[n - 1U] > 0.0f ? s[n] : s[n + 1U]; break;
                case Op::Length: n -= 2U; s[n - 1U] = std::sqrt(s[n - 1U] * s[n - 1U] + s[n] * s[n] + s[n + 1U] * s[n + 1U]); break;
                case Op::Noise: n -= 2U; s[n - 1U] = place_ok(s[n - 1U], s[n], s[n + 1U]) ? fbm_3d({s[n - 1U], s[n], s[n + 1U]}, 4, 17U) : 0.0f; break;
                case Op::Cells: n -= 2U; s[n - 1U] = place_ok(s[n - 1U], s[n], s[n + 1U]) ? voronoi_3d({s[n - 1U], s[n], s[n + 1U]}, 0.95f, 17U).edge_distance : 0.0f; break;
            }
        }
        return s[0];
    }

private:
    static constexpr int kDepth = 48;
    enum class Op : std::uint8_t { Number, Name, Negate, Sin, Cos, Tan, Abs, Sqrt, Exp, Log, Floor, Fract, Sign, Add, Subtract, Multiply, Divide, Power, Less, More, Min, Max, Mod, Atan2, Step, Clamp, Mix, Smooth, If, Length, Noise, Cells };
    struct Step { Op op{Op::Number}; std::uint32_t index{0U}; float number{0.0f}; };
    std::vector<Step> steps_{};

    [[nodiscard]] static float power(float a, float b) noexcept { return a < 0.0f && b != std::floor(b) ? 0.0f : a == 0.0f && b < 0.0f ? 0.0f : std::pow(a, b); }
    [[nodiscard]] static bool place_ok(float x, float y, float z) noexcept { return std::abs(x) < 1.0e6f && std::abs(y) < 1.0e6f && std::abs(z) < 1.0e6f; } // false for nan too

    struct Parser {
        std::string_view text;
        const std::vector<std::string>& names;
        const Dial& dial;
        std::vector<Step> out;
        std::size_t at;
        int stack, nested, unused;

        [[nodiscard]] bool take(char c) noexcept { if (at < text.size() && text[at] == c) { ++at; return true; } return false; }
        void push(Step s, int change) {
            stack += change;
            if (stack > kDepth) throw FormulaError("the formula is nested too deeply");
            out.push_back(s);
        }
        void enter() { if (++nested > 40) throw FormulaError("the formula is nested too deeply"); }
        void sum() { // lowest: < >, then + -
            enter();
            plus();
            for (;;) {
                if (take('<')) { plus(); push({Op::Less}, -1); }
                else if (take('>')) { plus(); push({Op::More}, -1); }
                else break;
            }
            --nested;
        }
        void plus() {
            times();
            for (;;) {
                if (take('+')) { times(); push({Op::Add}, -1); }
                else if (take('-')) { times(); push({Op::Subtract}, -1); }
                else break;
            }
        }
        void times() {
            sign();
            for (;;) {
                if (take('*')) { sign(); push({Op::Multiply}, -1); }
                else if (take('/')) { sign(); push({Op::Divide}, -1); }
                else break;
            }
        }
        void sign() {
            enter();
            if (take('-')) { sign(); push({Op::Negate}, 0); }
            else { (void)take('+'); raise(); }
            --nested;
        }
        void raise() { one(); if (take('^')) { sign(); push({Op::Power}, -1); } }
        [[nodiscard]] std::string word() {
            const std::size_t from = at;
            while (at < text.size() && (std::isalnum(static_cast<unsigned char>(text[at])) != 0 || text[at] == '_' || text[at] == '.')) ++at;
            return std::string(text.substr(from, at - from));
        }
        void one() {
            if (at >= text.size()) throw FormulaError("the formula ends too soon");
            if (take('(')) { sum(); if (!take(')')) throw FormulaError("a ) is missing"); return; }
            if (take('$')) {
                const std::string n = word();
                if (n.empty()) throw FormulaError("write a dial's name after $");
                push({Op::Number, 0U, dial ? dial(n) : throw FormulaError("dials cannot be used here")}, 1);
                return;
            }
            const char c = text[at];
            if (std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '.') {
                const std::string rest(text.substr(at, 64U));
                char* end = nullptr;
                const float v = std::strtof(rest.c_str(), &end);
                if (end == rest.c_str() || !std::isfinite(v)) throw FormulaError("'" + rest + "' is not a number");
                at += static_cast<std::size_t>(end - rest.c_str());
                push({Op::Number, 0U, v}, 1);
                return;
            }
            const std::string n = word();
            if (n.empty()) throw FormulaError(std::string("unexpected '") + c + "'");
            if (take('(')) { call(n); return; }
            for (std::size_t i = 0; i < names.size(); ++i) if (names[i] == n) { push({Op::Name, static_cast<std::uint32_t>(i), 0.0f}, 1); return; }
            if (n == "pi") { push({Op::Number, 0U, 3.14159265f}, 1); return; }
            throw FormulaError("'" + n + "' is not a number");
        }
        void call(const std::string& n) {
            struct Known { const char* name; Op op; int inputs; };
            static constexpr Known known[]{{"sin", Op::Sin, 1}, {"cos", Op::Cos, 1}, {"tan", Op::Tan, 1}, {"abs", Op::Abs, 1}, {"sqrt", Op::Sqrt, 1}, {"exp", Op::Exp, 1}, {"log", Op::Log, 1}, {"floor", Op::Floor, 1}, {"fract", Op::Fract, 1}, {"sign", Op::Sign, 1},
                {"min", Op::Min, 2}, {"max", Op::Max, 2}, {"mod", Op::Mod, 2}, {"pow", Op::Power, 2}, {"atan2", Op::Atan2, 2}, {"step", Op::Step, 2}, {"clamp", Op::Clamp, 3}, {"mix", Op::Mix, 3}, {"smooth", Op::Smooth, 3}, {"if", Op::If, 3}, {"length", Op::Length, 3}, {"noise", Op::Noise, 3}, {"cells", Op::Cells, 3}};
            for (const Known& k : known) {
                if (n != k.name) continue;
                for (int i = 0; i < k.inputs; ++i) {
                    if (i > 0 && !take(',')) throw FormulaError(n + " needs " + std::to_string(k.inputs) + " values");
                    sum();
                }
                if (!take(')')) throw FormulaError(n + " takes " + std::to_string(k.inputs) + (k.inputs == 1 ? " value" : " values") + " and then )");
                push({k.op}, 1 - k.inputs);
                return;
            }
            throw FormulaError("there is no function '" + n + "'");
        }
    };
};

// Cuts a list at its commas, but not at those inside brackets: "2,max(1,3)" has two parts
[[nodiscard]] inline std::vector<std::string> split_list(std::string_view s) {
    std::vector<std::string> out(1);
    int deep = 0;
    for (const char c : s) {
        if (c == '(') ++deep;
        if (c == ')') --deep;
        if (c == ',' && deep <= 0) out.emplace_back(); else out.back() += c;
    }
    return out;
}

} // namespace dve::geo
