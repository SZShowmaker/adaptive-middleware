#include "objects.hpp"
#include <chrono>
#include <thread>

int main() {
    amw_objects::platform app("platform_instance");
    app.on_perception_result([](auto, auto) {});
    app.on_perception_ack([](auto, auto) {});
    if (!app.runtime.start())
        return 1;
    for (unsigned n = 0; n < 200; ++n) {
        amw_generated::example_Payload value{n, amw_generated::example_Mode::Active,
                                             float(n % 50), {true, false}, {"left", "right"}};
        if (!app.control_state.try_publish(value))
            return 2;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return app.runtime.stop() ? 0 : 3;
}
