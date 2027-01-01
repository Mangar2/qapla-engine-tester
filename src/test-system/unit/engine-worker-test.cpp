/**
 * @license
 * This software is licensed under the GNU LESSER GENERAL PUBLIC LICENSE Version 3. It is furnished
 * "as is", without any support, and with no warranty, express or implied, as to its usefulness for
 * any purpose.
 *
 * @author Volker Böhm
 * @copyright Copyright (c) 2026 Volker Böhm
 */

#include <catch2/catch_test_macros.hpp>

#include "../../engine-handling/engine-config.h"
#include "../../engine-handling/engine-worker.h"
#include "../../engine-handling/uci-adapter.h"
#include "../../engine-handling/engine-worker-factory.h"
#include "../../engine-tester/engine-test-functions.h"
#include "../../game-manager/game-context.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <set>
#include <string>
#include <thread>

using namespace QaplaTester;

namespace {

    /**
     * A UCI engine written as a script: it answers uci and isready at once, stop with a fixed
     * bestmove, and ends a given time after quit. Real engines cannot be told to play a given
     * move or to be slow to end. The script runs in the system shell, so the tests need no
     * engine binary.
     */
    struct ScriptEngine {
        std::filesystem::path cmd;
        std::string args;
    };

    ScriptEngine makeScriptEngine(const std::string& fileStem, int quitDelaySeconds, const std::string& bestMove) {
        const auto directory = std::filesystem::temp_directory_path() / "qapla-unit-script-engines";
        std::filesystem::create_directories(directory);
#ifdef _WIN32
        const auto script = directory / (fileStem + ".ps1");
        std::ofstream(script) <<
            "param([int]$QuitDelay, [string]$BestMove)\n"
            "while ($null -ne ($line = [Console]::In.ReadLine())) {\n"
            "    switch ($line) {\n"
            "        'uci'     { [Console]::Out.WriteLine('id name ScriptEngine'); [Console]::Out.WriteLine('uciok') }\n"
            "        'isready' { [Console]::Out.WriteLine('readyok') }\n"
            "        'stop'    { [Console]::Out.WriteLine(\"bestmove $BestMove\") }\n"
            "        'quit'    { Start-Sleep -Seconds $QuitDelay; exit 0 }\n"
            "    }\n"
            "    [Console]::Out.Flush()\n"
            "}\n";
        std::filesystem::path root = "C:\\Windows";
        char* systemRoot = nullptr;
        size_t length = 0;
        if (_dupenv_s(&systemRoot, &length, "SystemRoot") == 0 && systemRoot != nullptr) {
            root = systemRoot;
        }
        free(systemRoot); // NOLINT(cppcoreguidelines-no-malloc)
        return { .cmd = root / "System32" / "WindowsPowerShell" / "v1.0" / "powershell.exe",
                 .args = "-NoProfile -ExecutionPolicy Bypass -File \"" + script.string() + "\" "
                     + std::to_string(quitDelaySeconds) + " " + bestMove };
#else
        const auto script = directory / (fileStem + ".sh");
        std::ofstream(script) <<
            "while IFS= read -r line; do\n"
            "    case \"$line\" in\n"
            "        uci) echo 'id name ScriptEngine'; echo uciok ;;\n"
            "        isready) echo readyok ;;\n"
            "        stop) echo \"bestmove $2\" ;;\n"
            "        quit) sleep \"$1\"; exit 0 ;;\n"
            "    esac\n"
            "done\n";
        return { .cmd = "/bin/sh",
                 .args = script.string() + " " + std::to_string(quitDelaySeconds) + " " + bestMove };
#endif
    }

    EngineConfig configFor(const ScriptEngine& engine, const std::string& name) {
        EngineConfig config;
        config.setName(name);
        config.setCmd(engine.cmd.string());
        config.setArgs(engine.args);
        config.setProtocol(EngineProtocol::Uci);
        return config;
    }

    // In the immediate stop test position the knight f3 may go to e5; a1 is empty.
    constexpr const char* LEGAL_MOVE = "f3e5";
    constexpr const char* ILLEGAL_MOVE = "a1a2";
}

