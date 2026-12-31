// A small editor for solid graphs: boxes and wires in the browser, worked out live by this program.
//   dve_graph_editor [folder with .graph files] [--port 8765] [--renderer folder] [--dve folder]
// Open http://127.0.0.1:8765 . Only this computer can reach it. "Save" writes into the given folder only, "Export" into its
// folder "exports". The game and film looks are drawn by dve_render_specimens, found in "render" next to this program.
// "Open in DVE" needs dve_player and dve_cook_solid_graph next to this program or in the --dve folder.
#ifdef DVE_HAVE_SNOWFLAKE_GPU
#include "dve/cryo/snowflake_gpu.hpp"
#endif
#include "dve/geology/solid_maps.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using Socket = SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
using Socket = int;
constexpr Socket INVALID_SOCKET = -1;
inline int closesocket(Socket s) { return close(s); }
#endif

using namespace dve::geo;
namespace {

std::string quoted(const std::string& s) {
    std::string o = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (static_cast<unsigned char>(c) < 0x20) o += ' ';
        else o += c;
    }
    return o + "\"";
}

std::string node_list() {
    static constexpr const char* kinds[]{"number", "numbers", "choice", "color", "rock", "solid", "rocks", "solids", "formula"};
    std::string o = "[";
    for (const auto& t : node_types()) {
        if (o.size() > 1) o += ",";
        o += "{\"name\":" + quoted(t.name) + ",\"group\":" + quoted(t.group) + ",\"help\":" + quoted(t.help) + ",\"rock\":" + (t.makes_rock ? "true" : "false") + ",\"settings\":[";
        for (std::size_t i = 0; i < t.settings.size(); ++i) {
            const auto& s = t.settings[i];
            o += std::string(i ? "," : "") + "{\"name\":" + quoted(s.name) + ",\"kind\":\"" + kinds[static_cast<std::size_t>(s.kind)] + "\",\"preset\":" + quoted(s.preset) + ",\"low\":" + SolidEvaluator::trim(s.low) + ",\"high\":" + SolidEvaluator::trim(s.high) +
                 ",\"help\":" + quoted(s.help) + ",\"optional\":" + (s.optional ? "true" : "false") + ",\"choices\":[";
            for (std::size_t k = 0; k < s.choices.size(); ++k) o += (k ? "," : "") + quoted(s.choices[k]);
            o += "]}";
        }
        o += "]}";
    }
    return o + "]";
}

struct Request { std::string method{}, path{}, body{}; std::map<std::string, std::string> query{}; };
struct Reply { int code{200}; std::string type{"text/plain; charset=utf-8"}, body{}; };

std::string unescape(std::string_view s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        int v = 0;
        if (s[i] == '%' && i + 2 < s.size() && std::from_chars(s.data() + i + 1, s.data() + i + 3, v, 16).ec == std::errc{}) { o += static_cast<char>(v); i += 2; }
        else o += s[i] == '+' ? ' ' : s[i];
    }
    return o;
}

