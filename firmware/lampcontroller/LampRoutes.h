#pragma once

// Keep simple exact routes together. Separate AsyncCallbackWebHandler instances
// and their std::function fields compete with the OTA buffer on an ESP8266.
// Uploads, streaming bodies and WebSockets keep their own native handlers.
class LampRoutes final : public AsyncWebHandler {
public:
    using Request = AsyncWebServerRequest;
    using Action = void (*)(Request*);
    struct Entry {
        const char* path;
        WebRequestMethodComposite methods;
        Action action;
    };

    template<size_t N>
    explicit LampRoutes(const Entry (&entries)[N]) : entries_(entries), count_(N) {}

    bool canHandle(Request* r) const override {
        return r->isHTTP() && find(r);
    }
    bool isRequestHandlerTrivial() const override { return false; }
    void handleRequest(Request* r) override {
        if (auto action = find(r)) action(r);
        else r->send(404);
    }

private:
    const Entry* entries_;
    size_t count_;
    Action find(Request* r) const {
        for (size_t i = 0; i < count_; ++i) {
            const auto& route = entries_[i];
            if (route.methods.matches(r->method()) && r->url() == route.path) return route.action;
        }
        return nullptr;
    }
};
