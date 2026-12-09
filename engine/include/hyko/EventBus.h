#pragma once

#include <cstdint>
#include <functional>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hyko {

class EventBus;

// Unsubscribes on destruction. Move-only. Safe if the bus is destroyed first.
// Main-thread only, same as logging.
class Subscription {
public:
    Subscription() = default;
    ~Subscription();

    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    Subscription(Subscription&& other) noexcept;
    Subscription& operator=(Subscription&& other) noexcept;

    explicit operator bool() const { return m_Bus != nullptr; }

    void Reset();

private:
    friend class EventBus;

    void Attach(EventBus* bus, std::uint64_t id, const std::type_info* type);
    void Detach() noexcept;

    EventBus* m_Bus = nullptr;
    std::uint64_t m_Id = 0;
    const std::type_info* m_Type = nullptr;
};

// Queued bus. Dispatch runs the events queued since the last call.
// A listener that enqueues does not see that event until the next Dispatch.
class EventBus {
public:
    EventBus() = default;
    ~EventBus();

    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    template <typename E>
    Subscription Subscribe(std::function<void(const E&)> listener);

    // `E` is copied into the queue and must be copyable.
    template <typename E>
    void Enqueue(E event);

    void Dispatch();

private:
    friend class Subscription;

    struct Listener {
        std::uint64_t id = 0;
        std::function<void(const void*)> callback;
    };

    std::uint64_t AddListener(const std::type_info& type, std::function<void(const void*)> callback);
    void Register(Subscription* subscription);
    void Retarget(std::uint64_t id, Subscription* subscription);
    void Unsubscribe(std::uint64_t id, const std::type_info* type);
    void Deliver(const std::type_info& type, const void* event);

    std::unordered_map<std::type_index, std::vector<Listener>> m_Listeners;
    std::unordered_map<std::uint64_t, Subscription*> m_Subscriptions;
    std::vector<std::function<void()>> m_Queue;
    std::uint64_t m_NextId = 1;
    bool m_Dispatching = false;
};

template <typename E>
Subscription EventBus::Subscribe(std::function<void(const E&)> listener) {
    std::function<void(const void*)> callback = [fn = std::move(listener)](const void* event) {
        fn(*static_cast<const E*>(event));
    };
    const std::uint64_t id = AddListener(typeid(E), std::move(callback));
    Subscription subscription;
    subscription.Attach(this, id, &typeid(E));
    return subscription;
}

template <typename E>
void EventBus::Enqueue(E event) {
    m_Queue.push_back([this, event = std::move(event)]() { Deliver(typeid(E), &event); });
}

}  // namespace hyko