// The picture maker runs beside the editor and stays open, so that a new view only takes about a second
class Renderer {
public:
    explicit Renderer(std::filesystem::path folder) : folder_(std::move(folder)) {}
    ~Renderer() { stop(); }
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    [[nodiscard]] bool found() const { std::error_code ec; return std::filesystem::exists(program(), ec); }
#ifdef _WIN32
    [[nodiscard]] std::string ask(const std::string& line) {
        if (!running() && !start()) throw std::runtime_error("the game and film looks could not be started");
        std::string all = line + "\n", back;
        DWORD n = 0;
        if (!WriteFile(in_, all.data(), static_cast<DWORD>(all.size()), &n, nullptr)) { stop(); throw std::runtime_error("the picture program stopped"); }
        for (char c = 0; ReadFile(out_, &c, 1, &n, nullptr) && n == 1;) {
            if (c == '\n') { if (!back.empty() && back.back() == '\r') back.pop_back(); return back; }
            back += c;
        }
        stop();
        throw std::runtime_error("the picture program stopped; it needs a graphics card with Vulkan");
    }

private:
    HANDLE process_{nullptr}, job_{nullptr}, in_{nullptr}, out_{nullptr};
    [[nodiscard]] std::filesystem::path program() const { return folder_ / "dve_render_specimens.exe"; }
    [[nodiscard]] bool running() const { return process_ != nullptr && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT; }
    bool start() {
        stop();
        SECURITY_ATTRIBUTES share{sizeof share, nullptr, TRUE};
        HANDLE child_in = nullptr, child_out = nullptr;
        if (!CreatePipe(&child_in, &in_, &share, 0)) return false;
        if (!CreatePipe(&out_, &child_out, &share, 0)) { CloseHandle(child_in); CloseHandle(in_); in_ = nullptr; return false; }
        SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(out_, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW si{};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = child_in;
        si.hStdOutput = child_out;
        si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
        PROCESS_INFORMATION pi{};
        std::wstring command = L"\"" + program().wstring() + L"\" \"" + (folder_ / "crystal_specimen.spv").wstring() + L"\" --serve";
        job_ = CreateJobObjectW(nullptr, nullptr); // closes the picture program with the editor
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limit, sizeof limit);
        const bool ok = CreateProcessW(program().c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != 0;
        CloseHandle(child_in);
        CloseHandle(child_out);
        if (!ok) { stop(); return false; }
        AssignProcessToJobObject(job_, pi.hProcess);
        CloseHandle(pi.hThread);
        process_ = pi.hProcess;
        return true;
    }
    void stop() {
        for (HANDLE* h : {&in_, &out_, &job_, &process_}) if (*h != nullptr) { CloseHandle(*h); *h = nullptr; }
    }
#else
    [[nodiscard]] std::string ask(const std::string&) { throw std::runtime_error("the game and film looks need Windows for now"); }

private:
    [[nodiscard]] std::filesystem::path program() const { return folder_ / "dve_render_specimens"; }
    void stop() {}
#endif
    std::filesystem::path folder_;
};

// Starts a program without a window of its own making. With `log`, waits for it and returns its exit code; otherwise leaves it running.
int run_program(const std::filesystem::path& program, const std::vector<std::filesystem::path>& arguments, const std::filesystem::path& log = {}) {
#ifdef _WIN32
    std::wstring command = L"\"" + program.wstring() + L"\"";
    for (const auto& a : arguments) command += L" \"" + a.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    HANDLE file = INVALID_HANDLE_VALUE;
    if (!log.empty()) {
        SECURITY_ATTRIBUTES share{sizeof share, nullptr, TRUE};
        file = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &share, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return -1;
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = si.hStdError = file;
    }
    PROCESS_INFORMATION pi{};
    const bool ok = CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, log.empty() ? FALSE : TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != 0;
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (!ok) return -1;
    DWORD code = 0;
    if (!log.empty()) { WaitForSingleObject(pi.hProcess, INFINITE); GetExitCodeProcess(pi.hProcess, &code); }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
#else
    (void)program; (void)arguments; (void)log;
    return -1;
#endif
}

class Editor {
public:
    Editor(std::filesystem::path folder, std::filesystem::path renderer, std::filesystem::path dve) : folder_(std::move(folder)), dve_(std::move(dve)), renderer_(std::move(renderer)) {}
    Reply answer(const Request& r, const std::string& page) {
        if (r.method == "GET" && r.path == "/") return {200, "text/html; charset=utf-8", page};
        if (r.method == "GET" && r.path == "/types") return {200, "application/json", node_list()};
        if (r.method == "GET" && r.path == "/files") {
            std::string o = "[";
            std::error_code ec;
            for (const auto& e : std::filesystem::directory_iterator(folder_, ec)) if (e.path().extension() == ".graph") o += (o.size() > 1 ? "," : "") + quoted(e.path().stem().string());
            return {200, "application/json", o + "]"};
        }
        if (r.method == "GET" && r.path == "/file") {
            std::ifstream in(file(r), std::ios::binary);
            if (!in) return {404, "text/plain; charset=utf-8", "no such file"};
            return {200, "text/plain; charset=utf-8", std::string((std::istreambuf_iterator<char>(in)), {})};
        }
        if (r.method == "POST" && r.path == "/save") {
            (void)SolidGraph::parse(r.body); // never write a file that cannot be read back
            const auto to = file(r);
            std::ofstream out(to, std::ios::binary | std::ios::trunc);
            out << r.body;
            out.close();
            if (!out) return {500, "text/plain; charset=utf-8", "could not write the file"};
            return {200, "text/plain; charset=utf-8", "saved " + to.string()};
        }
        if (r.method == "POST" && r.path == "/mesh") return mesh(r);
        if (r.method == "POST" && r.path == "/picture") return picture(r);
        if (r.method == "POST" && r.path == "/export") return export_(r);
        if (r.method == "GET" && r.path == "/help") return {200, "application/json", "{\"formulas\":" + quoted(formula_help()) + ",\"looks\":" + (renderer_.found() ? "true" : "false") + ",\"dve\":" + (dve_found() ? "true" : "false") + "}"};
        return {404, "text/plain; charset=utf-8", "not found"};
    }

private:
    std::filesystem::path folder_, dve_;
    const long long id_{std::chrono::system_clock::now().time_since_epoch().count()};
    SolidEvaluator run_{};
    Renderer renderer_;

