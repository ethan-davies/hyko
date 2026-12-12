#include "hyko/CVar.h"
#include "hyko/Log.h"
#include "hyko/Profiler.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

void Check(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
        std::exit(1);
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

void TestCVarRegistry() {
    hyko::CVarRegistry reg;
    bool callbackFired = false;
    reg.RegisterBool("r.wireframe", false, "Wireframe toggle", [&](const hyko::CVarValue& v) {
        callbackFired = std::get<bool>(v);
    });
    reg.RegisterInt("r.samples", 4, "MSAA samples");
    reg.RegisterFloat("time.scale", 1.0f, "Time scale");
    reg.RegisterString("scene.name", "main", "Scene name");

    CHECK(reg.HasVar("r.wireframe"));
    CHECK(!reg.HasVar("nonexistent"));
    CHECK(reg.GetBool("r.wireframe") == false);
    CHECK(reg.GetInt("r.samples") == 4);
    CHECK(std::fabs(*reg.GetFloat("time.scale") - 1.0f) < 1e-5f);
    CHECK(reg.GetString("scene.name") == "main");

    auto res = reg.Execute("r.wireframe true");
    CHECK(res.ok);
    CHECK(callbackFired);
    CHECK(reg.GetBool("r.wireframe") == true);

    res = reg.Execute("r.wireframe reset");
    CHECK(res.ok);
    CHECK(reg.GetBool("r.wireframe") == false);

    res = reg.Execute("time.scale 0.5");
    CHECK(res.ok);
    CHECK(std::fabs(*reg.GetFloat("time.scale") - 0.5f) < 1e-5f);

    res = reg.Execute("r.samples not_an_int");
    CHECK(!res.ok);

    reg.RegisterCommand("echo", "Echo arguments", [](std::span<const std::string_view> args) -> std::string {
        std::string out;
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (i > 0) out += ' ';
            out += args[i];
        }
        return out;
    });
    res = reg.Execute("echo \"hello world\" 42");
    CHECK(res.ok);
    CHECK(res.output == "hello world 42");

    const auto completions = reg.Complete("r.");
    CHECK(completions.size() == 2);
    CHECK(completions[0] == "r.samples");
    CHECK(completions[1] == "r.wireframe");
}

void TestLogMetadata() {
    std::vector<hyko::LogMessage> captured;
    hyko::AddLogSink([&](const hyko::LogMessage& msg) { captured.push_back(msg); });

    HYKO_LOG_WARN("Test warning {}", 7);
    CHECK(!captured.empty());
    const hyko::LogMessage& last = captured.back();
    CHECK(last.level == hyko::LogLevel::Warn);
    CHECK(last.text == "Test warning 7");
    CHECK(!last.timestamp.empty());
    CHECK(!last.file.empty());
    CHECK(last.line > 0);
}

void TestCpuProfiler() {
    hyko::CpuProfiler prof;
    prof.BeginFrame();
    {
        hyko::ScopedCpuProfile outer("Outer", prof);
        {
            hyko::ScopedCpuProfile inner("Inner", prof);
        }
    }
    prof.EndFrame();

    const auto& spans = prof.LastFrameSpans();
    CHECK(spans.size() == 2);
    CHECK(spans[0].name == "Outer");
    CHECK(spans[0].depth == 0);
    CHECK(spans[1].name == "Inner");
    CHECK(spans[1].depth == 1);
    CHECK(spans[0].durationMs >= 0.0f);
    CHECK(prof.LastFrameMs() >= 0.0f);
}

}  // namespace

int main() {
    TestCVarRegistry();
    TestLogMetadata();
    TestCpuProfiler();
    std::cout << "All ProfilerAndCVar tests passed.\n";
    return 0;
}
