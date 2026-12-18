#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <poll.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <amw/cm/cm.hpp>
#include <chrono>
#include <cmath>
#include <csignal>
#include <iomanip>
#include <iostream>
#include <limits>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <type_traits>

namespace observer {
using namespace amw::cm;
using Clock = std::chrono::steady_clock;
inline std::string quote(const std::string &text) {
    std::ostringstream s;
    s << '"';
    for (unsigned char c : text) {
        if (c == '"' || c == '\\')
            s << '\\' << c;
        else if (c < 32)
            s << "\\u00" << std::hex << std::setfill('0') << std::setw(2) << unsigned(c);
        else
            s << c;
    }
    s << '"';
    return s.str();
}

// One bounded display snapshot per route. Never render an entire unbounded history.
struct Fields {
    std::ostringstream data;
    size_t count = 0;
    bool truncated = false;
    bool full() {
        if (count >= 4096 || data.tellp() >= 512 * 1024)
            truncated = true;
        return truncated;
    }
    template <class T> void add(const std::string &path, const T &v) {
        if (full())
            return;
        if (count++)
            data << ',';
        data << quote(path) << ':';
        if constexpr (std::is_same_v<T, std::string>) {
            size_t end = std::min<size_t>(v.size(), 2048);
            if (end < v.size()) {
                truncated = true;
                while (end && (v[end] & 0xc0) == 0x80)
                    --end;
            }
            data << quote(v.substr(0, end));
        } else if constexpr (std::is_same_v<T, bool>)
            data << (v ? "true" : "false");
        else if constexpr (std::is_floating_point_v<T>) {
            if (std::isfinite(v))
                data << std::setprecision(std::numeric_limits<T>::max_digits10) << v;
            else
                data << "null";
        } else if constexpr (sizeof(T) == 8)
            data << '"' << v << '"';
        else
            data << +v;
    }
};

struct Options {
    NetworkOptions network;
    std::string host;
    std::set<std::string> only;
    bool selected(const std::string &key) const {
        return only.empty() || only.count(key);
    }
};
struct Stream {
    Event event;
    std::function<Sample(Sample)> decode;
    std::function<void(Fields &, Sample)> render;
    std::function<size_t(Sample)> length;
    std::function<std::string(Sample)> hex;
    std::mutex lock;
    Sample latest, raw;
    uint64_t received = 0, invalid = 0, total_bytes = 0, previous = 0, previous_bytes = 0;
    Clock::time_point last{}, tick = Clock::now();
    std::string error;
    void accept(Sample sample) {
        Sample value;
        std::string why;
        try {
            if (decode)
                value = decode(sample);
        } catch (const std::exception &e) {
            why = e.what();
        }
        std::lock_guard<std::mutex> guard(lock);
        if (!why.empty())
            ++invalid;
        error = why;
        last = Clock::now();
        ++received;
        if (length)
            total_bytes += length(sample);
        raw = std::move(sample);
        latest = std::move(value);
    }
    void report(Runtime &runtime) {
        const auto stats = runtime.metrics(event.key);
        const int matches = runtime.matches(event.key);
        std::ostringstream line;
        Sample data, bytes;
        {
            std::lock_guard<std::mutex> guard(lock);
            auto now = Clock::now();
            const auto dt = std::chrono::duration<double>(now - tick).count();
            line << "{\"key\":" << quote(event.key) << ",\"matched\":" << matches
                 << ",\"received\":" << received << ",\"invalid\":" << invalid
                 << ",\"errors\":" << stats.receive_failed + stats.callback_failed
                 << ",\"discarded\":" << stats.replaced + stats.rejected
                 << ",\"error\":" << quote(error.empty() ? stats.last_error : error) << ",\"age_ms\":"
                 << (received ? std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count()
                              : -1)
                 << ",\"hz\":" << (dt > 0 ? (received - previous) / dt : 0);
            if (length)
                line << ",\"bytes_per_second\":" << (dt > 0 ? (total_bytes - previous_bytes) / dt : 0);
            if (received != previous) {
                data = latest;
                bytes = raw;
            }
            previous = received;
            previous_bytes = total_bytes;
            tick = now;
        }
        if (bytes) {
            Fields fields;
            if (data && render)
                render(fields, data);
            line << ",\"fields\":{" << fields.data.str()
                 << "},\"truncated\":" << (fields.truncated ? "true" : "false");
            if (length)
                line << ",\"bytes\":" << length(bytes) << ",\"hex\":" << quote(hex(bytes));
        }
        std::cout << line.str() + "}\n";
    }
};
using Streams = std::vector<std::unique_ptr<Stream>>;
BindingFactory configure(const Options &, Streams &);
inline volatile std::sig_atomic_t interrupted = 0;
inline void interrupt(int) {
    interrupted = 1;
}
// The editor controls the process through a pipe. A byte or EOF ends the session.
inline bool stop_requested() {
#ifdef _WIN32
    DWORD ready = 0;
    return !PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE), nullptr, 0, nullptr, &ready, nullptr) || ready;
#else
    pollfd input{STDIN_FILENO, POLLIN, 0};
    return poll(&input, 1, 0) > 0;
#endif
}
inline int run(int argc, char **argv) {
    Options options;
    int seconds = 0, interval = 250;
    bool controlled = false;
    for (int i = 1; i < argc; ++i) {
        std::string flag = argv[i];
        if (flag == "--help") {
            std::cout << "amw_monitor [--interface IPv4] [--peer IPv4] [--host NODE] [--only "
                         "INSTANCE.PORT.EVENT]... [--seconds N] [--interval-ms 100..5000] [--stdin]\n";
            return 0;
        }
        if (flag == "--stdin") {
            controlled = true;
            continue;
        }
        if (++i == argc)
            throw std::invalid_argument("missing option value");
        std::string v = argv[i];
        if (flag == "--interface")
            options.network.interface_address = v;
        else if (flag == "--peer")
            options.network.peers = std::vector<std::string>{v};
        else if (flag == "--host")
            options.host = v;
        else if (flag == "--only")
            options.only.insert(v);
        else if (flag == "--seconds")
            seconds = std::stoi(v);
        else if (flag == "--interval-ms")
            interval = std::stoi(v);
        else
            throw std::invalid_argument("unknown option: " + flag);
    }
    if (seconds < 0 || interval < 100 || interval > 5000)
        throw std::invalid_argument("invalid time setting");
    Streams streams;
    auto factory = configure(options, streams);
    if (streams.empty() || (!options.only.empty() && streams.size() != options.only.size()))
        throw std::invalid_argument("no outputs or unknown --only route");
    Runtime runtime(std::move(factory));
    for (auto &stream : streams)
        runtime.add_subscription(stream->event,
                                 [s = stream.get()](Sample p, SampleInfo) { s->accept(std::move(p)); });
    std::signal(SIGINT, interrupt);
    std::signal(SIGTERM, interrupt);
    auto start = runtime.start();
    if (!start)
        throw std::runtime_error(start.detail);
    auto begin = Clock::now();
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(interval));
        for (auto &stream : streams)
            stream->report(runtime);
        std::cout.flush();
    } while (!interrupted && !(controlled && stop_requested()) && std::cout &&
             (!seconds || Clock::now() - begin < std::chrono::seconds(seconds)));
    auto end = runtime.stop();
    if (!end)
        throw std::runtime_error(end.detail);
    return 0;
}
} // namespace observer
int main(int argc, char **argv) {
    try {
        return observer::run(argc, argv);
    } catch (const std::exception &e) {
        std::cerr << "Monitor: " << e.what() << std::endl;
        return 1;
    }
}