    [[nodiscard]] static std::string arg(const Request& r, const char* k, const char* d = "") { const auto it = r.query.find(k); return it == r.query.end() ? d : it->second; }
    [[nodiscard]] std::filesystem::path file(const Request& r) const {
        const std::string n = arg(r, "name");
        if (!SolidGraph::good_name(n)) throw GraphError("", "use letters, digits and _ in the file name");
        return folder_ / (n + ".graph");
    }
    [[nodiscard]] SolidPtr shown(const Request& r) { return bounded_solid(run_.solid(SolidGraph::parse(r.body), arg(r, "node"), arg(r, "inside"))); }
    [[nodiscard]] static unsigned threads() { return std::max(3U, std::thread::hardware_concurrency()) - 2U; }
    [[nodiscard]] static float number(const Request& r, const char* k, const char* d, float low, float high) {
        const float v = std::strtof(arg(r, k, d).c_str(), nullptr);
        return std::isfinite(v) ? std::clamp(v, low, high) : low;
    }

    // The game or film look, as a PNG
    Reply picture(const Request& r) {
        const std::string node = arg(r, "node"), inside = arg(r, "inside"), look = arg(r, "look");
        if (look != "game" && look != "film") throw GraphError("", "choose the game or the film look");
        const auto name_ok = [](const std::string& n) { return std::all_of(n.begin(), n.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c == '_' || c == '.'; }); };
        if (node.empty() || !name_ok(node) || !name_ok(inside)) throw GraphError("", "bad node name");
        const auto here = std::filesystem::temp_directory_path() / ("dve_graph_editor_" + std::to_string(id_));
        std::filesystem::create_directories(here);
        const auto graph = here / "shown.graph", out = here / "shown.ppm";
        { std::ofstream f(graph, std::ios::binary | std::ios::trunc); f << r.body; }
        const auto n = [&](const char* k, const char* d, float low, float high) { return SolidEvaluator::trim(number(r, k, d, low, high)); };
        const std::string answer = renderer_.ask(graph.string() + "\t" + node + "\t" + (inside.empty() ? "-" : inside) + "\t" + look + "\t" + std::to_string(static_cast<int>(number(r, "width", "480", 16, 1600))) + "\t" + std::to_string(static_cast<int>(number(r, "height", "480", 16, 1600))) + "\t" +
            (look == "game" ? "16" : "48") + "\t" + n("cells", "120", 20, 320) + "\t" + (arg(r, "mode") == "voxels" ? "1" : "0") + "\t" + n("zoom", "3.2", 0.05f, 50) + "\t" + n("x", "0.3", -1, 1) + "\t" + n("y", "0.3", -1, 1) + "\t" + n("z", "1", -1, 1) + "\t" + out.string());
        if (answer.rfind("ok", 0) != 0) throw std::runtime_error(answer.rfind("error ", 0) == 0 ? answer.substr(6) : answer);
        std::ifstream f(out, std::ios::binary);
        std::string magic;
        int w = 0, h = 0, top = 0;
        f >> magic >> w >> h >> top;
        f.get();
        if (magic != "P6" || w < 1 || h < 1 || w > 2048 || h > 2048) throw std::runtime_error("the picture could not be read");
        std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3U);
        f.read(reinterpret_cast<char*>(px.data()), static_cast<std::streamsize>(px.size()));
        const auto png = encode_png(px, w, h, 3);
        return {200, "image/png", std::string(png.begin(), png.end())};
    }

    [[nodiscard]] bool dve_found() const {
#ifdef _WIN32
        std::error_code ec;
        return std::filesystem::exists(dve_ / "dve_cook_solid_graph.exe", ec) && std::filesystem::exists(dve_ / "dve_player.exe", ec);
#else
        return false;
#endif
    }
    // A small project with the solid as polygons and as voxels, shown in the DVE player
    Reply open_in_dve(const Request& r, const std::string& name) {
        if (!dve_found()) throw std::runtime_error("DVE was not found; start the editor with --dve and the folder that holds dve_player.exe and dve_cook_solid_graph.exe");
        if (!arg(r, "inside").empty()) throw GraphError("", "go back to the graph first; DVE shows nodes of the graph itself");
        const SolidPtr s = shown(r);
        const Vec3 e = s->max - s->min;
        const float cell = std::max({e.x, e.y, e.z}) / number(r, "cells", "120", 20, 400);
        const auto to = std::filesystem::absolute(folder_ / "exports" / name);
        std::filesystem::create_directories(to);
        const auto graph = to / (name + ".graph"), log = to / "dve.log";
        { std::ofstream f(graph, std::ios::binary | std::ios::trunc); f << r.body; if (!f) throw std::runtime_error("could not write " + graph.string()); }
        if (run_program(dve_ / "dve_cook_solid_graph.exe", {graph, "--project", to / "dve_project", "--replace", "--node", arg(r, "node"), "--cell", SolidEvaluator::trim(cell)}, log) != 0) {
            std::ifstream in(log);
            throw std::runtime_error("DVE could not use this graph: " + std::string((std::istreambuf_iterator<char>(in)), {}));
        }
        if (run_program(dve_ / "dve_player.exe", {to / "dve_project"}) != 0) throw std::runtime_error("the DVE player could not be started");
        return {200, "text/plain; charset=utf-8", "Opening in DVE: polygons on the left, voxels on the right. The project is in " + (to / "dve_project").string()};
    }

    // Texture maps or a 3D model, into <folder>/exports/<name>
    Reply export_(const Request& r) {
        const std::string name = arg(r, "name"), kind = arg(r, "kind");
        if (!SolidGraph::good_name(name)) throw GraphError("", "use letters, digits and _ in the name");
        if (kind == "dve") return open_in_dve(r, name);
        const SolidPtr s = shown(r);
        const auto to = std::filesystem::absolute(folder_ / "exports" / name);
        if (kind == "maps" || kind == "tile") {
            const SurfaceMaps m = solid_maps(*s, static_cast<int>(number(r, "width", "1024", 64, 4096)), kind == "tile", threads());
            write_maps(m, to);
            std::ofstream about(to / "maps.txt", std::ios::trunc);
            about << "width_metres=" << SolidEvaluator::trim(m.metres_wide) << "\nrelief_metres=" << SolidEvaluator::trim(m.relief) << "\nrepeats=" << (kind == "tile" ? "yes" : "no") << "\nnormal_green=up\norm=occlusion,roughness,metal\n";
            return {200, "text/plain; charset=utf-8", "7 maps of " + std::to_string(m.width) + " x " + std::to_string(m.height) + " saved in " + to.string()};
        }
        if (kind != "polygons" && kind != "voxels") throw GraphError("", "choose maps, tile, polygons, voxels or dve");
        const Vec3 e = s->max - s->min;
        const float cell = std::max({e.x, e.y, e.z}) / number(r, "cells", "200", 20, 400);
        const ProceduralShape shape = solid_shape(s, cell, name);
        const PolygonMesh m = kind == "voxels" ? voxels_to_block_mesh(build_voxels(shape, cell, threads())) : build_polygons(shape, cell, threads());
        std::filesystem::create_directories(to);
        const auto file = to / (name + "_" + kind + ".obj");
        std::ofstream out(file, std::ios::trunc);
        write_obj(out, m, name);
        out.close();
        if (!out) throw std::runtime_error("could not write " + file.string());
        return {200, "text/plain; charset=utf-8", std::to_string(m.triangles.size() / 3U) + " triangles saved in " + file.string()};
    }

    // Binary: 'vertices' u32, 'triangles' u32, then position (3 f32), normal (3 i8 + pad), colour (3 u8), roughness (u8) per vertex, then u32 indices
    Reply mesh(const Request& r) {
        const auto t0 = std::chrono::steady_clock::now();
        const std::size_t made = run_.made, reused = run_.reused;
        const SolidPtr s = shown(r);
        const float cells = number(r, "cells", "110", 20.0f, 320.0f);
        const Vec3 e = s->max - s->min;
        const float size = std::max({e.x, e.y, e.z}), cell = size / cells;
        const unsigned threads = Editor::threads();
        const ProceduralShape shape = solid_shape(s, cell);
        const bool voxels = arg(r, "mode") == "voxels";
        PolygonMesh m = voxels ? voxels_to_block_mesh(build_voxels(shape, cell, threads)) : build_polygons(shape, cell, threads);
        if (!voxels && m.triangles.size() < 1'500'000U) refine_colors(m, solid_shape(s, 0.5f * cell), 1, threads);
        const Vec3 mid = (s->min + s->max) * 0.5f;
        std::string out(8 + m.positions.size() * 20U + m.triangles.size() * 4U, '\0');
        char* w = out.data();
        const auto put = [&](const auto& v) { std::memcpy(w, &v, sizeof v); w += sizeof v; };
        put(static_cast<std::uint32_t>(m.positions.size()));
        put(static_cast<std::uint32_t>(m.triangles.size() / 3U));
        for (std::size_t i = 0; i < m.positions.size(); ++i) {
            const Vec3 p = (m.positions[i] - mid) * (2.0f / size), n = m.normals[i], c = m.looks[i].color;
            put(p.x); put(p.y); put(p.z);
            const auto b = [](float x) { return static_cast<std::int8_t>(std::clamp(x, -1.0f, 1.0f) * 127.0f); };
            put(b(n.x)); put(b(n.y)); put(b(n.z)); put(std::int8_t{0});
            put(build_detail::to_srgb8(c.x)); put(build_detail::to_srgb8(c.y)); put(build_detail::to_srgb8(c.z)); put(static_cast<std::uint8_t>(clamp01(m.looks[i].roughness) * 255.0f));
        }
        if (!m.triangles.empty()) std::memcpy(w, m.triangles.data(), m.triangles.size() * 4U);
        std::printf("%s: %zu nodes made, %zu reused, %zu triangles, %.0f ms\n", arg(r, "node").c_str(), run_.made - made, run_.reused - reused, m.triangles.size() / 3U, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        std::fflush(stdout);
        return {200, "application/octet-stream", std::move(out)};
    }
};