TEST_CASE("An engine worker destroyed at the end of its start ends", "[engine-worker]") {
    // As at the end of a tournament with an engine just restarting: the destructor stops the
    // worker between the last handshake of the start and the start marking the worker running.
    // The start set the stopped worker running again, and its read loop, already waiting for the
    // engine, never ended once the engine was gone - the destructor waited forever. Under load
    // that window is long; here the hook holds it open until the destructor has stopped the
    // worker. The pause first lets the read loop go back to reading, and the engine ends only a
    // second after quit, as a busy engine does, so that the quit is under way before the pipe
    // closes.
    struct HookReset {
        HookReset(const HookReset&) = delete;
        HookReset& operator=(const HookReset&) = delete;
        HookReset() = default;
        ~HookReset() { EngineWorker::setBeforeRunningHookForTests(nullptr); }
    } hookReset;
    auto inWindow = std::make_shared<std::promise<void>>();
    EngineWorker::setBeforeRunningHookForTests([inWindow](EngineWorker& worker) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        inWindow->set_value();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!worker.isStopped() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });

    const auto engine = makeScriptEngine("slow-quit", 1, LEGAL_MOVE);
    const auto config = configFor(engine, "SlowQuit");
    auto worker = std::make_unique<EngineWorker>(
        std::make_unique<UciAdapter>(EngineStartupParams{
            .executablePath = engine.cmd, .workingDirectory = {}, .identifierStr = "#unit-slow-quit",
            .executableArguments = engine.args }),
        "#unit-slow-quit", config);
    REQUIRE(inWindow->get_future().wait_for(std::chrono::seconds(20)) == std::future_status::ready);

    // Shared, as the detached thread may outlive this test if the destructor hangs.
    auto destroyed = std::make_shared<std::promise<void>>();
    auto destroyedFuture = destroyed->get_future();
    // Detached: if the destructor hangs, the test fails instead of hanging with it.
    std::thread([w = std::move(worker), destroyed]() mutable {
        w.reset();
        destroyed->set_value();
    }).detach();

    // A stop normally takes the second the engine needs to end after quit.
    REQUIRE(destroyedFuture.wait_for(std::chrono::seconds(30)) == std::future_status::ready);
}

TEST_CASE("The immediate stop test accepts a legal bestmove", "[engine-worker][engine-test]") {
    const auto engine = makeScriptEngine("legal-bestmove", 0, LEGAL_MOVE);
    const auto result = runImmediateStopTest(configFor(engine, "LegalBestmove"));
    REQUIRE(result.size() == 1);
    CHECK(result.front().success);
}

TEST_CASE("The immediate stop test rejects an illegal bestmove", "[engine-worker][engine-test]") {
    const auto engine = makeScriptEngine("illegal-bestmove", 0, ILLEGAL_MOVE);
    const auto result = runImmediateStopTest(configFor(engine, "IllegalBestmove"));
    REQUIRE(result.size() == 1);
    CHECK_FALSE(result.front().success);
    CHECK(result.front().result.find("No legal bestmove") != std::string::npos);
}

TEST_CASE("Engine records follow switched sides with any number of engines", "[engine-worker]") {
    // With one engine and switched sides the record went behind the end of the list, and the
    // engine's own place stayed empty.
    const auto script = makeScriptEngine("switched-sides", 0, LEGAL_MOVE);
    const std::vector<std::string> names = { "A", "B", "C" };
    const std::vector<std::vector<std::string>> expected = { { "A" }, { "B", "A" }, { "B", "A", "C" } };

    for (size_t count = 1; count <= names.size(); ++count) {
        std::vector<EngineConfig> configs;
        for (size_t index = 0; index < count; ++index) {
            configs.push_back(configFor(script, names[index]));
        }
        GameContext context;
        context.initPlayers(EngineWorkerFactory::createEngines(configs, true));
        context.setSideSwitched(true);

        std::vector<std::string> recorded;
        for (const auto& record : context.getEngineRecords()) {
            recorded.push_back(record.config.getName());
        }
        CHECK(recorded == expected[count - 1]);

        // The moves are handed out by the same places, each of them once.
        std::set<uint32_t> places;
        context.withMoveRecord([&](const MoveRecord&, uint32_t place) { places.insert(place); });
        CHECK(places.size() == count);
        CHECK(*places.rbegin() == count - 1);
    }
}
