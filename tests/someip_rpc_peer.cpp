// Independent vSomeIP peer for the fixed RPC example. No generated code or AMW headers.
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>
#include <vsomeip/vsomeip.hpp>
using namespace std::chrono_literals;
using Data = std::vector<uint8_t>;
using Msg = std::shared_ptr<vsomeip::message>;
using Kind = vsomeip::message_type_e;
int main(int argc, char **argv) {
    if (argc != 3 && argc != 4)
        return 2;
    // Independent fixed byte vectors for Health. Structure lengths are big endian in both modes.
    const bool configured = argc == 4 && std::string(argv[3]) == "configured";
    auto health = [configured](uint8_t flag, uint8_t code) {
        return configured ? Data{0, 5, flag, code, 0, 0, 0} : Data{flag, 0, 0, 0, code};
    };
    bool provider = std::string(argv[1]) == "provider";
    auto runtime = vsomeip::runtime::get();
    auto app = runtime->create_application(provider ? "camera_front" : "monitor", argv[2]);
    if (!app->init())
        return 3;
    constexpr uint16_t service = 20419, instance = 50252, field = 32770;
    std::atomic<bool> available{}, malformed{};
    std::atomic<unsigned> replies{}, errors{}, notified{}, current{7};
    auto payload = [&](Data bytes) {
        auto p = runtime->create_payload();
        p->set_data(bytes);
        return p;
    };
    app->register_state_handler([&](auto state) {
        if (state != vsomeip::state_type_e::ST_REGISTERED)
            return;
        if (provider) {
            app->offer_event(service, instance, 32769, {1}, vsomeip::event_type_e::ET_EVENT, 0ms, false, true,
                             nullptr, vsomeip::reliability_type_e::RT_RELIABLE);
            app->offer_event(service, instance, field, {2}, vsomeip::event_type_e::ET_FIELD, 0ms, false, true,
                             nullptr, vsomeip::reliability_type_e::RT_UNRELIABLE);
            app->notify(service, instance, field, payload(health(1, 7)));
            app->offer_service(service, instance, 1, 0);
        } else
            app->request_service(service, instance, 1, 0);
    });
    if (!provider) {
        app->request_event(service, instance, field, {2}, vsomeip::event_type_e::ET_FIELD,
                           vsomeip::reliability_type_e::RT_UNRELIABLE);
        app->register_availability_handler(
            service, instance,
            [&](auto, auto, bool up) {
                available = up;
                if (up)
                    app->subscribe(service, instance, 2, 1);
            },
            1, 0);
    }
    app->register_message_handler(service, instance, vsomeip::ANY_METHOD, [&](const Msg &msg) {
        auto p = msg->get_payload();
        Data data;
        if (p && p->get_length())
            data.assign(p->get_data(), p->get_data() + p->get_length());
        auto id = msg->get_method();
        if (provider) {
            if (msg->get_message_type() != Kind::MT_REQUEST)
                return;
            auto response = runtime->create_response(msg);
            if (id == 1 && data == health(0, 42))
                data = health(1, 43);
            else if (id == 2 && data.empty())
                data = current == 7 ? health(1, 7) : health(0, 8);
            else if (id == 3 && data == health(0, 8)) {
                current = 8;
                app->notify(service, instance, field, payload(data));
            } else {
                ++errors;
                return;
            }
            response->set_payload(payload(data));
            app->send(response);
        } else {
            if (id == field && msg->get_message_type() == Kind::MT_NOTIFICATION) {
                if (data == health(0, 8))
                    notified = 8;
                else if (data == health(1, 7))
                    notified = 7;
                else
                    ++errors;
                return;
            }
            if (id == 3 && msg->get_message_type() == Kind::MT_ERROR &&
                msg->get_return_code() == vsomeip::return_code_e::E_MALFORMED_MESSAGE) {
                malformed = true;
                return;
            }
            if (msg->get_message_type() != Kind::MT_RESPONSE ||
                msg->get_return_code() != vsomeip::return_code_e::E_OK ||
                !((id == 1 && data == health(1, 43)) || (id == 2 && data == health(1, 7)) ||
                  (id == 3 && data == health(0, 8))))
                ++errors;
        }
        ++replies;
    });
    std::thread runner([&] { app->start(); });
    auto wait = [](auto condition) {
        for (int i = 0; i < 600 && !condition(); ++i)
            std::this_thread::sleep_for(10ms);
        return condition();
    };
    if (provider) {
        if (!wait([&] { return replies == 4; }))
            ++errors;
        std::this_thread::sleep_for(400ms);
    } else {
        auto request = [&](uint16_t id, Data data) {
            auto msg = runtime->create_request(id == 1);
            msg->set_service(service);
            msg->set_instance(instance);
            msg->set_method(id);
            msg->set_interface_version(1);
            msg->set_payload(payload(data));
            app->send(msg);
        };
        if (!wait([&] { return available && notified == 7; }))
            ++errors;
        request(3, health(2, 9));
        if (!wait([&] { return malformed.load(); }))
            ++errors;
        request(2, {});
        if (!wait([&] { return replies == 1; }))
            ++errors;
        request(1, health(0, 42));
        request(3, health(0, 8));
        if (!wait([&] { return replies == 3 && notified == 8; }))
            ++errors;
    }
    app->stop();
    runner.join();
    std::cout << "replies=" << replies << " errors=" << errors << " notified=" << notified << std::endl;
    return errors ? 4 : 0;
}