bool read_request(Socket s, Request& r, int port) {
    std::string data;
    char buf[8192];
    std::size_t head = std::string::npos;
    while ((head = data.find("\r\n\r\n")) == std::string::npos) {
        const int n = static_cast<int>(recv(s, buf, sizeof buf, 0));
        if (n <= 0 || data.size() > 65536U) return false;
        data.append(buf, static_cast<std::size_t>(n));
    }
    const std::string top = data.substr(0, head);
    std::size_t length = 0;
    bool host_ok = false, origin_ok = true;
    const std::string me = "127.0.0.1:" + std::to_string(port), local = "localhost:" + std::to_string(port);
    std::istringstream rows(top);
    std::string row, target;
    std::getline(rows, row);
    std::istringstream(row) >> r.method >> target;
    while (std::getline(rows, row)) {
        if (!row.empty() && row.back() == '\r') row.pop_back();
        const auto c = row.find(':');
        if (c == std::string::npos) continue;
        std::string k = row.substr(0, c), v = row.substr(std::min(row.size(), row.find_first_not_of(' ', c + 1)));
        std::transform(k.begin(), k.end(), k.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (k == "content-length") length = static_cast<std::size_t>(std::strtoul(v.c_str(), nullptr, 10));
        if (k == "host") host_ok = v == me || v == local;
        if (k == "origin") origin_ok = v == "http://" + me || v == "http://" + local; // other web pages may not use the editor
    }
    if (!host_ok || !origin_ok || length > 4U * 1024U * 1024U) return false;
    r.body = data.substr(head + 4U);
    while (r.body.size() < length) {
        const int n = static_cast<int>(recv(s, buf, sizeof buf, 0));
        if (n <= 0) return false;
        r.body.append(buf, static_cast<std::size_t>(n));
    }
    const auto q = target.find('?');
    r.path = target.substr(0, q);
    if (q != std::string::npos) {
        std::istringstream parts(target.substr(q + 1));
        for (std::string kv; std::getline(parts, kv, '&');) { const auto e = kv.find('='); r.query[unescape(kv.substr(0, e))] = e == std::string::npos ? "" : unescape(kv.substr(e + 1)); }
    }
    return true;
}

void send_reply(Socket s, const Reply& a) {
    const std::string head = "HTTP/1.1 " + std::to_string(a.code) + (a.code == 200 ? " OK" : " Error") + "\r\nContent-Type: " + a.type + "\r\nContent-Length: " + std::to_string(a.body.size()) + "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
    for (const std::string* part : {&head, &a.body})
        for (std::size_t at = 0; at < part->size();) {
            const int n = static_cast<int>(send(s, part->data() + at, static_cast<int>(std::min<std::size_t>(part->size() - at, 1U << 20U)), 0));
            if (n <= 0) return;
            at += static_cast<std::size_t>(n);
        }
}
} // namespace

