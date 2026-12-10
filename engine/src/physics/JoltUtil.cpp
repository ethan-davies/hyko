#include "physics/JoltUtil.h"

namespace hyko {

std::mutex g_JoltMutex;
std::weak_ptr<JoltProcess> g_Jolt;

std::shared_ptr<JoltProcess> AcquireJolt() {
    std::lock_guard lock(g_JoltMutex);
    if (std::shared_ptr<JoltProcess> existing = g_Jolt.lock()) {
        return existing;
    }
    std::shared_ptr<JoltProcess> created = std::make_shared<JoltProcess>();
    g_Jolt = created;
    return created;
}

}  // namespace hyko
