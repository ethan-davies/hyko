#include "hyko/EventBus.h"

namespace hyko {

Subscription::~Subscription() {
    Reset();
}

Subscription::Subscription(Subscription&& other) noexcept
    : m_Bus(other.m_Bus)
    , m_Id(other.m_Id)
    , m_Type(other.m_Type) {
    other.m_Bus = nullptr;
    other.m_Id = 0;
    other.m_Type = nullptr;
    if (m_Bus != nullptr) {
        m_Bus->Retarget(m_Id, this);
    }
}

Subscription& Subscription::operator=(Subscription&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    Reset();
    m_Bus = other.m_Bus;
    m_Id = other.m_Id;
    m_Type = other.m_Type;
    other.m_Bus = nullptr;
    other.m_Id = 0;
    other.m_Type = nullptr;
    if (m_Bus != nullptr) {
        m_Bus->Retarget(m_Id, this);
    }
    return *this;
}

void Subscription::Reset() {
    if (m_Bus == nullptr) {
        return;
    }
    EventBus* bus = m_Bus;
    const std::uint64_t id = m_Id;
    const std::type_info* type = m_Type;
    Detach();
    bus->Unsubscribe(id, type);
}

void Subscription::Attach(EventBus* bus, std::uint64_t id, const std::type_info* type) {
    m_Bus = bus;
    m_Id = id;
    m_Type = type;
    m_Bus->Register(this);
}

void Subscription::Detach() noexcept {
    m_Bus = nullptr;
    m_Id = 0;
    m_Type = nullptr;
}

EventBus::~EventBus() {
    for (auto& entry : m_Subscriptions) {
        entry.second->Detach();
    }
    m_Subscriptions.clear();
    m_Listeners.clear();
    m_Queue.clear();
}

std::uint64_t EventBus::AddListener(const std::type_info& type, std::function<void(const void*)> callback) {
    Listener listener;
    listener.id = m_NextId++;
    listener.callback = std::move(callback);
    m_Listeners[std::type_index(type)].push_back(std::move(listener));
    return m_NextId - 1;
}

void EventBus::Register(Subscription* subscription) {
    m_Subscriptions[subscription->m_Id] = subscription;
}

void EventBus::Retarget(std::uint64_t id, Subscription* subscription) {
    const auto it = m_Subscriptions.find(id);
    if (it == m_Subscriptions.end()) {
        return;
    }
    it->second = subscription;
}

void EventBus::Unsubscribe(std::uint64_t id, const std::type_info* type) {
    m_Subscriptions.erase(id);
    if (type == nullptr) {
        return;
    }
    const auto it = m_Listeners.find(std::type_index(*type));
    if (it == m_Listeners.end()) {
        return;
    }
    std::erase_if(it->second, [id](const Listener& listener) { return listener.id == id; });
    if (it->second.empty()) {
        m_Listeners.erase(it);
    }
}

void EventBus::Deliver(const std::type_info& type, const void* event) {
    const auto it = m_Listeners.find(std::type_index(type));
    if (it == m_Listeners.end()) {
        return;
    }
    // Copy so a listener can subscribe or unsubscribe without skipping the rest
    // or seeing a listener that was added for this event.
    const std::vector<Listener> listeners = it->second;
    for (const Listener& listener : listeners) {
        listener.callback(event);
    }
}

void EventBus::Dispatch() {
    if (m_Dispatching) {
        return;
    }
    m_Dispatching = true;
    std::vector<std::function<void()>> queued;
    queued.swap(m_Queue);
    for (std::function<void()>& item : queued) {
        item();
    }
    m_Dispatching = false;
}

}  // namespace hyko