int main(int argc, char** argv) try {
#ifdef DVE_HAVE_SNOWFLAKE_GPU
    (void)dve::cryo::use_snowflake_gpu(); // without a card the processor grows them
#endif
    std::filesystem::path folder = "graphs", renderer = std::filesystem::absolute(argv[0]).parent_path() / "render", dve = std::filesystem::absolute(argv[0]).parent_path();
    int port = 8765;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--port" && i + 1 < argc) port = std::stoi(argv[++i]);
        else if (a == "--renderer" && i + 1 < argc) renderer = std::filesystem::absolute(argv[++i]);
        else if (a == "--dve" && i + 1 < argc) dve = std::filesystem::absolute(argv[++i]);
        else folder = a;
    }
    if (!std::filesystem::is_directory(folder)) { std::cerr << "no folder " << folder.string() << "; usage: dve_graph_editor [folder] [--port n] [--renderer folder] [--dve folder]\n"; return 2; }
    std::ifstream in(folder / "editor.html", std::ios::binary);
    const std::string page((std::istreambuf_iterator<char>(in)), {});
    if (page.empty()) { std::cerr << "editor.html is missing from " << folder.string() << '\n'; return 2; }
#ifdef _WIN32
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;
#endif
    const Socket server = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in where{};
    where.sin_family = AF_INET;
    where.sin_port = htons(static_cast<unsigned short>(port));
    where.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (server == INVALID_SOCKET || bind(server, reinterpret_cast<const sockaddr*>(&where), sizeof where) != 0 || listen(server, 8) != 0) { std::cerr << "cannot use port " << port << "; try --port\n"; return 1; }
    std::cout << "Graph editor: http://127.0.0.1:" << port << "  (Ctrl+C stops it)" << std::endl;
    Editor editor(folder, renderer, dve);
    for (;;) {
        const Socket s = accept(server, nullptr, nullptr);
        if (s == INVALID_SOCKET) continue;
#ifdef _WIN32
        const DWORD wait = 5000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof wait);
#else
        const timeval wait{5, 0};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
#endif
        Request r{};
        if (read_request(s, r, port)) {
            Reply a{};
            try { a = editor.answer(r, page); }
            catch (const std::exception& e) { a = {400, "text/plain; charset=utf-8", e.what()}; }
            send_reply(s, a);
        } else send_reply(s, {400, "text/plain; charset=utf-8", "bad request"});
        closesocket(s);
    }
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
